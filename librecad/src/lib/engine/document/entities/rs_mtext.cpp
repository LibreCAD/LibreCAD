/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License version 2 as published by the Free Software
** Foundation and appearing in the file gpl-2.0.txt included in the
** packaging of this file.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** This copyright notice MUST APPEAR in all copies of the script!
**
**********************************************************************/

#include "rs_mtext.h"
#include "lc_textbidi.h"

#include <algorithm>
#include <cmath>
#include <cfenv>
#include <cfloat>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <typeinfo>
#include <unordered_map>
#include <unordered_set>

#include <QLocale>

#include "rs_arc.h"
#include "rs_block.h"
#include "rs_blocklist.h"
#include "rs_circle.h"
#include "rs_debug.h"
#include "rs_fontchar.h"
#include "rs_font.h"
#include "rs_fontlist.h"
#include "rs_insert.h"
#include "rs_line.h"
#include "rs_point.h"
#include "rs_polyline.h"
#include "rs_math.h"
#include "rs_painter.h"
#include "rs_pen.h"

namespace {
// Every line is laid out at this height and scaled to the height of the text
// afterwards.
constexpr double g_layoutHeight = 9.0;
// Tab stops of a paragraph that sets none: four text heights apart.
constexpr double g_defaultTabInterval = 4.0 * g_layoutHeight;
// A tab in a right-to-left line advances by this many word spaces. Every
// release has drawn the "^I" of a DXF file as four spaces.
constexpr double g_rightToLeftTabSpaces = 4.0;
// A paragraph command that is longer than this is taken for text.
constexpr qsizetype g_maxParagraphCommandLength = 256;
// A font command or a stack that is longer than this is taken for text.
constexpr qsizetype g_maxInlineCommandLength = 256;

/**
 * Skips a decimal number such as "-3", "1.5" or ".5" at @p pos.
 */
bool skipNumber(const QString& text, qsizetype& pos, const qsizetype end) {
    qsizetype p = pos;
    if (p < end && (text.at(p) == QChar('-') || text.at(p) == QChar('+'))) {
        ++p;
    }
    int digits = 0;
    const auto skipDigits = [&] {
        while (p < end && text.at(p) >= QChar('0') && text.at(p) <= QChar('9')) {
            ++p;
            ++digits;
        }
    };
    skipDigits();
    if (p < end && text.at(p) == QChar('.')) {
        ++p;
        skipDigits();
    }
    if (digits == 0) {
        return false;
    }
    pos = p;
    return true;
}

/**
 * Skips the value of a paragraph property: a number, or "*" for the initial
 * value.
 */
bool skipPropertyValue(const QString& text, qsizetype& pos, const qsizetype end) {
    if (pos < end && text.at(pos) == QChar('*')) {
        ++pos;
        return true;
    }
    return skipNumber(text, pos, end);
}

/**
 * Finds the end of an MTEXT paragraph command: "\p", properties, ";". An
 * example is "\pi-12,l12,t12;", which AutoCAD writes for a numbered list.
 *
 * Such a command is not drawn. It is not applied either. Its values are
 * lengths: drawing units in the files AutoCAD writes, multiples of the text
 * height by other accounts, and they would have to follow the entity when it is
 * scaled. Until that is settled a line is laid out as if the command were not
 * there.
 *
 * LibreCAD users type backslashes as ordinary text, so only a command that
 * follows the grammar from its "p" to its ";" is accepted. Anything else, such
 * as the "\p" in "C:\plans\a.dxf", stays text.
 *
 * @param text the content of the MText
 * @param start the index of the "p"
 * @return the index of the closing ";", or -1 if this is not a paragraph
 * command
 */
qsizetype paragraphCommandEnd(const QString& text, const qsizetype start) {
    // The ";" is looked for nearby only: text with many "\p" and no ";" must
    // not be searched to its end each time.
    const qsizetype closing = QStringView(text).mid(start + 1, g_maxParagraphCommandLength).indexOf(QChar(';'));
    if (closing < 0) {
        return -1;
    }
    const qsizetype end = start + 1 + closing;
    // "x" alone and "t" without stops say nothing: they are more likely text.
    bool hasProperty = false;
    qsizetype pos = start + 1;
    while (pos < end) {
        const char16_t key = text.at(pos++).unicode();
        switch (key) {
            case ',': // between two properties
            case 'x': // announces an alignment or tab stops
                break;

            case 'i': // first line, on top of the left indentation
            case 'l': // left indentation
            case 'r': // right indentation
            case 'b': // space before the paragraph
            case 'a': // space after the paragraph
                if (!skipPropertyValue(text, pos, end)) {
                    return -1;
                }
                hasProperty = true;
                break;

            case 'q': // alignment: left, center, right, justified, distributed
                if (pos >= end || !QStringLiteral("lcrjd*").contains(text.at(pos))) {
                    return -1;
                }
                ++pos;
                hasProperty = true;
                break;

            case 's': // line spacing: multiple, exact, at least
                if (pos < end && QStringLiteral("mea").contains(text.at(pos))) {
                    ++pos;
                }
                if (!skipPropertyValue(text, pos, end)) {
                    return -1;
                }
                hasProperty = true;
                break;

            case 't': // tab stops: the rest of the command
                while (pos < end) {
                    const char16_t kind = text.at(pos).unicode();
                    if (kind == ',') {
                        ++pos;
                        continue;
                    }
                    if (kind == 'z' || kind == '*') {
                        // no stops
                        ++pos;
                    }
                    else {
                        if (kind == 'c' || kind == 'r' || kind == 'd') {
                            // a centered, right or decimal stop
                            ++pos;
                        }
                        if (!skipNumber(text, pos, end)) {
                            return -1;
                        }
                    }
                    hasProperty = true;
                }
                break;

            default:
                return -1;
        }
    }
    return hasProperty ? end : -1;
}

/**
 * Finds the ";" that closes the arguments of a font command, such as the one
 * of "\fArial|b0|i0|c0|p34;". The arguments are on one line and hold neither
 * a command nor a brace.
 *
 * @param text the content of the MText
 * @param start the index of the first character after the "f" or "F"
 * @return the index of the closing ";", or -1 if this is not a font command
 */
qsizetype fontCommandEnd(const QString& text, const qsizetype start) {
    const qsizetype limit = std::min(text.size(), start + g_maxInlineCommandLength);
    for (qsizetype pos = start; pos < limit; ++pos) {
        switch (text.at(pos).unicode()) {
            case ';':
                return pos;
            case '\\':
            case '{':
            case '}':
            case 0x0A:
            case 0x0D:
                return -1;
            default:
                break;
        }
    }
    return -1;
}

/**
 * Finds the end of an MTEXT command that takes one value: a height "\H2.5x;",
 * a width "\W0.8x;", a tracking "\T1.2;", an oblique angle "\Q15;", a colour
 * "\C1;" or "\c255;", an alignment "\A1;".
 *
 * As with a paragraph command, only one that follows the grammar from its
 * letter to its ";" is accepted: the "\H" of "C:\Home" stays text.
 *
 * @param text the content of the MText
 * @param start the index of the letter
 * @return the index of the closing ";", or -1 if this is not such a command
 */
qsizetype valueCommandEnd(const QString& text, const qsizetype start) {
    const qsizetype end = text.size();
    qsizetype pos = start + 1;
    switch (text.at(start).unicode()) {
        case 'H': // height
        case 'W': // width factor
        case 'T': // tracking
            if (!skipNumber(text, pos, end)) {
                return -1;
            }
            // "x": a multiple of the current value
            if (pos < end && text.at(pos) == QChar('x')) {
                ++pos;
            }
            break;

        case 'Q': // oblique angle
            if (!skipNumber(text, pos, end)) {
                return -1;
            }
            break;

        case 'C': // colour by index
        case 'c': { // colour by value
            const qsizetype digits = pos;
            while (pos < end && text.at(pos) >= QChar('0') && text.at(pos) <= QChar('9')) {
                ++pos;
            }
            if (pos == digits) {
                return -1;
            }
            break;
        }

        case 'A': // alignment in the line: bottom, middle, top
            if (pos >= end || text.at(pos) < QChar('0') || text.at(pos) > QChar('2')) {
                return -1;
            }
            ++pos;
            break;

        default:
            return -1;
    }
    return pos < end && text.at(pos) == QChar(';') ? pos : -1;
}

/**
 * Reads the stack of a "\S" command, such as "1^2;", "1/2;" or "1#2;", as the
 * text it was typed as: both parts with their separator between them. A
 * backslash makes the next character an ordinary one.
 *
 * A stack has a separator; without one, as in "\Share;", this is text.
 *
 * @param text the content of the MText
 * @param start the index of the first character after the "S"
 * @param typed receives the stack as plain text
 * @return the index of the closing ";", or -1 if this is not a stack
 */
qsizetype stackCommandEnd(const QString& text, const qsizetype start, QString& typed) {
    const qsizetype limit = std::min(text.size(), start + g_maxInlineCommandLength);
    QString stack;
    bool separated = false;
    for (qsizetype pos = start; pos < limit; ++pos) {
        char16_t c = text.at(pos).unicode();
        if (c == '\\' && pos + 1 < limit) {
            c = text.at(++pos).unicode();
        }
        else if (c == ';') {
            if (!separated) {
                return -1;
            }
            typed = stack;
            return pos;
        }
        else if (c == '^' || c == '/' || c == '#') {
            separated = true;
        }
        if (c == 0x0A || c == 0x0D) {
            return -1;
        }
        stack.append(c < 0x20 ? QChar(' ') : QChar(c));
    }
    return -1;
}

/**
 * @return the stop that a tab at @p distance from the start of the line
 * advances to. Text that ends on a stop goes to the next one.
 */
double nextTabStop(const double distance) {
    // Text that ends on a stop within rounding is on that stop.
    const double position = distance + 1e-9 * g_defaultTabInterval;
    const double stop = (std::floor(position / g_defaultTabInterval) + 1.0) * g_defaultTabInterval;
    // Beyond the precision of a double two stops cannot be told apart.
    return stop > distance ? stop : distance + g_defaultTabInterval;
}
}

std::vector<int>
RS_MText::computeBidiVisualOrder(const QString &text,
                                 Qt::LayoutDirection baseDirection) {
    return lc::textbidi::visualOrder(text, baseDirection);
}

RS_MText::LC_TextLine* RS_MText::LC_TextLine::clone() const {
    return new LC_TextLine(*this);
}

const RS_Vector& RS_MText::LC_TextLine::getTextSize() const {
    return m_textSize;
}

void RS_MText::LC_TextLine::setTextSize(const RS_Vector& v) {
    m_textSize = v;
}

const RS_Vector& RS_MText::LC_TextLine::getLeftBottomCorner() const {
    return m_leftBottomCorner;
}

void RS_MText::LC_TextLine::setLeftBottomCorner(const RS_Vector& v) {
    m_leftBottomCorner = v;
}

const RS_Vector& RS_MText::LC_TextLine::getBaselineStart() const {
    return m_baselineStart;
}

void RS_MText::LC_TextLine::setBaselineStart(const RS_Vector& v) {
    m_baselineStart = v;
}

const RS_Vector& RS_MText::LC_TextLine::getBaselineEnd() const {
    return m_baselineEnd;
}

void RS_MText::LC_TextLine::setBaselineEnd(const RS_Vector& v) {
    m_baselineEnd = v;
}

void RS_MText::LC_TextLine::moveBaseline(const RS_Vector& offset) {
    m_baselineStart.move(offset);
    m_baselineEnd.move(offset);
    m_leftBottomCorner.move(offset);
}

RS_MTextData::RS_MTextData(const RS_Vector& insertionPoint, const double height, const double width, const VAlign valign,
                           const HAlign halign, const MTextDrawingDirection drawingDirection,
                           const MTextLineSpacingStyle lineSpacingStyle, const double lineSpacingFactor, const QString& text,
                           const QString& style, const double angle, const RS2::UpdateMode updateMode)
    : insertionPoint(insertionPoint), height(height), width(width), valign(valign), halign(halign),
      drawingDirection(drawingDirection), lineSpacingStyle(lineSpacingStyle), lineSpacingFactor(lineSpacingFactor), text(text),
      style(style), angle(angle), updateMode(updateMode) {
}

std::ostream& operator<<(std::ostream& os, const RS_MTextData& td) {
    os << "(" << td.insertionPoint << ',' << td.height << ',' << td.width << ',' << td.valign << ',' << td.halign << ',' << td.
        drawingDirection << ',' << td.lineSpacingStyle << ',' << td.lineSpacingFactor << ',' << td.text.toLatin1().data() << ',' << td.style
       .toLatin1().data() << ',' << td.angle << ',' << td.updateMode << ',' << ")";
    return os;
}

/**
 * Constructor.
 */
RS_MText::RS_MText(RS_EntityContainer* parent, const RS_MTextData& d)
    : RS_EntityContainer(parent), m_data(d) {
    setStyle(m_data.style);
    applyText(m_data.text, true);
}

RS_MText::RS_MText(const RS_MText& other)
    : RS_EntityContainer(other), m_data(other.m_data), m_textStateError(other.m_textStateError),
      m_usedTextWidth(other.m_usedTextWidth), m_usedTextHeight(other.m_usedTextHeight),
      m_hasParagraphCommands(other.m_hasParagraphCommands) {
    if (other.isOwner()) {
        // Text lines own glyph INSERTs, but their logical parent is the MText
        // so inherited text properties resolve through it. Generic container
        // copying reparents every cloned child to its owning line. Restore the
        // original relationship only for independently cloned children; borrowed
        // children must never be reparented through a copy.
        for (int i = 0; i < other.count(); ++i) {
            const auto* originalLine = dynamic_cast<const LC_TextLine*>(other.entityAt(i));
            auto* copiedLine = dynamic_cast<LC_TextLine*>(entityAt(i));
            if (!originalLine || !copiedLine || originalLine == copiedLine ||
                !originalLine->isOwner() || originalLine->count() != copiedLine->count()) continue;
            for (int j = 0; j < originalLine->count(); ++j) {
                const auto* originalChild = originalLine->entityAt(j);
                auto* copiedChild = copiedLine->entityAt(j);
                if (originalChild && copiedChild && originalChild != copiedChild &&
                    originalChild->getParent() == &other)
                    copiedChild->setParent(this);
            }
        }
    }
}

RS_Entity* RS_MText::clone() const {
    return new RS_MText(*this);
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSources() const {
    RetainedGlyphBudget budget;
    return cloneWithOwnedGlyphSources(budget);
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSources(RetainedGlyphBudget& budget) const {
    // The source and its font lists must stay alive during this call. All
    // copying happens only after a bounded, owned-tree preflight; no source
    // or global font list is mutated.
    try {
        // A detached clone must not resurrect content hidden by an undone
        // ancestor. Bound the source-parent walk and reject cycles.
        std::unordered_set<const RS_Entity*> ancestors;
        for (const RS_Entity* ancestor=this; ancestor; ancestor=ancestor->getParent()) {
            if (ancestors.size()>=256 || !ancestors.insert(ancestor).second ||
                ancestor->getFlag(RS2::FlagDeleted)) return {};
        }
        constexpr std::size_t maxNodesPerTree = 65536;
        const std::size_t maxNodes = std::min(maxNodesPerTree, budget.nodes);
        constexpr unsigned maxDepth = 256;
        const std::size_t maxCopiedTextUnits = std::min(std::size_t{1048576}, budget.textUnits);
        const std::size_t maxPreviewBytes = std::min(std::size_t{8 * 1024 * 1024}, budget.previewBytes);
        // RS_BlockList::find normalizes every candidate name. Bound the total
        // input units examined, not merely the number of retained blocks.
        const std::size_t maxLookupWork = std::min(std::size_t{16 * 1024 * 1024}, budget.lookupWork);
        constexpr std::size_t maxBlockNameUnits = 4096;
        std::size_t textUnits = 0, previewBytes = 0, lookupWork = 0;
        const auto charge = [](std::size_t& used, std::size_t amount, std::size_t limit) {
            if (amount > limit - used) return false;
            used += amount;
            return true;
        };
        struct ListWork { std::size_t count = 0, nameUnits = 0; };
        const auto chargeLookup = [&](const ListWork& list, std::size_t queryUnits) {
            // Also count pointer comparisons and the normalized query. Checked
            // division avoids overflowing before the shared-work comparison.
            if (queryUnits == std::numeric_limits<std::size_t>::max()) return false;
            const auto perEntry = queryUnits + 1;
            if (list.count > (maxLookupWork - lookupWork) / perEntry) return false;
            return charge(lookupWork, list.count * perEntry, maxLookupWork) &&
                   charge(lookupWork, list.nameUnits, maxLookupWork) &&
                   charge(lookupWork, queryUnits, maxLookupWork);
        };
        struct Node {
            const RS_Entity* entity;
            unsigned depth;
            bool font;
            const RS_EntityContainer* owner = nullptr;
            const RS_EntityContainer* logicalTextParent = nullptr;
        };
        std::vector<Node> pending{{this, 0, false}};
        std::unordered_set<const RS_Entity*> seen;
        std::unordered_map<const RS_Block*, const RS_BlockList*> scheduledBlocks;
        std::unordered_map<const RS_BlockList*, std::shared_ptr<RS_BlockList>> lists;
        std::unordered_map<const RS_BlockList*, ListWork> sourceWork, frozenWork;
        std::unordered_map<const RS_Insert*, std::shared_ptr<RS_BlockList>> bindings;
        std::size_t visited = 0;
        while (!pending.empty()) {
            const Node node = pending.back(); pending.pop_back();
            const auto* entity = node.entity;
            if (!entity || node.depth > maxDepth || ++visited > maxNodes ||
                (node.owner && entity->getParent() != node.owner &&
                 (!node.logicalTextParent || entity->getParent() != node.logicalTextParent)) ||
                !seen.insert(entity).second || entity->getFlag(RS2::FlagDeleted) ||
                !entity->getDrwExtData().empty() || !entity->reactorHandles().empty() ||
                entity->materialHandle() || entity->plotStyleHandle() || entity->shadowHandle() ||
                entity->fullVisualStyleHandle() || entity->faceVisualStyleHandle() ||
                entity->edgeVisualStyleHandle() || entity->xDictHandle() || entity->sourceHandle() ||
                entity->ownerLineage() || entity->userDefVarCount() != 0) return {};
            if (entity->getLayer(false) != nullptr) return {};
            const auto& type = typeid(*entity);
            const bool text = type == typeid(RS_MText);
            const bool line = type == typeid(LC_TextLine);
            const bool insert = type == typeid(RS_Insert);
            const bool plain = type == typeid(RS_EntityContainer) || type == typeid(RS_Line) ||
                type == typeid(RS_Arc) || type == typeid(RS_Circle) || type == typeid(RS_Point) ||
                type == typeid(RS_Polyline) || type == typeid(RS_Block) || type == typeid(RS_FontChar);
            if ((!text && !line && !insert && !plain) || (node.font && (text || line || insert))) return {};
            if (type == typeid(RS_Block) || type == typeid(RS_FontChar)) {
                const auto* block = static_cast<const RS_Block*>(entity);
                if (block->getGraphicView() != nullptr ||
                    !charge(previewBytes, block->getPreviewData().size(), maxPreviewBytes) ||
                    !charge(textUnits, static_cast<std::size_t>(block->getName().size()), maxCopiedTextUnits)) return {};
            }
            if (text) {
                const auto* value = static_cast<const RS_MText*>(entity);
                if (!charge(textUnits, static_cast<std::size_t>(value->m_data.text.size()), maxCopiedTextUnits) ||
                    !charge(textUnits, static_cast<std::size_t>(value->m_data.style.size()), maxCopiedTextUnits) ||
                    !charge(textUnits, static_cast<std::size_t>(value->m_data.textState.source().size()), maxCopiedTextUnits)) return {};
            }
            if (insert) {
                const auto* glyph = static_cast<const RS_Insert*>(entity);
                const auto data = glyph->getData();
                if (!data.blockSource || data.name.size() > 4096 ||
                    !charge(textUnits, static_cast<std::size_t>(data.name.size()), maxCopiedTextUnits)) return {};
                auto [work, firstList] = sourceWork.try_emplace(data.blockSource);
                if (firstList) {
                    const int count = data.blockSource->count();
                    if (count < 0 || static_cast<std::size_t>(count) > maxNodesPerTree ||
                        !charge(lookupWork, static_cast<std::size_t>(count), maxLookupWork)) return {};
                    for (const auto* block : *data.blockSource) {
                        // find() follows each candidate's parent chain while
                        // checking deletion. Font letters are detached; refuse
                        // external parent chains we cannot bound or retain.
                        if (!block || block->getParent() != nullptr) return {};
                        const auto nameSize = static_cast<std::size_t>(block->getName().size());
                        if (nameSize > maxBlockNameUnits ||
                            !charge(work->second.nameUnits, nameSize, maxLookupWork)) return {};
                        ++work->second.count;
                    }
                }
                if (!chargeLookup(work->second, static_cast<std::size_t>(data.name.size()))) return {};
                auto* block = glyph->getBlockForInsert();
                if (!block || (typeid(*block) != typeid(RS_Block) && typeid(*block) != typeid(RS_FontChar))) return {};
                auto& frozen = lists[data.blockSource];
                if (!frozen) frozen = std::make_shared<RS_BlockList>(true);
                // Defer block cloning until every object has passed preflight.
                bindings.emplace(glyph, frozen);
                const auto [scheduled, first] = scheduledBlocks.emplace(block, data.blockSource);
                // One block referenced through several lists would otherwise
                // be charged once but copied once per list.
                if (!first && scheduled->second != data.blockSource) return {};
                if (first) pending.push_back({block, node.depth + 1, true});
            }
            if (const auto* container = dynamic_cast<const RS_EntityContainer*>(entity)) {
                if (!container->isOwner() || container->size() > maxNodes - visited ||
                    pending.size() > maxNodes - visited - container->size()) return {};
                // Text-line children normally belong to the line but glyph
                // INSERTs are logically parented to the containing MText.
                // The MText copy constructor restores precisely this relation;
                // reject all other parents rather than silently reparenting.
                const RS_EntityContainer* logicalTextParent = nullptr;
                if (typeid(*container) == typeid(LC_TextLine) && node.owner &&
                    container->getParent() == node.owner && typeid(*node.owner) == typeid(RS_MText)) {
                    logicalTextParent = node.owner;
                }
                for (const auto* child : *container) {
                    if (!child) return {};
                    pending.push_back({child, node.depth + 1, node.font, container, logicalTextParent});
                }
            }
        }
        const auto restoreBlock = [](const RS_Entity& source, RS_Entity& copy) {
            const auto& type = typeid(source);
            if (type != typeid(RS_Block) && type != typeid(RS_FontChar)) return;
            const auto& oldBlock = static_cast<const RS_Block&>(source);
            auto& newBlock = static_cast<RS_Block&>(copy);
            auto* parent = newBlock.getParent();
            // RS_Block::clone constructs a new document and does not copy the
            // RS_Entity base. Restore persistent entity state and cached bounds
            // while retaining the copied tree's logical parent and fresh IDs.
            static_cast<RS_Entity&>(newBlock) = static_cast<const RS_Entity&>(oldBlock);
            newBlock.setParent(parent);
            newBlock.setActivePen(oldBlock.getActivePen());
            newBlock.setModified(oldBlock.isModified());
            newBlock.setAutoUpdateBorders(oldBlock.getAutoUpdateBorders());
        };
        const auto restoreFrozenBlocks = [&](const RS_Entity& source, RS_Entity& copy) {
            std::vector<std::pair<const RS_Entity*, RS_Entity*>> pendingPairs{{&source, &copy}};
            while (!pendingPairs.empty()) {
                const auto [oldEntity, newEntity] = pendingPairs.back(); pendingPairs.pop_back();
                if (!oldEntity || !newEntity ||
                    (typeid(*oldEntity) != typeid(*newEntity) &&
                     !(typeid(*oldEntity) == typeid(RS_FontChar) && typeid(*newEntity) == typeid(RS_Block)))) return false;
                restoreBlock(*oldEntity, *newEntity);
                const auto* oldChildren = dynamic_cast<const RS_EntityContainer*>(oldEntity);
                auto* newChildren = dynamic_cast<RS_EntityContainer*>(newEntity);
                if (oldChildren) {
                    if (!newChildren || oldChildren->count() != newChildren->count()) return false;
                    for (int i = 0; i < oldChildren->count(); ++i)
                        pendingPairs.emplace_back(oldChildren->entityAt(i), newChildren->entityAt(i));
                }
            }
            return true;
        };
        // Resolve each source block once. Budget the list's linear duplicate
        // check (including NFC normalization) before each insertion.
        for (const auto& [sourceBlock, sourceList] : scheduledBlocks) {
            const auto& frozen = lists.at(sourceList);
            auto& work = frozenWork[frozen.get()];
            const auto nameSize = static_cast<std::size_t>(sourceBlock->getName().size());
            if (!chargeLookup(work, nameSize) ||
                !charge(lookupWork, work.count, maxLookupWork)) return {};
            auto block = std::unique_ptr<RS_Entity>(sourceBlock->clone());
            auto* copied = dynamic_cast<RS_Block*>(block.get());
            if (!copied || typeid(*copied) != typeid(RS_Block)) return {};
            copied->setParent(nullptr);
            copied->setGraphicView(nullptr);
            if (!restoreFrozenBlocks(*sourceBlock, *copied)) return {};
            if (!frozen->add(copied, false)) { block.release(); return {}; }
            block.release();
            ++work.count;
            if (!charge(work.nameUnits, nameSize, maxLookupWork)) return {};
        }
        auto result = std::make_unique<RS_MText>(*this);
        result->setParent(nullptr);
        std::vector<std::pair<const RS_Entity*, RS_Entity*>> copies{{this, result.get()}};
        while (!copies.empty()) {
            const auto [original, copied] = copies.back(); copies.pop_back();
            if (!original || !copied || original == copied ||
                (typeid(*original) != typeid(*copied) &&
                 !(typeid(*original) == typeid(RS_FontChar) && typeid(*copied) == typeid(RS_Block)))) return {};
            restoreBlock(*original, *copied);
            if (const auto* glyph = dynamic_cast<const RS_Insert*>(original)) {
                auto found = bindings.find(glyph);
                if (found == bindings.end() ||
                    !chargeLookup(frozenWork.at(found->second.get()),
                                  static_cast<std::size_t>(glyph->getData().name.size())) ||
                    !static_cast<RS_Insert*>(copied)->bindOwnedBlockSource(found->second)) return {};
            }
            const auto* from = dynamic_cast<const RS_EntityContainer*>(original);
            auto* to = dynamic_cast<RS_EntityContainer*>(copied);
            if (from) {
                if (!to || from->count() != to->count()) return {};
                for (int i = 0; i < from->count(); ++i) copies.emplace_back(from->entityAt(i), to->entityAt(i));
            }
        }
        budget.nodes -= visited;
        budget.textUnits -= textUnits;
        budget.previewBytes -= previewBytes;
        budget.lookupWork -= lookupWork;
        return result;
    } catch (const std::bad_alloc&) {
        return {};
    } catch (const std::length_error&) {
        return {};
    }
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSourcesTranslated(const RS_Vector& offset) const {
    return cloneWithOwnedGlyphSourcesTranslated(offset, std::numeric_limits<double>::max());
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSourcesTranslated(const RS_Vector& offset,
                                                                         double maximumAdditionError) const {
    RetainedGlyphBudget budget;
    return cloneWithOwnedGlyphSourcesTranslated(offset, maximumAdditionError, budget);
}

std::unique_ptr<RS_MText> RS_MText::cloneWithOwnedGlyphSourcesTranslated(const RS_Vector& offset,
                                                                         double maximumAdditionError,
                                                                         RetainedGlyphBudget& budget) const {
    if (!std::isfinite(maximumAdditionError) || maximumAdditionError < 0.) return {};
    // The twoSum residual used below assumes strict IEEE binary64 operations
    // with rounding to nearest. Refuse known reassociation/finite-only modes
    // and excess intermediate precision rather than weakening the bound.
#if defined(__FAST_MATH__) || defined(_M_FP_FAST) || \
    (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ > 0) || \
    !defined(FLT_EVAL_METHOD) || FLT_EVAL_METHOD != 0
    return {};
#endif
#if defined(FE_TONEAREST)
    if (!std::numeric_limits<double>::is_iec559 || std::numeric_limits<double>::radix != 2 ||
        std::numeric_limits<double>::digits != 53 || std::fegetround() != FE_TONEAREST) return {};
#else
    return {};
#endif
    if (!offset.valid || !std::isfinite(offset.x) || !std::isfinite(offset.y) ||
        !std::isfinite(offset.z) || offset.z != 0.) return {};
    try {
        auto remaining = budget;
        auto result = cloneWithOwnedGlyphSources(remaining);
        if (!result) return {};
        const bool identity = offset.x == 0. && offset.y == 0.;
        const auto rootLo = result->getMin(), rootHi = result->getMax();
        double localScale = 0.;
        if (rootLo.valid && rootHi.valid) {
            localScale = std::max(rootHi.x - rootLo.x, rootHi.y - rootLo.y);
            if (!std::isfinite(localScale) || localScale < 0.) return {};
        } else if (rootLo.valid || rootHi.valid) return {};
        // Tighten the root extent using actual retained primitives, so a
        // distant component or stale large bounds cannot mask drift in a small
        // glyph. Points and degenerate features require exact additions.
        std::vector<const RS_Entity*> features{result.get()};
        std::size_t featureCount = 0;
        while (!features.empty()) {
            const auto* entity = features.back(); features.pop_back();
            if (!entity || ++featureCount > 65536) return {};
            const auto& type = typeid(*entity);
            if (type == typeid(RS_Line)) {
                const auto& line = static_cast<const RS_Line&>(*entity);
                const auto start = line.getStartpoint(), end = line.getEndpoint();
                if (!start.valid || !end.valid) return {};
                const double dx = std::abs(end.x-start.x), dy = std::abs(end.y-start.y);
                if (!std::isfinite(dx) || !std::isfinite(dy)) return {};
                localScale = std::min(localScale, std::max(dx, dy));
            } else if (type == typeid(RS_Arc)) {
                const double radius = static_cast<const RS_Arc&>(*entity).getRadius();
                if (!std::isfinite(radius) || radius < 0.) return {};
                localScale = std::min(localScale, radius);
            } else if (type == typeid(RS_Circle)) {
                const double radius = static_cast<const RS_Circle&>(*entity).getRadius();
                if (!std::isfinite(radius) || radius < 0.) return {};
                localScale = std::min(localScale, radius);
            } else if (type == typeid(RS_Point)) {
                localScale = 0.;
            }
            if (const auto* container = dynamic_cast<const RS_EntityContainer*>(entity)) {
                if (features.size() > 65536 - featureCount ||
                    container->size() > 65536 - featureCount - features.size()) return {};
                for (const auto* child : *container) features.push_back(child);
            }
        }
        // Bound every addition by the smallest local feature, never by the
        // world-space origin. twoSum exposes the exact rounding residual even
        // where long double has the same precision as double.
        const double errorBound = std::min(maximumAdditionError,
                                           256. * std::numeric_limits<double>::epsilon() * localScale);
        const auto addAdmitted = [&](double value, double displacement) {
            const double sum = value + displacement;
            if (!std::isfinite(sum)) return false;
            const double b = sum - value;
            if (!std::isfinite(b)) return false;
            const double remainder = (value - (sum - b)) + (displacement - b);
            return std::isfinite(remainder) && std::abs(remainder) <= errorBound;
        };
        const auto translatedBy = [&](const RS_Vector& point, double dx, double dy) {
            return point.valid && std::isfinite(point.x) && std::isfinite(point.y) &&
                   std::isfinite(point.z) && addAdmitted(point.x, dx) && addAdmitted(point.y, dy);
        };
        const auto translated = [&](const RS_Vector& point) {
            return translatedBy(point, offset.x, offset.y);
        };
        const auto sameCoordinates = [](const RS_Vector& a, const RS_Vector& b) {
            return a.valid == b.valid && a.x == b.x && a.y == b.y && a.z == b.z;
        };
        const auto boundsAdmit = [&](const RS_Entity& entity) {
            const auto lo = entity.getMin(), hi = entity.getMax();
            if (!lo.valid && !hi.valid) return true;
            if (!translated(lo) || !translated(hi) || lo.x > hi.x || lo.y > hi.y) return false;
            return (lo.x == hi.x || lo.x + offset.x != hi.x + offset.x) &&
                   (lo.y == hi.y || lo.y + offset.y != hi.y + offset.y);
        };
        constexpr std::size_t maxNodes = 65536;
        constexpr unsigned maxDepth = 256;
        struct Work { RS_Entity* entity; unsigned depth; };
        std::vector<Work> pending{{result.get(), 0}};
        std::size_t count = 0;
        while (!pending.empty()) {
            const auto node = pending.back(); pending.pop_back();
            RS_Entity* entity = node.entity;
            if (!entity || node.depth > maxDepth || ++count > maxNodes || !boundsAdmit(*entity)) return {};
            const auto& type = typeid(*entity);
            if (type == typeid(RS_MText)) {
                auto& text = static_cast<RS_MText&>(*entity);
                if (!translated(text.m_data.insertionPoint) || !std::isfinite(text.m_data.angle) ||
                    !std::isfinite(text.m_data.width) || !std::isfinite(text.m_data.height) ||
                    !std::isfinite(text.m_data.lineSpacingFactor) ||
                    !std::isfinite(text.m_usedTextWidth) || !std::isfinite(text.m_usedTextHeight)) return {};
                if (!identity) text.m_data.insertionPoint += offset;
            } else if (type == typeid(LC_TextLine)) {
                auto& line = static_cast<LC_TextLine&>(*entity);
                const auto size = line.getTextSize();
                const auto corner = line.getLeftBottomCorner();
                const auto start = line.getBaselineStart(), end = line.getBaselineEnd();
                if ((size.valid && (!std::isfinite(size.x) || !std::isfinite(size.y) || !std::isfinite(size.z))) ||
                    (corner.valid && !translated(corner)) || (start.valid && !translated(start)) ||
                    (end.valid && !translated(end))) return {};
                // Unset line references occur in valid nested/empty text.
                // Preserve their invalid flags and stored coordinates exactly.
                if (!identity) {
                    if (corner.valid) line.setLeftBottomCorner(corner + offset);
                    if (start.valid) line.setBaselineStart(start + offset);
                    if (end.valid) line.setBaselineEnd(end + offset);
                }
            } else if (type == typeid(RS_Insert)) {
                auto& insert = static_cast<RS_Insert&>(*entity);
                const auto before = insert.getData();
                // INSERT stores insertion in its OCS; negative extrusion flips
                // the stored X translation, while cached children move in WCS.
                const double dx = before.extrusion.z < 0. ? -offset.x : offset.x;
                LC_InsertTransform sourceFrame;
                if (!translatedBy(before.insertionPoint, dx, offset.y) || before.cols <= 0 || before.rows <= 0 ||
                    !std::isfinite(before.angle) || before.angle < 0. || before.angle >= 2.*M_PI ||
                    LC_InsertTransform::fromInsert(before, RS_Vector{0.,0.}, 0, 0, sourceFrame) !=
                        LC_InsertTransformStatus::Ok) return {};
                if (!identity) {
                    const bool enabled = insert.isUpdateEnabled();
                    insert.setUpdateEnabled(false);
                    insert.move(offset);
                    const bool moved = insert.lastSourceEditSucceeded();
                    insert.setUpdateEnabled(enabled);
                    if (!moved) return {};
                }
            } else if (type == typeid(RS_Polyline)) {
                auto& polyline = static_cast<RS_Polyline&>(*entity);
                auto& data = polyline.getData();
                if (!translated(data.startpoint) || !translated(data.endpoint)) return {};
                if (!identity) { data.startpoint += offset; data.endpoint += offset; }
            } else if (type == typeid(RS_Line)) {
                if (!entity->getMin().valid || !entity->getMax().valid) return {};
                auto& line = static_cast<RS_Line&>(*entity);
                const auto start = line.getStartpoint(), end = line.getEndpoint();
                if (!translated(start) || !translated(end)) return {};
                // Translation keeps the retained cached length, including a
                // previously stale one. Represented geometry can differ by the
                // admitted endpoint rounding; do not regenerate cached state.
                const double dx = end.x-start.x, dy = end.y-start.y, dz = end.z-start.z;
                if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(dz) ||
                    !std::isfinite(line.getLength()) || line.getLength() < 0.) return {};
                if (!identity) line.move(offset);
            } else if (type == typeid(RS_Arc)) {
                if (!entity->getMin().valid || !entity->getMax().valid) return {};
                auto& arc = static_cast<RS_Arc&>(*entity);
                auto& data = arc.getData();
                if (!translated(data.center) || !std::isfinite(data.radius) || data.radius < 0. ||
                    !std::isfinite(data.angle1) || !std::isfinite(data.angle2) ||
                    !std::isfinite(data.startAngleDegrees) || !std::isfinite(data.otherAngleDegrees) ||
                    !std::isfinite(data.angularLength)) return {};
                if (!translated(arc.m_startPoint) || !translated(arc.m_endPoint) ||
                    !translated(arc.m_middlePoint) || !std::isfinite(arc.getLength())) return {};
                if (!identity) {
                    data.center += offset;
                    arc.m_startPoint += offset;
                    arc.m_endPoint += offset;
                    arc.m_middlePoint += offset;
                    arc.moveBorders(offset);
                }
            } else if (type == typeid(RS_Circle)) {
                if (!entity->getMin().valid || !entity->getMax().valid) return {};
                auto& circle = static_cast<RS_Circle&>(*entity);
                if (!translated(circle.getCenter()) || !std::isfinite(circle.getRadius()) || circle.getRadius() < 0.) return {};
                if (!identity) circle.move(offset);
            } else if (type == typeid(RS_Point)) {
                auto& point = static_cast<RS_Point&>(*entity);
                if (!translated(point.getPos()) || !sameCoordinates(point.getMin(), point.getPos()) ||
                    !sameCoordinates(point.getMax(), point.getPos())) return {};
                if (!identity) point.move(offset);
            } else if (type != typeid(RS_EntityContainer)) {
                return {};
            }
            // Containers are visited explicitly so an INSERT never regenerates
            // its stale children and nested MText is translated only once.
            if (auto* container = dynamic_cast<RS_EntityContainer*>(entity)) {
                if (!container->isOwner() || container->size() > maxNodes - count ||
                    pending.size() > maxNodes - count - container->size()) return {};
                if (!identity && entity->getMin().valid && entity->getMax().valid) entity->moveBorders(offset);
                for (auto* child : *container) pending.push_back({child, node.depth + 1});
            }
        }
        budget = remaining;
        return result;
    } catch (const std::bad_alloc&) {
        return {};
    } catch (const std::length_error&) {
        return {};
    }
}

// fixme - test concept for using UI proxies for heavy entities on modification operation (rotate, scale etc).
// potentially, it might be either expanded further or removed.
class RS_MTextProxy : public RS_EntityContainer {
public:
    explicit RS_MTextProxy(const RS_MText& parent) : RS_EntityContainer(parent) {
    }
};

RS_Entity* RS_MText::cloneProxy() const {
    auto* proxy = new RS_EntityContainer();
    proxy->setOwner(true);
    for (RS_Entity* entity : std::as_const(*this)) {
        const auto line = dynamic_cast<LC_TextLine*>(entity);
        if (line != nullptr && line->hasValidBorders()) {
            const RS_Vector& start = line->getBaselineStart();
            const RS_Vector& end = line->getBaselineEnd();
            const auto l = new RS_Line(proxy, start, end);
            proxy->addEntity(l);
        }
    }
    proxy->forcedCalculateBorders();
    return proxy;
}

/**
 * Sets a new text. The entities representing the
 * text are updated.
 */
void RS_MText::setText(QString t) {
    applyText(t, false);
}

LC_TextEntityState::Error RS_MText::applyText(const QString &input, bool constructor,
                                             const LC_TextEntityState *preparedState) {
    const QString original = input.isNull() ? QString{} : QString(input.constData(), input.size());
    const bool unchanged = !preparedState && m_data.textState.initialized() && original == m_data.textState.compatibilityText();
    auto text = original;
    auto valign = m_data.valign;

    // handle some special flags embedded in the text:
    if (!unchanged && text.left(4) == R"(\A0;)") {
        text = text.mid(4);
        valign = RS_MTextData::VABottom;
    }
    else if (!unchanged && text.left(4) == R"(\A1;)") {
        text = text.mid(4);
        valign = RS_MTextData::VAMiddle;
    }
    else if (!unchanged && text.left(4) == R"(\A2;)") {
        text = text.mid(4);
        valign = RS_MTextData::VATop;
    }
    auto next = preparedState ? *preparedState : m_data.textState;
    if (!preparedState) {
        auto failure = next.acceptLegacyText(original, text, LC_TextDocument::Syntax::MText, constructor);
        if (failure) {
            m_textStateError = failure;
            return failure;
        }
    }
    m_data.text = std::move(text);
    m_data.valign = valign;
    m_data.textState = std::move(next);
    m_textStateError = {};

    if (m_data.updateMode == RS2::Update) {
        update();
    }
    return {};
}

LC_TextEntityState::Error RS_MText::importText(const LC_TextEntityState::Import &input, const QString &compatibilityInput) {
    if (input.convention.syntax != LC_TextDocument::Syntax::MText)
        return {LC_TextEntityState::ErrorCode::InvalidConvention, QStringLiteral("MTEXT requires an MTEXT source convention")};
    auto source = input;
    if (!source.compatibilityStyle) source.compatibilityStyle = m_data.style;
    auto next = m_data.textState;
    auto failure = next.initializeImport(source, compatibilityInput);
    if (failure) return failure;
    const auto finalText = next.compatibilityText();
    failure = next.acceptLegacyText(compatibilityInput, finalText, LC_TextDocument::Syntax::MText, true);
    if (failure) return failure;
    return applyText(compatibilityInput, false, &next);
}

LC_TextEntityState::Error RS_MText::setCanonicalText(const QString &source, const QString &compatibilityInput,
                                                    const LC_TextEntityState::Convention &convention) {
    if (convention.syntax != LC_TextDocument::Syntax::MText)
        return {LC_TextEntityState::ErrorCode::InvalidConvention, QStringLiteral("MTEXT requires an MTEXT source convention")};
    auto next = m_data.textState;
    const auto failure = next.editSource(source, compatibilityInput, convention);
    if (failure) return failure;
    return applyText(compatibilityInput, false, &next);
}

void RS_MText::setDrawingDirection(RS_MTextData::MTextDrawingDirection direction) {
    if (m_data.drawingDirection == direction) {
        return;
    }
    m_data.drawingDirection = direction;
    m_data.legacyRtlLayout = false;
    if (m_data.updateMode == RS2::Update) { // fixme - why update is only on some setters?
        update();
    }
}

/**
 * Gets the alignment as an int.
 *
 * @return  1: top left ... 9: bottom right
 */
int RS_MText::getAlignment() const {
    if (m_data.valign == RS_MTextData::VATop) {
        if (m_data.halign == RS_MTextData::HALeft) {
            return 1;
        }
        if (m_data.halign == RS_MTextData::HACenter) {
            return 2;
        }
        if (m_data.halign == RS_MTextData::HARight) {
            return 3;
        }
    }
    else if (m_data.valign == RS_MTextData::VAMiddle) {
        if (m_data.halign == RS_MTextData::HALeft) {
            return 4;
        }
        if (m_data.halign == RS_MTextData::HACenter) {
            return 5;
        }
        if (m_data.halign == RS_MTextData::HARight) {
            return 6;
        }
    }
    else if (m_data.valign == RS_MTextData::VABottom) {
        if (m_data.halign == RS_MTextData::HALeft) {
            return 7;
        }
        if (m_data.halign == RS_MTextData::HACenter) {
            return 8;
        }
        if (m_data.halign == RS_MTextData::HARight) {
            return 9;
        }
    }

    return 1;
}

/**
 * Sets the alignment from an int.
 *
 * @param a 1: top left ... 9: bottom right
 */
void RS_MText::setAlignment(const int a) {
    switch (a % 3) {
        case 1:
            m_data.halign = RS_MTextData::HALeft;
            break;
        case 2:
            m_data.halign = RS_MTextData::HACenter;
            break;
        case 0:
            m_data.halign = RS_MTextData::HARight;
            break;
        default:
            m_data.halign = RS_MTextData::HALeft;
            break;
    }

    const int valign = static_cast<int>(ceil(a / 3.0));
    switch (valign) {
        case 1:
            m_data.valign = RS_MTextData::VATop;
            break;
        case 2:
            m_data.valign = RS_MTextData::VAMiddle;
            break;
        case 3:
            m_data.valign = RS_MTextData::VABottom;
            break;
        default:
            m_data.valign = RS_MTextData::VATop;
            break;
    }
}

/**
 * @return Number of lines in this text entity.
 */
int RS_MText::getNumberOfLines() const {
    return 1 + std::count_if(m_data.text.cbegin(), m_data.text.cend(), [](QChar c) {
        return c.unicode() == 0xA;
    });
}

QString RS_MText::widthFactorCommand(const double factor) {
    if (factor == 1.0) {
        return {};
    }

    // "\W" reads no exponent. Start with Qt's shortest round-tripping form,
    // then expand scientific notation to a plain decimal.
    QString value = QString::number(factor, 'g', QLocale::FloatingPointShortest);
    qsizetype exponentAt = value.indexOf(QLatin1Char('e'));
    if (exponentAt < 0) {
        exponentAt = value.indexOf(QLatin1Char('E'));
    }
    if (exponentAt >= 0) {
        const int exponent = value.mid(exponentAt + 1).toInt();
        QString significand = value.left(exponentAt);
        const bool negative = significand.startsWith(QLatin1Char('-'));
        if (negative) {
            significand.remove(0, 1);
        }
        const qsizetype pointAt = significand.indexOf(QLatin1Char('.'));
        const qsizetype decimalAt = pointAt < 0 ? significand.size() : pointAt;
        significand.remove(QLatin1Char('.'));
        const qsizetype expandedAt = decimalAt + exponent;
        if (expandedAt <= 0) {
            value = QStringLiteral("0.") + QString(-expandedAt, QLatin1Char('0')) + significand;
        }
        else if (expandedAt >= significand.size()) {
            value = significand + QString(expandedAt - significand.size(), QLatin1Char('0'));
        }
        else {
            significand.insert(expandedAt, QLatin1Char('.'));
            value = significand;
        }
        if (negative) {
            value.prepend(QLatin1Char('-'));
        }
    }
    return QStringLiteral("\\W%1;").arg(value);
}

/**
 * The content of an MText on one line, without its codes.
 *
 * @p text is MTEXT content the way RS_FilterDXFRW::toNativeString() leaves it:
 * line breaks, tabs and the special characters are the characters themselves,
 * every other code is still spelled out. What is typed in LibreCAD is taken
 * the same way, with "\P", "\~" and "%%d" still as codes.
 */
QString RS_MText::toPlainLine(const QString& text) {
    QString plain;
    plain.reserve(text.size());
    // A run of line breaks is one space, and only between two pieces of text.
    bool lineBreak = false;
    const auto append = [&plain, &lineBreak](const QChar c) {
        if (lineBreak && !plain.isEmpty()) {
            plain.append(QChar(' '));
        }
        lineBreak = false;
        plain.append(c);
    };

    const qsizetype size = text.size();
    for (qsizetype i = 0; i < size; ++i) {
        const char16_t c = text.at(i).unicode();
        if (c == 0x0A || c == 0x0D) {
            lineBreak = true;
            continue;
        }
        if (c < 0x20) {
            // a tab, or a control character that a line has no place for
            append(QChar(' '));
            continue;
        }
        if (c == '{' || c == '}') {
            // the scope of the commands inside
            continue;
        }
        if (c == '%' && i + 2 < size && text.at(i + 1) == QChar('%')) {
            // the codes RS_FilterDXFRW::toNativeString() decodes, typed here
            char16_t special = 0;
            switch (text.at(i + 2).toLower().unicode()) {
                case 'c':
                    special = 0x2300;
                    break;
                case 'd':
                    special = 0x00B0;
                    break;
                case 'p':
                    special = 0x00B1;
                    break;
                default:
                    break;
            }
            if (special != 0) {
                append(QChar(special));
                i += 2;
                continue;
            }
        }
        if (c != '\\') {
            append(QChar(c));
            continue;
        }
        if (i + 1 >= size) {
            // a backslash that ends the text is not drawn either
            break;
        }

        qsizetype commandEnd = -1;
        const char16_t command = text.at(i + 1).unicode();
        switch (command) {
            case '\\':
            case '{':
            case '}':
                append(QChar(command));
                commandEnd = i + 1;
                break;

            case 0x0A:
                // "\\P" in a file is a backslash and a "P"; toNativeString()
                // took the "\P" in it for a line break
                append(QChar('\\'));
                append(QChar('P'));
                commandEnd = i + 1;
                break;

            case 'P': // new paragraph
            case 'N': // new column
            case 'X': // wrap at the dimension line
                lineBreak = true;
                commandEnd = i + 1;
                break;

            case '~': // a space that does not break
                append(QChar(' '));
                commandEnd = i + 1;
                break;

            case 'L': // underline
            case 'l':
            case 'O': // overline
            case 'o':
            case 'K': // strike through
            case 'k':
                commandEnd = i + 1;
                break;

            case 'S': {
                QString typed;
                commandEnd = stackCommandEnd(text, i + 2, typed);
                if (commandEnd >= 0) {
                    for (const QChar part : typed) {
                        append(part);
                    }
                }
                break;
            }

            case 'f':
                if (i + 2 < size && text.at(i + 2) == QChar('{')) {
                    // "\f{name}": the font change of update()
                    const qsizetype closing =
                        QStringView(text).mid(i + 3, g_maxInlineCommandLength).indexOf(QChar('}'));
                    commandEnd = closing < 0 ? i + 2 : i + 3 + closing;
                    break;
                }
                [[fallthrough]];
            case 'F':
                commandEnd = fontCommandEnd(text, i + 2);
                break;

            case 'H':
            case 'W':
            case 'T':
            case 'Q':
            case 'C':
            case 'c':
            case 'A':
                commandEnd = valueCommandEnd(text, i + 1);
                break;

            case 'p':
                commandEnd = paragraphCommandEnd(text, i + 1);
                break;

            default:
                break;
        }
        if (commandEnd < 0) {
            // not a command: the backslash is text, and so is what follows it
            append(QChar('\\'));
            continue;
        }
        i = commandEnd;
    }
    return plain;
}

/**
 * Updates the Inserts (letters) of this text. Called when the
 * text or it's m_data, position, alignment, .. changes.
 * This method also updates the usedTextWidth / usedTextHeight property.
 */
void RS_MText::update() {
    RS_DEBUG->print("RS_MText::update");

    clear();
    if (isDeleted()) {
        return;
    }

    m_usedTextWidth = 0.0;
    m_usedTextHeight = 0.0;
    m_hasParagraphCommands = false;

    RS_Font* font{RS_FONTLIST->requestFont(m_data.style)};
    if (nullptr == font) {
        return;
    }

    RS_Vector letterPos{0.0, -9.0};
    const RS_Vector letterSpace{font->getLetterSpacing(), 0.0};
    const double spaceWidth = font->getWordSpacing();

  int lineCounter{0};

    // Every single text line gets stored in this entity container
    // so we can move the whole line around easily:
    auto oneLine{new LC_TextLine(this)};

    // First every text line is created with
    //   alignment: top left
    //   angle: 0
    //   height: 9.0
    // Rotation, scaling and centering is done later

    // Logical-order pass: process MText format codes and accumulate per-line
  // segments. Each line's segments are then bidi-reordered and emitted via
  // flushBidiLine(); see the comment on LC_BidiSegment in the header.
  std::vector<LC_BidiSegment> segments;

    // horizontal scale of the glyphs and their advances, set by "\W<factor>;"
    double widthFactor{1.0};
    // the width factor and the font in front of each group "{...}" that is open
    std::vector<std::pair<double, RS_Font*>> groups;

  auto closeLine = [&]() {
    const double leadingAdvance = flushBidiLine(*oneLine, segments, letterSpace, letterPos);
    updateAddLine(oneLine, lineCounter++, leadingAdvance);
    oneLine = new LC_TextLine(this);
    letterPos = RS_Vector(0.0, -9.0);
  };
    for (decltype(m_data.text.length()) i = 0; i < m_data.text.length(); ++i) {
        if (QStringView(m_data.text).mid(i).startsWith(QLatin1StringView(R"(\\)"))) {
            // Allow escape '\', needed to support "\S" and "\P" in string
            // "\S" is used for super/subscripts
            // "\P" is used to start a new line
            // "\\S" and "\\P" to get literal strings "\S" and "\P"
            segments.push_back(
          {LC_BidiSegment::Char, m_data.text.at(i++), font, 0.0, {}, {}, widthFactor});
            continue;
        }

        // MText groups scope formatting commands. Raw braces delimit the
        // group and are not glyphs; escaped "\{" and "\}" are handled below
        // as literal braces.
        if (m_data.text.at(i) == QChar('{')) {
            groups.emplace_back(widthFactor, font);
            continue;
        }
        if (m_data.text.at(i) == QChar('}')) {
            if (!groups.empty()) {
                widthFactor = groups.back().first;
                font = groups.back().second;
                groups.pop_back();
            }
            continue;
        }

        switch (m_data.text.at(i).unicode()) {
            case 0x0A:
                // line feed:
                closeLine();
                break;

            case 0x20:
                // Space:
                segments.push_back(
          {LC_BidiSegment::Space, QChar(' '), nullptr, spaceWidth * widthFactor, {}, {}});
                break;

            case 0x09:
                // Tab: advances to the next tab stop, see flushBidiLine()
                segments.push_back(
          {LC_BidiSegment::Tab, QChar('\t'), nullptr, g_rightToLeftTabSpaces * spaceWidth * widthFactor, {}, {}});
                break;

            case 0x5C: {
                bool handled{false};
                // code (e.g. \S, \P, ..)
                ++i;
                if (static_cast<int>(m_data.text.length()) <= i) {
                    continue;
                }
      // `i` is a UTF-16 code-unit index into data.text; index the QString
      // directly. The previous `data.text.toUcs4().at(i)` indexed a UCS-4
      // array with a UTF-16 offset — out of bounds / wrong codepoint once any
      // non-BMP (surrogate-pair) char precedes `i`. All inner cases below are
      // ASCII ('P','f','F','S'), so a BMP code unit is sufficient and a
      // non-BMP unit correctly falls to default (--i).
      char16_t ch{m_data.text.at(i).unicode()};
                switch (ch) {
                    case 'P': // new paragraph
                    case 'N': // new column: there are no columns, the text goes on below
                    case 'X': // the part below a dimension line
                        closeLine();
                        handled = true;
                        break;

                    case 'p': {
                        // paragraph properties such as "\pi-12,l12,t12;": not drawn
                        const qsizetype commandEnd = paragraphCommandEnd(m_data.text, i);
                        if (commandEnd < 0) {
                            // not a command: drawn like any other text
                            --i;
                            break;
                        }
                        i = commandEnd;
                        m_hasParagraphCommands = true;
                        handled = true;
                        break;
                    } // inner case 'p'

                    case 'L': // underline, overline, strike through on and off:
                    case 'l': // not drawn yet
                    case 'O':
                    case 'o':
                    case 'K':
                    case 'k':
                        handled = true;
                        break;

                    case '~': // a space that does not break
                        segments.push_back(
          {LC_BidiSegment::Space, QChar(' '), nullptr, spaceWidth * widthFactor, {}, {}});
                        handled = true;
                        break;

                    case 'W': // width factor "\W0.8;", or relative to the current one "\W0.8x;"
                    case 'H': // height, tracking, oblique angle, colour, alignment in the
                    case 'T': // line: not applied yet, and not drawn, as toPlainLine() reads them
                    case 'Q':
                    case 'C':
                    case 'c':
                    case 'A': {
                        const qsizetype commandEnd = valueCommandEnd(m_data.text, i);
                        if (commandEnd < 0) {
                            // not a command: drawn like any other text
                            --i;
                            break;
                        }
                        if (ch == 'W') {
                            QString value = m_data.text.mid(i + 1, commandEnd - i - 1);
                            const bool relative = value.endsWith(QChar('x'));
                            if (relative) {
                                value.chop(1);
                            }
                            bool ok = false;
                            const double factor = value.toDouble(&ok) * (relative ? widthFactor : 1.0);
                            // a command that sets no width, such as "\W0;", is not drawn either
                            if (ok && std::isfinite(factor) && factor > RS_TOLERANCE) {
                                widthFactor = factor;
                            }
                        }
                        i = commandEnd;
                        handled = true;
                        break;
                    }

                    case '{':
                    case '}':
                        // "\{" and "\}": a brace of the text, which opens or
                        // closes no group
                        segments.push_back(
          {LC_BidiSegment::Char, m_data.text.at(i), font, 0.0, {}, {}, widthFactor});
                        handled = true;
                        break;

                    case 'f':
                    case 'F': {
                        // font change
                        //  \f{symbol} changes font to symbol
                        //  \f{} sets font to standard
                        ++i;
                        if (ch == 'F' || i >= m_data.text.size() || '{' != m_data.text.at(i).unicode()) {
                            // a font of the file, such as "\fArial|b0|i0|c0|p34;" or
                            // "\Fromans.shx;": not applied yet, and not drawn
                            const qsizetype commandEnd = fontCommandEnd(m_data.text, i);
                            if (commandEnd < 0) {
                                // not a command: drawn like any other text, from its backslash
                                i -= 2;
                                break;
                            }
                            i = commandEnd;
                            continue;
                        }

                        const qsizetype closing =
                            QStringView(m_data.text).mid(i + 1, g_maxInlineCommandLength).indexOf(QChar('}'));
                        if (closing >= 0) {
                            const qsizetype j = i + 1 + closing;
                            QString fontName = m_data.text.mid(i + 1, j - i - 1);

                            const auto requestedFont = RS_FONTLIST->requestFont(fontName);
                            if (requestedFont != nullptr) {
                                font = requestedFont;
                            }
                            else {
                                font = RS_FONTLIST->requestFont("standard");
                            }
                            i = j;
                        }
                        continue;
                    } // inner case 'f','F'

                    case 'S': {
                        QString upperText;
                        QString lowerText;

                        // get upper string:
                        ++i; // fixme - sand - rework cycles
                        while (static_cast<int>(m_data.text.length()) > i && m_data.text.at(i).unicode() != '^' && m_data.text.at(i).unicode() !=
                            '\\') {
                            upperText += m_data.text.at(i);
                            ++i;
                        }

                        ++i;
                        if (static_cast<int>(m_data.text.length()) > i && '^' == m_data.text.at(i - 1).unicode() && ' ' == m_data.text.at(i).
                            unicode()) {
                            ++i;
                        }

                        // get lower string:
                        while (static_cast<int>(m_data.text.length()) > i && ';' != m_data.text.at(i).unicode()) {
                            lowerText += m_data.text.at(i);
                            ++i;
                        }

        LC_BidiSegment stack;
        stack.kind = LC_BidiSegment::Stack;
        stack.upperText = std::move(upperText);
        stack.lowerText = std::move(lowerText);
        stack.widthFactor = widthFactor;
        segments.push_back(std::move(stack));
        handled = true;

                        break;
                    } // inner case 'S'

                    default:
                        --i;
                        break;
                } // inner switch (ch)

                if (handled) {
                    break;
                }
            } // outer case 0x5C

            // if char is not handled
            // fall-through
            default: {
                // One Letter:
                segments.push_back(
          {LC_BidiSegment::Char, m_data.text.at(i), font, 0.0, {}, {}, widthFactor});
                break;
            } // outer default
        } // outer switch (m_data.text.at(i).unicode())
    } // for (i) loop

  // Flush any trailing segments belonging to the last line.
  const double leadingAdvance = flushBidiLine(*oneLine, segments, letterSpace, letterPos);

  m_usedTextHeight -=
          m_data.height * m_data.lineSpacingFactor * 5.0 / 3.0 - m_data.height;

    updateAddLine(oneLine, lineCounter, leadingAdvance);

    alignVertically();
    RS_DEBUG->print("RS_MText::update: OK");
}

/**
 * Reorder @p segments via the Unicode Bidirectional Algorithm and emit each
 * one (letter / space / tab / super-sub stack) into @p oneLine in visual L→R
 * order. Cursor advances use LFF metrics; bidi only determines visual order.
 * Clears @p segments on return.
 *
 * @return for a line that flows from the left, the advance of the spaces and
 * tabs in front of its first ink. Zero for a right-to-left line, whose blanks
 * on the left are the trailing ones, and for a line without ink.
 */
double RS_MText::flushBidiLine(LC_TextLine &oneLine,
                               std::vector<LC_BidiSegment> &segments,
                               const RS_Vector &letterSpace,
                               RS_Vector &letterPosition) {
  if (segments.empty()) {
    return 0.0;
  }

  // Build a plain-text string for the bidi pass. Stacks become U+FFFC (Object
  // Replacement Character), which has bidi class ON (Other Neutral) so it
  // gets resolved to the surrounding context like punctuation.
  QString plainText;
  plainText.reserve(static_cast<int>(segments.size()));
  for (const auto &seg : segments) {
    switch (seg.kind) {
    case LC_BidiSegment::Char:
      plainText.append(seg.codepoint);
      break;
    case LC_BidiSegment::Space:
      plainText.append(QChar(' '));
      break;
    case LC_BidiSegment::Tab:
      // One code unit, like every other segment: a cluster index is a segment
      // index. A tab is a segment separator for bidi, so the fields on its two
      // sides keep their logical order along the direction of the line.
      plainText.append(QChar('\t'));
      break;
    case LC_BidiSegment::Stack:
      plainText.append(QChar(0xFFFC));
      break;
    }
  }

  const auto direction = m_data.drawingDirection == RS_MTextData::RightToLeft
      ? Qt::RightToLeft : Qt::LeftToRight;
  // A line flows from the left unless the text is right-to-left. Only such a
  // line is indented and has tab stops: in a right-to-left line the blanks on
  // the visual left are the trailing ones, and a stop would have to be measured
  // from the far end of the line.
  const bool flowsFromLeft = direction == Qt::LeftToRight;
  const bool leftAttached = m_data.halign != RS_MTextData::HACenter
      && m_data.halign != RS_MTextData::HARight;

  // The ink laid out so far, and the advance of the spaces and tabs in front
  // of it. A stack without ink moves the pen as well, but is no indentation.
  bool hasInk = false;
  double inkMin = 0.0;
  double inkMax = 0.0;
  double leadingAdvance = 0.0;
  // Where the edge that tab stops are measured from is, as the pen sees it.
  // A left-attached line ends up with its ink the leading advance from the
  // insertion point (see updateAddLine()), so that is where its stops count
  // from. A centered or right-attached line is anchored on its ink, and its
  // leading blanks are without effect: its stops count from its first ink.
  const auto stopOrigin = [&]() {
    if (!hasInk) {
      return letterPosition.x - leadingAdvance;
    }
    return leftAttached ? inkMin - leadingAdvance : inkMin;
  };
  // The ink behind a tab starts on the stop exactly, as the ink of a line
  // starts on the edge of the line: the left bearing of a letter shifts
  // neither. Otherwise the same stop would be at different places in two lines
  // that begin with different letters. What a tab opens is a field: its first
  // child, where its ink belongs, and its ink so far.
  bool tabPending = false;
  bool inTabField = false;
  unsigned fieldFirst = 0;
  double fieldStart = 0.0;
  double fieldInkMin = 0.0;
  double fieldInkMax = 0.0;
  double inkMaxBeforeField = 0.0;

  for (const auto &cluster : lc::textbidi::visualClusters(
           plainText, direction,
           m_data.legacyRtlLayout && direction == Qt::RightToLeft)) {
    RS_Vector clusterOrigin = letterPosition;
    for (int offset = 0; offset < cluster.length; ++offset) {
      const int logIdx = cluster.start + offset;
      const auto &seg = segments[logIdx];
      const unsigned firstAdded = oneLine.count();
      switch (seg.kind) {
      case LC_BidiSegment::Char: {
        char32_t scalar = seg.codepoint.unicode();
        if (seg.codepoint.isHighSurrogate() &&
            offset + 1 < cluster.length &&
            segments[logIdx + 1].codepoint.isLowSurrogate()) {
          scalar = QChar::surrogateToUcs4(
              seg.codepoint, segments[logIdx + 1].codepoint);
          ++offset;
        }
        const auto category = QChar::category(scalar);
        if (category == QChar::Other_Format ||
            category == QChar::Other_Control) {
          break;
        }
        RS_Font *segFont = seg.font;
        if (segFont == nullptr) {
          // Fallback: should not normally happen, but stay defensive.
          segFont = RS_FONTLIST->requestFont(m_data.style);
        }
        if (segFont != nullptr) {
          if (cluster.rightToLeft)
            scalar = QChar::mirroredChar(scalar);
          const auto glyph = QString::fromUcs4(&scalar, 1);
          if (category == QChar::Mark_NonSpacing ||
              category == QChar::Mark_Enclosing) {
            auto markPosition = clusterOrigin;
            addLetter(oneLine, glyph, *segFont, letterSpace, markPosition, seg.widthFactor);
          } else {
            addLetter(oneLine, glyph, *segFont, letterSpace, letterPosition, seg.widthFactor);
          }
        }
        break;
      }
      case LC_BidiSegment::Space:
        letterPosition.x += seg.width;
        if (!hasInk) {
          leadingAdvance += seg.width;
        } else if (tabPending) {
          fieldStart += seg.width;
        }
        break;
      case LC_BidiSegment::Tab: {
        if (!flowsFromLeft) {
          letterPosition.x += seg.width;
          break;
        }
        const double origin = stopOrigin();
        // The pen of a font without letter spacing can be left of the ink.
        const double reached = hasInk ? std::max(letterPosition.x, inkMax) : letterPosition.x;
        const double stop = nextTabStop(reached - origin);
        if (!std::isfinite(stop)) {
          break;
        }
        letterPosition.x = stop + origin;
        if (!hasInk) {
          // in front of all ink the tab is part of the indentation of the line
          leadingAdvance = stop;
        } else {
          tabPending = true;
          inTabField = false;
          fieldFirst = oneLine.count();
          fieldStart = letterPosition.x;
          inkMaxBeforeField = inkMax;
        }
        break;
      }
      case LC_BidiSegment::Stack: {
        // The parts are measured from where they start, so that blanks in front
        // of a numerator widen the stack rather than push it into what follows.
        // The parts are texts of their own: they get the width factor too.
        const QString widthPrefix = widthFactorCommand(seg.widthFactor);
        double upperWidth = 0.0;
        if (!seg.upperText.isEmpty()) {
          RS_MText *upper = createUpperLower(
              widthPrefix + seg.upperText, m_data, letterPosition + RS_Vector{0., 9.});
          oneLine.addEntity(upper);
          upper->reparent(&oneLine);
          upperWidth = upper->getUsedTextWidth();
        }
        double lowerWidth = 0.0;
        if (!seg.lowerText.isEmpty()) {
          RS_MText *lower = createUpperLower(
              widthPrefix + seg.lowerText, m_data, letterPosition + RS_Vector{0., 4.});
          oneLine.addEntity(lower);
          lower->reparent(&oneLine);
          lowerWidth = lower->getUsedTextWidth();
        }
        letterPosition.x += std::max(upperWidth, lowerWidth);
        letterPosition.x += letterSpace.x * seg.widthFactor;
        break;
      }
      }

      // The ink of what this segment added to the line.
      bool addedInk = false;
      double addedMin = 0.0;
      double addedMax = 0.0;
      for (unsigned index = firstAdded; index < oneLine.count(); ++index) {
        const RS_Entity *added = oneLine.entityAt(static_cast<int>(index));
        if (added == nullptr || !added->hasValidBorders()) {
          continue;
        }
        addedMin = addedInk ? std::min(addedMin, added->getMin().x) : added->getMin().x;
        addedMax = addedInk ? std::max(addedMax, added->getMax().x) : added->getMax().x;
        addedInk = true;
      }
      if (!addedInk) {
        continue;
      }
      if (tabPending) {
        // the first ink of the field
        tabPending = false;
        inTabField = true;
        fieldInkMin = addedMin;
        fieldInkMax = addedMax;
      } else if (inTabField) {
        fieldInkMin = std::min(fieldInkMin, addedMin);
        fieldInkMax = std::max(fieldInkMax, addedMax);
      }
      if (inTabField && fieldInkMin != fieldStart) {
        // Put the leftmost ink of the field on its start. That is the bearing
        // of its first letter, and more when a later letter reaches further
        // left, which happens in a font whose spacing is all in its bearings.
        const RS_Vector shift{fieldStart - fieldInkMin, 0.0};
        for (unsigned index = fieldFirst; index < oneLine.count(); ++index) {
          if (RS_Entity *placed = oneLine.entityAt(static_cast<int>(index))) {
            placed->move(shift);
          }
        }
        letterPosition.x += shift.x;
        clusterOrigin.x += shift.x;
        addedMin += shift.x;
        addedMax += shift.x;
        fieldInkMin = fieldStart;
        fieldInkMax += shift.x;
      }
      if (!hasInk) {
        hasInk = true;
        inkMin = addedMin;
        inkMax = addedMax;
      } else if (inTabField) {
        // a field is right of everything in front of its tab
        inkMax = std::max(inkMaxBeforeField, fieldInkMax);
      } else {
        inkMin = std::min(inkMin, addedMin);
        inkMax = std::max(inkMax, addedMax);
      }
    }
  }

  segments.clear();
  return flowsFromLeft && hasInk ? leadingAdvance : 0.0;
}

void RS_MText::alignVertically() {
    // Vertical Align:
    switch (m_data.valign) {
        case RS_MTextData::VATop: {
            // no change
            break;
        }
        case RS_MTextData::VAMiddle: {
            RS_EntityContainer::move({0., 0.5 * m_usedTextHeight});
            break;
        }
        case RS_MTextData::VABottom: {
            // adjust corners for text lines
            RS_EntityContainer::move({0., m_usedTextHeight});
            break;
        }
        default: LC_ERR << __func__ << "(): line " << __LINE__ << ": invalid Invalid RS_MText::VAlign=" << m_data.valign;
            break;
    }
    for (RS_Entity* e : std::as_const(*this)) {
        const auto line = dynamic_cast<LC_TextLine*>(e);
        if (line != nullptr && line->hasValidBorders()) {
            auto corner = RS_Vector(line->getMin().rotate(m_data.insertionPoint, m_data.angle));
            RS_Vector size = line->getSize();
            line->setLeftBottomCorner(corner);
            line->setTextSize(size);
        }
    }
    rotateLinesRefs();

    RS_EntityContainer::rotate(m_data.insertionPoint, m_data.angle);

    forcedCalculateBorders();
}

void RS_MText::rotateLinesRefs() const {
    for (RS_Entity* e : std::as_const(*this)) {
        const auto line = dynamic_cast<LC_TextLine*>(e);
        if (line != nullptr && line->hasValidBorders()) {
            RS_Vector corner = line->getLeftBottomCorner();
            const RS_Vector size = line->getTextSize();
            RS_Vector shiftVector(size.y / 2, 0);
            shiftVector.rotate(m_data.angle + M_PI_2);

            RS_Vector baselineStart = corner + shiftVector;
            RS_Vector baselineEnd = corner + shiftVector + RS_Vector::polar(size.x, m_data.angle);

            //            baselineStart.rotate(m_data.insertionPoint, m_data.angle);
            line->setBaselineStart(baselineStart);

            //            baselineEnd.rotate(m_data.insertionPoint, m_data.angle);
            line->setBaselineEnd(baselineEnd);
        }
    }
}

/**
 * Used internally by update() to add a letter to one line
 *
 * @param oneLine
 * @param letter
 * @param font
 * @param letterSpace
 * @param letterPosition
 * @param oneLine the current entity container
 * @param letter the letter to add
 * @param font the font to use
 * @param letterSpace the letter width to use
 * @param letterPosition the current letter position; will be updated
 * after addition
 * @param widthFactor horizontal scale of the letter and its advance
 *
 */
void RS_MText::addLetter(LC_TextLine& oneLine, QString letterText, RS_Font& font, const RS_Vector& letterSpace, RS_Vector& letterPosition,
                         const double widthFactor) {
    RS_Font* glyphFont = RS_FONTLIST->fontForLetter(font, letterText);

    LC_LOG << "RS_MText::update: insert a letter at pos:(" << letterPosition.x << ", " << letterPosition.y << ")";

    const RS_InsertData d(letterText, letterPosition, RS_Vector(widthFactor, 1.0), 0.0, 1, 1,
                    RS_Vector(0.0, 0.0), glyphFont->getLetterList(), RS2::NoUpdate);

    const auto letterEntity{new RS_Insert(this, d)};
    letterEntity->setPen(RS_Pen(RS2::FlagInvalid));
    letterEntity->setLayer(nullptr);
    letterEntity->update();
    letterEntity->forcedCalculateBorders();

    // Add spacing, if the font is actually wider than word spacing
    // measured at normal width, so the rounding below does not depend on the factor
    double actualWidth = (letterEntity->getMax().x - letterEntity->getMin().x) / widthFactor;
    if (actualWidth >= font.getWordSpacing() + RS_TOLERANCE) {
      const double letterSpacing = std::max(1., letterSpace.x);
      const double wordSpacing = font.getWordSpacing();
        actualWidth = wordSpacing + letterSpacing - std::fmod(actualWidth - wordSpacing, letterSpacing);
    }
    LC_LOG << __LINE__ << ": actualWidth: " << actualWidth;

    letterPosition.x += actualWidth * widthFactor;

    oneLine.addEntity(letterEntity);

    // next letter position:
    letterPosition.x += letterSpace.x * widthFactor;
}

RS_MText* RS_MText::createUpperLower(QString text, const RS_MTextData& data, const RS_Vector& position) {
    RS_MTextData childData(position, 4.0, 100.0, RS_MTextData::VATop,
                          RS_MTextData::HALeft, data.drawingDirection,
                          RS_MTextData::Exact, 1.0, text, data.style, 0.0,
                          RS2::Update);
    childData.legacyRtlLayout = data.legacyRtlLayout;
    auto* line = new RS_MText(nullptr, childData);
    line->setLayer(nullptr);
    line->setPen(RS_Pen(RS2::FlagInvalid));
    line->calculateBorders();
    return line;
}

/**
 * Used internally by update() to add a text line created with
 * default values and alignment to this text container.
 *
 * @param textLine The text line.
 * @param lineCounter Line number.
 * @param leadingAdvance What flushBidiLine() returned for the line: how far
 * its first ink is from the edge a left-attached line starts at, in the units
 * the line was laid out in.
 *
 * @return  distance over the text base-line
 */
double RS_MText::updateAddLine(LC_TextLine* textLine, const int lineCounter, const double leadingAdvance) {
    constexpr double ls = 5.0 / 3.0;

    RS_DEBUG->print("RS_MText::updateAddLine: width: %f", textLine->getSize().x);

    // textLine->forcedCalculateBorders();
    // RS_DEBUG->print("RS_MText::updateAddLine: width 2: %f",
    // textLine->getSize().x);

    // Scale:
    const double scale = m_data.height / 9.0;
    textLine->scale(RS_Vector{0., 0.}, RS_Vector(scale, scale));

    textLine->forcedCalculateBorders();

    // Width the line uses, measured over its ink.
    double lineWidth = textLine->getSize().x;

    // Horizontal Align:
    if (textLine->hasValidBorders()) {
      switch (m_data.halign) {
        case RS_MTextData::HACenter:
            textLine->move(RS_Vector{-0.5 * (textLine->getMin().x + textLine->getMax().x), 0.});
            break;

        case RS_MTextData::HARight:
            textLine->move(RS_Vector{-textLine->getMax().x, 0.});
            break;

        default:
            // The ink of an unindented line starts at the insertion point,
            // whatever the left bearing of its first letter is. Indentation,
            // leading spaces and leading tabs move the ink on from there, and
            // count for the width. A line without ink has nothing to move.
            if (textLine->hasValidBorders()) {
                const double indentation = std::abs(scale) * leadingAdvance;
                textLine->move(RS_Vector{indentation - textLine->getMin().x, 0.});
                lineWidth += indentation;
            }
            break;
        }
    }

    // Update actual text size (before rotating, after scaling!):
    if (lineWidth > m_usedTextWidth) {
        m_usedTextWidth = lineWidth;
    }

    m_usedTextHeight += m_data.height * m_data.lineSpacingFactor * ls;

    // Gets the distance over text base-line (before rotating, after scaling!):
    const double textTail = textLine->hasValidBorders() ? textLine->getMin().y : 0.0;

    // Move:
    textLine->move(m_data.insertionPoint + RS_Vector{0., -m_data.height * lineCounter * m_data.lineSpacingFactor * ls});
    // Rotate:
    // textLine->rotate(m_data.insertionPoint, m_data.angle);

    textLine->setPen(RS_Pen(RS2::FlagInvalid));
    textLine->setLayer(nullptr);
    textLine->forcedCalculateBorders();

    addEntity(textLine);
    return textTail;
}

RS_Vector RS_MText::doGetNearestEndpoint(const RS_Vector& coord, double* dist, RS_Entity** entity) const {
    if (dist != nullptr) {
        *dist = m_data.insertionPoint.distanceTo(coord);
    }
    if (entity != nullptr) {
        *entity = const_cast<RS_MText*>(this);
    }
    return m_data.insertionPoint;
}

RS_VectorSolutions RS_MText::getRefPoints() const {
    return {m_data.insertionPoint};
}

RS_Vector RS_MText::doGetNearestRef(const RS_Vector& coord, double* dist) const {
    return RS_Entity::doGetNearestRef(coord, dist);
}

RS_Vector RS_MText::doGetNearestSelectedRef(const RS_Vector& coord, double* dist) const {
    return RS_Entity::doGetNearestSelectedRef(coord, dist);
}

void RS_MText::moveRef([[maybe_unused]] const RS_Vector& ref, const RS_Vector& offset) {
    move(offset);
}

void RS_MText::moveSelectedRef([[maybe_unused]] const RS_Vector& ref, const RS_Vector& offset) {
    move(offset);
}

void RS_MText::move(const RS_Vector& offset) {
    RS_EntityContainer::move(offset);
    m_data.insertionPoint.move(offset);
    //    update();
    for (RS_Entity* e : std::as_const(*this)) {
        const auto line = dynamic_cast<LC_TextLine*>(e);
        if (line != nullptr) {
            line->moveBaseline(offset);
        }
    }
    forcedCalculateBorders();
}

void RS_MText::rotate(const RS_Vector& center, const double angle) {
    RS_EntityContainer::rotate(center, angle);
    m_data.insertionPoint.rotate(center, angle);

    //    update();
    //    calculateBorders();

    for (RS_Entity* e : std::as_const(*this)) {
        const auto line = dynamic_cast<LC_TextLine*>(e);
        if (line != nullptr) {
            RS_Vector corner = line->getLeftBottomCorner();
            //            corner.rotate(oldInsertionPoint, -m_data.angle);
            corner.rotate(center, angle);
            line->setLeftBottomCorner(corner);
        }
    }

    m_data.angle = RS_Math::correctAngle(m_data.angle + angle);

    rotateLinesRefs();
}

// fixme - sand - check whether this function is actually used
void RS_MText::rotate(const RS_Vector& center, const RS_Vector& angleVector) {
    RS_EntityContainer::rotate(center, angleVector);
    m_data.insertionPoint.rotate(center, angleVector);
    m_data.angle = RS_Math::correctAngle(m_data.angle + angleVector.angle());
    /*   RS_Vector lineRotationVector(angleVector.angle());
       for (RS_Entity *e: std::as_const(entities)) {
           auto line = dynamic_cast<LC_TextLine *> (e);
           if (line != nullptr) {
               RS_Vector corner = line->getLeftBottomCorner();
               corner.rotate(center, lineRotationVector);
           }
       }
       m_data.angle = RS_Math::correctAngle(m_data.angle + angleVector.angle());
       rotateLinesRefs();
       */
    update();
}

void RS_MText::scale(const RS_Vector& center, const RS_Vector& factor) {
    m_data.insertionPoint.scale(center, factor);
    m_data.width *= factor.x;
    m_data.height *= factor.x;
    update();
}

void RS_MText::mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
    m_data.insertionPoint.mirror(axisPoint1, axisPoint2);
    // double ang = axisPoint1.angleTo(axisPoint2);
    const bool readable = RS_Math::isAngleReadable(m_data.angle);

    RS_Vector vec = RS_Vector::polar(1.0, m_data.angle);
    vec.mirror(RS_Vector(0.0, 0.0), axisPoint2 - axisPoint1);
    m_data.angle = vec.angle();

    bool corr = false;
    m_data.angle = RS_Math::makeAngleReadable(m_data.angle, readable, &corr);

    if (corr) {
        if (m_data.halign == RS_MTextData::HALeft) {
            m_data.halign = RS_MTextData::HARight;
        }
        else if (m_data.halign == RS_MTextData::HARight) {
            m_data.halign = RS_MTextData::HALeft;
        }
    }
    else {
        if (m_data.valign == RS_MTextData::VATop) {
            m_data.valign = RS_MTextData::VABottom;
        }
        else if (m_data.valign == RS_MTextData::VABottom) {
            m_data.valign = RS_MTextData::VATop;
        }
    }
    update();
}

bool RS_MText::hasEndpointsWithinWindow(const RS_Vector& /*v1*/, const RS_Vector& /*v2*/) const {
    return false;
}

/**
 * Implementations must stretch the given range of the entity
 * by the given offset.
 */
void RS_MText::stretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner, const RS_Vector& offset) {
    if (getMin().isInWindow(firstCorner, secondCorner) && getMax().isInWindow(firstCorner, secondCorner)) {
        move(offset);
    }
}

/**
 * Dumps the point's m_data to stdout.
 */
std::ostream& operator<<(std::ostream& os, const RS_MText& p) {
    os << " Text: " << p.getData() << "\n";
    return os;
}

#define DEBUG_LINE_POINTS_

void RS_MText::draw(RS_Painter* painter) {
#ifdef DEBUG_LINE_POINTS
    painter->drawRect(view->toGui(getMin()), view->toGui(getMax()));
#endif

    const bool drawAsDraft = painter->isTextLineNotRenderable(getHeight());
    if (drawAsDraft) {
        drawDraft(painter);
        return;
    }

    for (RS_Entity* entity : std::as_const(*this)) {
        painter->drawAsChild(entity);

#ifdef DEBUG_LINE_POINTS
        auto line = dynamic_cast<LC_TextLine*>(entity); if (line != nullptr) {
            painter->drawRect(view->toGui(line->getBaselineStart()) - 2, view->toGui(line->getBaselineStart()) + 2);
            painter->drawRect(view->toGui(line->getLeftBottomCorner()) - 4, view->toGui(line->getLeftBottomCorner()) + 4);
        }
#endif
    }
}

void RS_MText::drawDraft(RS_Painter* painter) {
#ifdef DEBUG_LINE_POINTS
    painter->drawRect(painter->toGui(getMin()), painter->toGui(getMax()));
#endif
    for (RS_Entity* entity : std::as_const(*this)) {
        const auto line = dynamic_cast<LC_TextLine*>(entity);
        if (line != nullptr && line->hasValidBorders()) {
            painter->drawLineWCS(line->getBaselineStart(), line->getBaselineEnd());
        }
    }
}

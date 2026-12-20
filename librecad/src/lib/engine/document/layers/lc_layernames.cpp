// SPDX-License-Identifier: GPL-2.0-or-later
#include "lc_layernames.h"

#include <cctype>
#include <QHash>
#include <QSet>
#include "lc_layerreferences.h"
#include "../lc_symbolnames.h"
#include "rs_graphic.h"
#include "rs_layer.h"

namespace {
// Match dxfWriter::writeUtf8Caps and the DWG writer's layer handle lookup.
// Qt's Unicode case folding would merge additional, distinct spellings.
QByteArray writerKey(const QString& name) {
    auto key = name.toUtf8();
    for (char& ch : key) {
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return key;
}

QString displayName(QString name) {
    if (name.size() > 100) {
        name = name.left(48) + QStringLiteral("…") + name.right(48);
    }
    for (auto& ch : name) {
        if (ch.category() == QChar::Other_Control) {
            ch = QChar::ReplacementCharacter;
        }
    }
    return name;
}

bool isXref(const RS_Graphic& graphic, const QString& name) {
    if (!name.contains('|') || name.startsWith('|') || name.endsWith('|') || name.contains("||")) {
        return false;
    }
    const auto* entry = graphic.dwgAdvancedMetadata().findLayerTableEntryByName(name.toStdString());
    return entry && (entry->flags & 16);
}

enum class Target { Other, Dxf, Dwg };

Target targetFor(RS2::FormatType format) {
    switch (format) {
    case RS2::FormatDXFRW12:
    case RS2::FormatDXFRW14:
    case RS2::FormatDXFRW2000:
    case RS2::FormatDXFRW2004:
    case RS2::FormatDXFRW:
    case RS2::FormatDXFRW2010:
    case RS2::FormatDXFRW2013:
    case RS2::FormatDXFRW2018:
        return Target::Dxf;
#ifdef DWGSUPPORT
    case RS2::FormatDWG:
    case RS2::FormatDWG2004:
    case RS2::FormatDWG2007:
    case RS2::FormatDWG2010:
    case RS2::FormatDWG2013:
    case RS2::FormatDWG2018:
        return Target::Dwg;
#endif
    default:
        return Target::Other;
    }
}
} // namespace

QString LC_LayerNames::blockingError(const RS_Graphic& graphic, RS2::FormatType format) {
    const auto target = targetFor(format);
    if (target == Target::Other) {
        return {};
    }
    const bool foldsCase = target == Target::Dwg || format == RS2::FormatDXFRW12;
    QHash<QByteArray, QString> seen;
    for (unsigned i = 0; i < graphic.countLayers(); ++i) {
        const auto name = graphic.layerAt(i)->getName();
        // The filter passes layer names through NUL-terminated strings.
        // ASCII DXF also rejects CR/LF in a single group value.
        if (name.contains(QChar::Null)) {
            return tr("“%1” contains a null character. Rename this layer.").arg(displayName(name));
        }
        if (target == Target::Dxf && (name.contains('\r') || name.contains('\n'))) {
            return tr("“%1” contains a line break. Rename this layer.").arg(displayName(name));
        }
        if (!foldsCase) {
            continue;
        }
        const auto key = writerKey(name);
        const auto first = seen.constFind(key);
        if (first != seen.cend()) {
            return tr("“%1” and “%2” would be written as the same layer. Rename one or use a newer DXF format.")
                .arg(displayName(first.value()), displayName(name));
        }
        seen.insert(key, name);
    }
    return {};
}

QString LC_LayerNames::warnings(RS_Graphic& graphic, RS2::FormatType format) {
    if (targetFor(format) == Target::Other) {
        return {};
    }
    const bool legacy = format == RS2::FormatDXFRW12 || format == RS2::FormatDXFRW14 ||
                        graphic.getVariableInt("$EXTNAMES", 1) == 0;
    auto reason = [&](const QString& name) -> QString {
        if (name.trimmed().isEmpty()) {
            return tr("empty name");
        }
        const bool xref = isXref(graphic, name);
        for (const QChar ch : name) {
            if (ch.category() == QChar::Other_Control) {
                return tr("control character");
            }
            if (LC_SymbolNames::reservedCharacters().contains(ch) && !(xref && ch == '|')) {
                return tr("reserved character “%1”").arg(ch);
            }
        }
        // The filter rebuilds LAYER flags from local properties. Even a
        // valid xref separator can lose its qualification on export.
        if (xref) {
            return tr("external reference qualification may be lost");
        }
        if (legacy && !LC_SymbolNames::fitsR12Name(name)) {
            return tr("legacy names allow up to 31 letters (A–Z, a–z), digits, $, - or _");
        }
        if (name.size() > 255 && name.toUcs4().size() > 255) {
            return tr("longer than 255 characters");
        }
        return {};
    };

    QStringList lines;
    int remaining = 0;
    auto report = [&](const QString& name, const QString& issue) {
        if (lines.size() < 8) {
            lines.append(tr("“%1” — %2").arg(displayName(name), issue));
        } else {
            ++remaining;
        }
    };
    QHash<QByteArray, QString> seen;
    for (unsigned i = 0; i < graphic.countLayers(); ++i) {
        const auto name = graphic.layerAt(i)->getName();
        auto issue = reason(name);
        const auto key = writerKey(name);
        const auto first = seen.constFind(key);
        if (first == seen.cend()) {
            seen.insert(key, name);
        } else if (issue.isEmpty()) {
            issue = tr("differs only in case from “%1”").arg(displayName(first.value()));
        }
        if (!issue.isEmpty()) {
            report(name, issue);
        }
    }

    // Group 8 names (including implicit layers) and the active layer are
    // in the layer list. XDATA may hold names that were never declared.
    QSet<QString> missing;
    LC_LayerReferences::visit(graphic, false, [&](const RS_Entity& entity) {
        for (const auto& value : entity.getDrwExtData()) {
            if (!LC_LayerReferences::isName(value.get())) {
                continue;
            }
            const auto name = QString::fromStdString(*value->content.s);
            if (!graphic.findLayer(name) && !missing.contains(name)) {
                report(name, tr("extended data refers to a missing layer"));
                missing.insert(name);
            }
        }
    });
    if (remaining) {
        lines.append(tr("… and %1 more").arg(remaining));
    }
    return lines.join('\n');
}

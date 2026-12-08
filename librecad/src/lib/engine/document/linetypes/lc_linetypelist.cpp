/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2026 LibreCAD.org
 Copyright (C) 2026 Dongxu Li (github.com/dxli)

 This program is free software; you can redistribute it and/or
 modify it under the terms of the GNU General Public License
 as published by the Free Software Foundation; either version 2
 of the License, or (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 ******************************************************************************/

#include "lc_linetypelist.h"

#include <QtAlgorithms>

#include <algorithm>
#include <cmath>

#include "lc_linetypenames.h"

namespace {
// The row a built-in entry was seeded from, whatever spelling it holds now.
const LC_LineTypeNames::BuiltinMetric* seedOf(const LC_LineType& entry) {
    if (entry.origin != LC_LineType::Origin::BuiltIn) {
        return nullptr;
    }
    return LC_LineTypeNames::builtinMetric(LC_LineTypeNames::nameToLineType(entry.key()));
}

bool padded(const QString& name) {
    return name.trimmed() != name;
}

// A record RS_FilterDXFRW::writeLType() substitutes for a built-in: its name
// passes tableNameEquals() against the canonical one, so it is unpadded and
// ASCII (NFC folds U+212A KELVIN SIGN to K; the writer's byte compare does not).
bool substitutable(const QString& name) {
    if (padded(name)) {
        return false;
    }
    for (const QChar c : name) {
        if (c.unicode() >= 0x80) {
            return false;
        }
    }
    return true;
}

// Unpadded beats padded, then the smaller byte sequence (the archive's map
// order); an exact repeat replaces the earlier one.
bool outranks(const QString& candidate, const QString& holder) {
    if (padded(candidate) != padded(holder)) {
        return padded(holder);
    }
    return candidate.toStdString() <= holder.toStdString();
}
}

LC_LineTypeList::LC_LineTypeList() {
    seedBuiltins();
    setModified(false);
}

LC_LineTypeList::~LC_LineTypeList() {
    qDeleteAll(m_entries);
}

void LC_LineTypeList::seedBuiltins() {
    for (const auto& row : LC_LineTypeNames::builtinMetrics()) {
        auto* entry = new LC_LineType(LC_LineTypeNames::lineTypeToName(row.type));
        entry->description = QString::fromUtf8(row.description);
        entry->pattern = row.pattern;
        entry->origin = LC_LineType::Origin::BuiltIn;
        m_entries.append(entry);
    }
}

void LC_LineTypeList::clear() {
    qDeleteAll(m_entries);
    m_entries.clear();
    m_removedKeys.clear();
    seedBuiltins();
    setModified(true);
}

LC_LineType* LC_LineTypeList::find(const QString& name) const {
    const QString key = LC_LineTypeNames::foldName(name.trimmed());
    for (LC_LineType* entry : m_entries) {
        if (entry->key() == key) {
            return entry;
        }
    }
    return nullptr;
}

// The canonical spelling of a built-in row is LibreCAD's own, and a file does
// not replace it. An alias such as ACAD_ISO02W100 is a line type a drawing
// may hold of its own, so a file may bring it.
bool LC_LineTypeList::isBuiltInName(const QString& name) {
    const QString key = LC_LineTypeNames::foldName(name);
    if (key == QStringLiteral("BYLAYER") || key == QStringLiteral("BYBLOCK")) {
        return true;
    }
    if (!LC_LineTypeNames::isKnownName(name)) {
        return false;
    }
    const RS2::LineType type = LC_LineTypeNames::nameToLineType(name);
    return key ==
           LC_LineTypeNames::foldName(LC_LineTypeNames::lineTypeToName(type));
}

bool LC_LineTypeList::remove(const QString& name) {
    const QString trimmed = name.trimmed();
    if (isBuiltInName(trimmed)) {
        return false;
    }
    LC_LineType* entry = find(trimmed);
    if (entry == nullptr) {
        return false;
    }
    m_removedKeys.insert(entry->key());
    m_entries.removeOne(entry);
    delete entry;
    setModified(true);
    return true;
}

bool LC_LineTypeList::rename(const QString& oldName, const QString& newName) {
    const QString oldTrimmed = oldName.trimmed();
    if (isBuiltInName(oldTrimmed)) {
        return false;
    }
    LC_LineType* entry = find(oldTrimmed);
    if (entry == nullptr) {
        return false;
    }
    const QString trimmed = newName.trimmed();
    if (isBuiltInName(trimmed) ||
        LC_LineType::checkName(trimmed) != LC_LineType::NameCheck::Ok) {
        return false;
    }
    // The entry itself holds a spelling-only key; any other holder is a twin.
    if (find(trimmed) != nullptr) {
        return false;
    }
    m_removedKeys.insert(entry->key());
    entry->name = trimmed;
    // No archived record carries the new name.
    entry->hasImportedRecord = false;
    entry->definitionReplaced = false;
    setModified(true);
    return true;
}

bool LC_LineTypeList::isRemoved(const QString& name) const {
    const QString key = LC_LineTypeNames::foldName(name.trimmed());
    return m_removedKeys.contains(key) && find(key) == nullptr;
}

QStringList LC_LineTypeList::namesOutsideR12() const {
    QStringList names;
    for (const LC_LineType* entry : m_entries) {
        if (!LC_LineType::fitsR12Name(entry->name)) {
            names.append(entry->name);
        }
    }
    return names;
}

LC_LineType* LC_LineTypeList::add(LC_LineType* entry) {
    if (entry == nullptr || m_entries.contains(entry)) {
        return entry;
    }
    // the name is the drawing's again, so no record of it stays removed
    m_removedKeys.remove(entry->key());
    LC_LineType* existing = find(entry->name);
    if (existing == nullptr) {
        m_entries.append(entry);
        setModified(true);
        return entry;
    }
    const auto* seed = seedOf(*existing);
    if (seed != nullptr && !substitutable(entry->name)) {
        // The DXF writer emits such a record as its own LTYPE and writes the
        // built-in from the literal, so it is no record for this entry.
        delete entry;
        return existing;
    }
    // a seed is no record: the first record for its name takes it over
    const bool untouchedSeed = seed != nullptr && !existing->hasImportedRecord;
    if (untouchedSeed || outranks(entry->name, existing->name)) {
        if (seed != nullptr && entry->pattern.empty() && !seed->pattern.empty()) {
            // a record that only names a built-in keeps its dashes (writeLType)
            entry->pattern = seed->pattern;
            if (entry->description.isEmpty()) {
                entry->description = QString::fromUtf8(seed->description);
            }
        }
        if (existing->name != entry->name || existing->pattern != entry->pattern ||
            existing->description != entry->description ||
            existing->definitionReplaced != entry->definitionReplaced) {
            existing->name = entry->name;
            existing->description = entry->description;
            existing->pattern = entry->pattern;
            existing->definitionReplaced = entry->definitionReplaced;
            setModified(true);
        }
    }
    if (entry->hasImportedRecord && !existing->hasImportedRecord) {
        existing->hasImportedRecord = true;
        setModified(true);
    }
    delete entry;
    return existing;
}

bool LC_LineTypeList::redefine(const QString& name, const std::vector<double>& pattern,
                               const QString& description, bool replacePattern) {
    LC_LineType* entry = find(name);
    if (entry == nullptr || isBuiltInName(name.trimmed())) {
        return false;
    }
    // The file's record still names the object, and the writer saves this
    // table definition over it, so the spelling and import flags stay.
    if (replacePattern) {
        entry->pattern = pattern;
        entry->definitionReplaced = true;
    }
    entry->description = description;
    setModified(true);
    return true;
}

bool LC_LineTypeList::redefinesBuiltIn(const LC_LineType& entry) {
    if (entry.pattern.empty() || !LC_LineTypeNames::isKnownName(entry.key())) {
        return false;
    }
    const LC_LineTypeNames::BuiltinMetric* seed =
        LC_LineTypeNames::builtinMetric(LC_LineTypeNames::nameToLineType(entry.key()));
    // A line type without dashes has no pattern to redefine.
    if (seed == nullptr || seed->pattern.empty()) {
        return false;
    }
    return !patternMatchesSeed(entry);
}

bool LC_LineTypeList::patternMatchesSeed(const LC_LineType& entry) {
    if (entry.pattern.empty()) {
        return false;
    }
    // The name decides the seed, so an alias compares with its enum's row.
    const LC_LineTypeNames::BuiltinMetric* seed =
        LC_LineTypeNames::builtinMetric(LC_LineTypeNames::nameToLineType(entry.key()));
    // SolidLine and every vendor name that folds to it have no dashes to match.
    if (seed == nullptr || seed->pattern.empty()) {
        return false;
    }
    // An untouched seed holds the row's own list.
    if (entry.pattern == seed->pattern) {
        return true;
    }
    const std::vector<double> actual = LC_LineTypeNames::canonicalDashes(entry.pattern);
    const std::vector<double> expected = LC_LineTypeNames::canonicalDashes(seed->pattern);
    if (actual.empty() || actual.size() != expected.size()) {
        return false;
    }
    // RS_TOLERANCE relative to the longer element: it holds for a 0.15 tiny
    // dash and a 63.5 long one alike, and is the engine's established length
    // tolerance. A pair of exact zeros also matches.
    for (std::size_t i = 0; i < actual.size(); ++i) {
        const double scale = std::max(std::abs(actual[i]), std::abs(expected[i]));
        if (std::abs(actual[i] - expected[i]) > RS_TOLERANCE * scale) {
            return false;
        }
    }
    return true;
}

void LC_LineTypeList::take(const LC_LineType* incoming) {
    if (incoming->origin == LC_LineType::Origin::BuiltIn) {
        return; // this list seeded its own
    }
    LC_LineType* existing = find(incoming->name);
    if (existing == nullptr) {
        // a copy: the other list may be freed before this one
        auto* copy = new LC_LineType(incoming->name);
        copy->description = incoming->description;
        copy->pattern = incoming->pattern;
        add(copy);
    } else if (existing->pattern.empty() && !incoming->pattern.empty()) {
        // a record that only names a line type loses to a definition;
        // the spelling and the record stay this drawing's
        existing->pattern = incoming->pattern;
        setModified(true);
    }
}

void LC_LineTypeList::merge(const LC_LineTypeList& source) {
    for (const LC_LineType* incoming : source.m_entries) {
        take(incoming);
    }
}

void LC_LineTypeList::merge(const LC_LineTypeList& source, const std::vector<QString>& names) {
    for (const QString& name : names) {
        const LC_LineType* incoming = source.find(name);
        // an entry without dashes defines nothing to bring
        if (incoming != nullptr && !incoming->pattern.empty()) {
            take(incoming);
        }
    }
}

void LC_LineTypeList::merge(const LC_LineType& entry) {
    // A record that only names a line type, or names nothing, brings nothing.
    if (entry.key().isEmpty() || entry.pattern.empty()) {
        return;
    }
    take(&entry);
}

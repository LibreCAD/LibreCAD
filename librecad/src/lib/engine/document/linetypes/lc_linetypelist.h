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

#ifndef LC_LINETYPELIST_H
#define LC_LINETYPELIST_H

#include <QList>
#include <QSet>
#include <QStringList>

#include "lc_linetype.h"

/**
 * The line types of a drawing, the 35 built-ins first, one entry per key().
 * The list owns its entries: add() keeps or deletes its argument, like
 * RS_LayerList::add().
 */
class LC_LineTypeList {
public:
    LC_LineTypeList();
    ~LC_LineTypeList();
    LC_LineTypeList(const LC_LineTypeList&) = delete;
    LC_LineTypeList& operator=(const LC_LineTypeList&) = delete;
    /// frees every entry and seeds the built-ins again
    void clear();

    unsigned count() const {
        return m_entries.count();
    }

    LC_LineType* at(unsigned i) const {
        return m_entries.at(i);
    }

    /// by key(): blanks around the name, ASCII case and Unicode form do not matter
    LC_LineType* find(const QString& name) const;
    /// takes ownership; returns the entry that holds the key afterwards
    LC_LineType* add(LC_LineType* entry);
    /// whether a file may not replace this name: a built-in's own spelling
    static bool isBuiltInName(const QString& name);
    /// deletes the entry; refuses a missing name and a built-in
    bool remove(const QString& name);
    /// renames the entry; refuses a missing or built-in name, an invalid or
    /// held new name, and a change of spelling only
    bool rename(const QString& oldName, const QString& newName);
    /// names, in table order, that an R12 symbol table cannot hold
    QStringList namesOutsideR12() const;
    /// whether the program removed this name and holds none of it now
    bool isRemoved(const QString& name) const;
    /// copies the entries of another list whose key this one lacks, but no
    /// built-in; an entry here without dashes takes those of its twin there
    void merge(const LC_LineTypeList& source);
    /// merge(), of the entries these names find there that have dashes
    void merge(const LC_LineTypeList& source, const std::vector<QString>& names);
    /// merge(), of one entry that has dashes
    void merge(const LC_LineType& entry);
    /// Whether an entry's dashes are the seed's, within a tolerance: the name
    /// decides the seed, so an alias compares with its enum's row; reads the
    /// built-in table only.
    static bool patternMatchesSeed(const LC_LineType& entry);
    /// Whether the entry redraws a built-in that has dashes of its own with other
    /// dashes, so the drawing paints that built-in from this entry.
    static bool redefinesBuiltIn(const LC_LineType& entry);
    /// Replaces the definition of an existing entry, keeping its spelling and
    /// import flags; refuses a missing entry and a built-in name. Set
    /// replacePattern to false to update the description alone.
    bool redefine(const QString& name, const std::vector<double>& pattern,
                  const QString& description, bool replacePattern = true);

    bool isModified() const {
        return m_modified;
    }

    void setModified(bool m) {
        m_modified = m;
    }

private:
    void seedBuiltins();
    void take(const LC_LineType* incoming);

    QList<LC_LineType*> m_entries;
    /// keys the program removed; add() forgets one that comes back
    QSet<QString> m_removedKeys;
    bool m_modified = false;
};

#endif

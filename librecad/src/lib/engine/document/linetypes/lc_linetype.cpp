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

#include "lc_linetype.h"

#include <QChar>

#include "lc_linetypenames.h"

namespace {
// The characters a line type name may not hold: a name rides in a file line,
// a DXF record and a dialog alike.
const QString& reservedCharacters() {
    static const QString reserved = QStringLiteral("<>/\\\":;?*|,=`");
    return reserved;
}
}

LC_LineType::LC_LineType(const QString& name) : name{name} {
}

// The pen trims before it folds (RS_Pen::setLineTypeName); libdxfrw does not.
QString LC_LineType::key() const {
    return LC_LineTypeNames::foldName(name.trimmed());
}

LC_LineType::NameCheck LC_LineType::checkName(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        return NameCheck::Empty;
    }
    if (trimmed.size() > 255) {
        return NameCheck::TooLong;
    }
    for (const QChar c : trimmed) {
        // Every C0, DEL and C1 character is control, not only ASCII.
        if (c.category() == QChar::Other_Control) {
            return NameCheck::ControlCharacter;
        }
        if (reservedCharacters().contains(c)) {
            return NameCheck::ReservedCharacter;
        }
    }
    return NameCheck::Ok;
}

bool LC_LineType::isValidName(const QString& name) {
    return checkName(name) == NameCheck::Ok;
}

bool LC_LineType::fitsR12Name(const QString& name) {
    if (name.size() < 1 || name.size() > 31) {
        return false;
    }
    for (const QChar c : name) {
        const ushort u = c.unicode();
        const bool asciiLetter = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z');
        const bool asciiDigit = (u >= '0' && u <= '9');
        if (!asciiLetter && !asciiDigit && u != '$' && u != '-' && u != '_') {
            return false;
        }
    }
    return true;
}

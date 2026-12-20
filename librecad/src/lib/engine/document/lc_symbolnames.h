// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>

namespace LC_SymbolNames {
inline const QString& reservedCharacters() {
    static const QString reserved = QStringLiteral("<>/\\\":;?*|,=`");
    return reserved;
}

inline bool fitsR12Name(const QString& name) {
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
} // namespace LC_SymbolNames

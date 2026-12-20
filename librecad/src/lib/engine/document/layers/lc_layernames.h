// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QCoreApplication>
#include "rs.h"

class RS_Graphic;

class LC_LayerNames {
    Q_DECLARE_TR_FUNCTIONS(LC_LayerNames)
public:
    // Nonempty when the writer cannot represent the supplied layer names.
    static QString blockingError(const RS_Graphic& graphic, RS2::FormatType format);
    static QString warnings(RS_Graphic& graphic, RS2::FormatType format);
};

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QCoreApplication>
#include "rs.h"

class RS_Graphic;

class LC_LayerNames {
    Q_DECLARE_TR_FUNCTIONS(LC_LayerNames)
public:
    // A nonempty collision means this writer cannot keep the layers distinct.
    static QString collision(const RS_Graphic& graphic, RS2::FormatType format);
    static QString warnings(RS_Graphic& graphic, RS2::FormatType format);
};

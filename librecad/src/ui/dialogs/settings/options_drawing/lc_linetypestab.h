/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 * ********************************************************************************
 */

#ifndef LC_LINETYPESTAB_H
#define LC_LINETYPESTAB_H

#include <QWidget>

#include "rs.h"

class LC_LineTypeList;

namespace Ui {
    class LC_LineTypesTab;
}

/// The Line Types tab of Drawing Preferences: a drawing's line types, the ones
/// it defines first, each with a picture of its dashes.
class LC_LineTypesTab : public QWidget {
    Q_OBJECT
public:
    explicit LC_LineTypesTab(QWidget* parent = nullptr);
    ~LC_LineTypesTab() override;
    void setLineTypeList(const LC_LineTypeList* list, RS2::Unit unit);
private:
    Ui::LC_LineTypesTab* ui;
};

#endif

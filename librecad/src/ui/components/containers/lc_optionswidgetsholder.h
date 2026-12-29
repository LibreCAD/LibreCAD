/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2024 LibreCAD.org
 Copyright (C) 2024 sand1024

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

#ifndef LC_OPTIONSWIDGETSHOLDER_H
#define LC_OPTIONSWIDGETSHOLDER_H

#include <QIcon>

#include "lc_snapoptionswidgetsholder.h"

namespace Ui {
    class LC_OptionsWidgetsHolder;
}

class LC_OptionsWidgetsHolder : public QWidget{
    Q_OBJECT
public:
    explicit LC_OptionsWidgetsHolder(QWidget *parent = nullptr);
    ~LC_OptionsWidgetsHolder() override;
    QSize minimumSizeHint() const override;
    void addOptionsWidget(QWidget* optionsWidget) const;
    void removeOptionsWidget(QWidget *optionsWidget) const;
    LC_SnapOptionsWidgetsHolder *getSnapOptionsHolder() const;
    void clearActionIcon();
public slots:
    void setCurrentQAction(const QAction *a);
protected:
    int m_iconSize = 24;
    bool m_hasActionIcon = false;
private:
    Ui::LC_OptionsWidgetsHolder *ui;
    void doSetIcon(const QIcon &icon, const QString& text) const;
};

#endif

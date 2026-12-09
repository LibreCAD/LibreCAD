/*
 * ********************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2026 LibreCAD.org
 * Copyright (C) 2026 sand1024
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

#ifndef COMBOBOXOPTION_H
#define COMBOBOXOPTION_H
#include <QFrame>
#include <QList>
#include <QPair>

namespace Ui {
    class ComboBoxOption;
}

class ComboBoxOption : public QFrame {
    Q_OBJECT
public:
    explicit ComboBoxOption(QWidget* parent);
    ~ComboBoxOption() override;
    void setTitle(const QString& title) const;
    void setOptionsList(const QList<QPair<QString, QString>>& options) const;
    void setCurrentOption(const QString& option);

protected:
    int m_lastSavedIndex;
    signals :
    void optionToSave(QString);

private
    slots :
    void saveIndexAndEmitOption();
    void setButtonState(int) const;

private:
    Ui::ComboBoxOption* ui;
};

#endif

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
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301,
 * USA.
 * ********************************************************************************
 */

#ifndef LC_FIELDCLICKSELECTION_H
#define LC_FIELDCLICKSELECTION_H

#include <QObject>

class QAbstractSpinBox;

/**
 * Selects the whole value of an input field when a mouse click gives it focus, so
 * that typing replaces the value. Later clicks position the caret as usual.
 *
 * Which fields do so is the user's choice (Application Preferences). An instance
 * installed as an event filter on the application covers the fields that are not
 * number fields of an LC_Dialog; those are registered by the dialog itself.
 */
class LC_FieldClickSelection : public QObject {
    Q_OBJECT
public:
    /** Stored in the settings, and the order of the items in the preferences combo box. */
    enum class Mode {
        PlaceCaret = 0,
        SelectDialogNumbers = 1,
        SelectAllFields = 2
    };

    explicit LC_FieldClickSelection(QObject* parent = nullptr);

    static Mode mode();
    static void attachToDialogNumber(QAbstractSpinBox* spinBox);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
};

#endif

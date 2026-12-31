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

#include "lc_fieldclickselection.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFocusEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QSpinBox>

#include "qg_commandedit.h"
#include "rs_settings.h"

namespace {
const QString FILTER_NAME = QStringLiteral("lcFieldClickSelection");

/**
 * Follows the clicks in one line editor. The field is the widget that owns the focus:
 * the editor itself, or the spin box or combo box around it.
 * The filter is a child of the editor, as a combo box may replace its editor.
 */
class EditorClickFilter : public QObject {
public:
    EditorClickFilter(QWidget* field, QLineEdit* editor, bool dialogNumber)
        : QObject(editor), m_field(field), m_editor(editor), m_dialogNumber(dialogNumber) {
        setObjectName(FILTER_NAME);
        field->installEventFilter(this);
        if (field != editor) {
            editor->installEventFilter(this);
        }
        connect(editor, &QLineEdit::selectionChanged, this, [this] {
            // A deliberate selection cancels replacement even if the drag returns to its start.
            if (m_editor->hasSelectedText()) {
                m_state = State::Idle;
            }
        });
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        const bool onEditor = watched == m_editor;
        if (event->type() == QEvent::FocusIn) {
            m_state = static_cast<QFocusEvent*>(event)->reason() == Qt::MouseFocusReason
                ? State::AwaitingPress : State::Idle;
        } else if (event->type() == QEvent::FocusOut || event->type() == QEvent::Hide
                   || event->type() == QEvent::UngrabMouse || event->type() == QEvent::KeyPress
                   || event->type() == QEvent::KeyRelease || event->type() == QEvent::MouseButtonDblClick) {
            m_state = State::Idle;
        } else if (event->type() == QEvent::MouseButtonPress) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            const bool select = m_state == State::AwaitingPress && onEditor
                && mouse->button() == Qt::LeftButton && mouse->buttons() == Qt::LeftButton
                && mouse->modifiers() == Qt::NoModifier && isEnabledByUser();
            m_state = select ? State::AwaitingRelease : State::Idle;
            m_pressPosition = mouse->position().toPoint();
        } else if (event->type() == QEvent::MouseMove && m_state == State::AwaitingRelease) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->buttons() != Qt::LeftButton || mouse->modifiers() != Qt::NoModifier
                || (mouse->position().toPoint() - m_pressPosition).manhattanLength()
                    >= QApplication::startDragDistance()) {
                m_state = State::Idle;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            const bool select = m_state == State::AwaitingRelease;
            m_state = State::Idle;
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (select && onEditor && !m_editor->hasSelectedText() && !m_editor->isReadOnly()
                && m_field->hasFocus() && mouse->button() == Qt::LeftButton
                && mouse->buttons() == Qt::NoButton && mouse->modifiers() == Qt::NoModifier
                && m_editor->rect().contains(mouse->position().toPoint())
                && (mouse->position().toPoint() - m_pressPosition).manhattanLength()
                    < QApplication::startDragDistance()) {
                selectValue();
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    enum class State { Idle, AwaitingPress, AwaitingRelease };

    bool isEnabledByUser() const {
        const auto mode = LC_FieldClickSelection::mode();
        return mode == LC_FieldClickSelection::Mode::SelectAllFields
            || (mode == LC_FieldClickSelection::Mode::SelectDialogNumbers && m_dialogNumber);
    }

    void selectValue() const {
        // A spin box leaves its prefix and suffix out of the selection.
        if (auto* spinBox = qobject_cast<QAbstractSpinBox*>(m_field)) {
            spinBox->selectAll();
        } else {
            m_editor->selectAll();
        }
    }

    QWidget* m_field;
    QLineEdit* m_editor;
    bool m_dialogNumber;
    State m_state = State::Idle;
    QPoint m_pressPosition;
};

bool isNumberField(const QObject* object) {
    // Date and time editors select one section at a time, so they are left alone.
    return qobject_cast<const QSpinBox*>(object) || qobject_cast<const QDoubleSpinBox*>(object);
}

QLineEdit* editorOf(QObject* field) {
    if (isNumberField(field)) {
        return field->findChild<QLineEdit*>();
    }
    if (const auto* comboBox = qobject_cast<QComboBox*>(field)) {
        return comboBox->lineEdit();
    }
    // The command line is for editing commands, not for replacing a value.
    return qobject_cast<QG_CommandEdit*>(field) ? nullptr : qobject_cast<QLineEdit*>(field);
}

void attach(QWidget* field, bool dialogNumber) {
    auto* editor = editorOf(field);
    if (editor != nullptr && editor->findChild<QObject*>(FILTER_NAME, Qt::FindDirectChildrenOnly) == nullptr) {
        new EditorClickFilter(field, editor, dialogNumber);
    }
}
}

LC_FieldClickSelection::LC_FieldClickSelection(QObject* parent)
    : QObject(parent) {
}

LC_FieldClickSelection::Mode LC_FieldClickSelection::mode() {
    const int stored = LC_GET_ONE_INT("Appearance", "FieldClickSelection", static_cast<int>(Mode::SelectDialogNumbers));
    switch (stored) {
        case static_cast<int>(Mode::PlaceCaret):
            return Mode::PlaceCaret;
        case static_cast<int>(Mode::SelectAllFields):
            return Mode::SelectAllFields;
        default:
            return Mode::SelectDialogNumbers;
    }
}

void LC_FieldClickSelection::attachToDialogNumber(QAbstractSpinBox* spinBox) {
    attach(spinBox, true);
}

bool LC_FieldClickSelection::eventFilter(QObject* watched, QEvent* event) {
    // Application filters run before those of the widget, so a filter attached here sees this event too.
    if (event->type() == QEvent::FocusIn
        && static_cast<QFocusEvent*>(event)->reason() == Qt::MouseFocusReason
        && watched->isWidgetType() && mode() == Mode::SelectAllFields) {
        attach(static_cast<QWidget*>(watched), false);
    }
    return QObject::eventFilter(watched, event);
}

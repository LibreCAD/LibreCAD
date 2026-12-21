/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
** Copyright (C) 2016 ravas (github.com/r-a-v-a-s)
**
** This file may be distributed and/or modified under the terms of the
** GNU General Public License version 2 as published by the Free Software 
** Foundation and appearing in the file gpl-2.0.txt included in the
** packaging of this file.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
** 
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** This copyright notice MUST APPEAR in all copies of the script!  
**
**********************************************************************/


#include "qg_commandedit.h"

#include <QApplication>
#include <QClipboard>
#include <QFile>
#include <QKeyEvent>
#include <QRegularExpression>

#include "rs_dialogfactory.h"
#include "rs_dialogfactoryinterface.h"
#include "rs_commands.h"
#include "rs_math.h"
#include "rs_settings.h"

namespace {
// Limits for command file reading
// limit for the number of lines read together
constexpr unsigned g_maxLinesToRead = 10240;
// the maximum line length allowed
constexpr unsigned g_maxLineLength = 4096;

QString expandCoordinateValue(const QString& value, const QMap<QString, QString>& variables) {
    // Keep whole values (including fractions and formatted angles) as entered.
    if (value.startsWith('\\')) {
        const auto it = variables.constFind(value.mid(1));
        if (it != variables.cend()) {
            return it.value();
        }
    }

    // Substitute once, grouping each operand so e.g. d=2+3 makes \d*4 equal 20.
    static const QRegularExpression reference(R"(\\(\w+))", QRegularExpression::UseUnicodePropertiesOption);
    auto matches = reference.globalMatch(value);
    QString result;
    qsizetype start = 0;
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto it = variables.constFind(match.captured(1));
        if (it == variables.cend()) {
            continue;
        }
        result += value.mid(start, match.capturedStart() - start);
        result += '(' + it.value() + ')';
        start = match.capturedEnd();
    }
    return result + value.mid(start);
}

int calculatorCommandLength(const QString& input, const bool acceptColon = false) {
    static constexpr const char* commandNames[] = {"cal", "calculate"};
    for (const char* commandName : commandNames) {
        const QString localized = RS_Commands::localizedCommand(commandName,
                                                                 "command to trigger cli calculator");
        for (const QString& candidate : {QString::fromLatin1(commandName), localized}) {
            if (!input.startsWith(candidate, Qt::CaseInsensitive)) {
                continue;
            }
            const int length = candidate.size();
            if (input.size() == length || input.at(length).isSpace()
                || (acceptColon && input.at(length) == QLatin1Char(':'))) {
                return length;
            }
        }
    }
    return -1;
}

// returns true, if value exists, evaluated and printed to output
bool calculatorEvaluation(const QString& input){
    int pos = input.indexOf(' ');
    if (pos == -1) {
        pos = input.indexOf(':');
    }
    if (pos == -1) {
        return false;
    }

    const QString expression = input.mid(pos);
    if (expression.isEmpty()) {
        return false;
    }
    bool okay=false;
    const double value = RS_Math::eval(expression, &okay);
    if (okay) {
        RS_DIALOGFACTORY->commandMessage(QObject::tr("Calculator: ") + expression
                                         + QString{" = %1"}.arg(value, 0, 'g', 10));
    }
    return okay;
}
}

/**
 * Default Constructor. You must call init manually if you choose
 * to use this constructor.
 */
QG_CommandEdit::QG_CommandEdit(QWidget* parent)
    : QLineEdit(parent), m_relativeRay("none") {
#ifndef DONT_FORCE_WIDGETS_CSS
    setStyleSheet("selection-color: white; selection-background-color: green;");
#endif
    setFrame(false);
    setFocusPolicy(Qt::StrongFocus);
}

/**
 * Bypass for key press events from the tab key.
 */
bool QG_CommandEdit::event(QEvent* e) {
    if (e != nullptr && e->type()==QEvent::KeyPress) {
        const QKeyEvent* k = static_cast<QKeyEvent*>(e);
        switch(k->key()) {
        case Qt::Key_Tab:
            emit tabPressed();
            return true;
            // case Qt::Key_Space:
            // if (RS_SETTINGS->readNumEntry("/Keyboard/ToggleFreeSnapOnSpace", false)) {
            //     emit spacePressed();
            // }
            // break;
        default:
            break;
        }
    }

    return QLineEdit::event(e);
}

/**
 * History (arrow key up/down) support, tab.
 */
void QG_CommandEdit::keyPressEvent(QKeyEvent* e) {
    if (e->modifiers() & Qt::ControlModifier) {
        auto value = text();

        if (value.isEmpty()) {
            value = m_relativeRay;
        }

        QString relativeCommandString;

        switch (e->key()) {
            case Qt::Key_Up:
                relativeCommandString = "0," + value;
                break;
            case Qt::Key_Down:
                relativeCommandString = "0,-" + value;
                break;
            case Qt::Key_Right:
                relativeCommandString = value + ",0";
                break;
            case Qt::Key_Left:
                relativeCommandString = "-" + value + ",0";
                break;
            default:
                QLineEdit::keyPressEvent(e);
                return;
        }

        // r_string is empty when Ctrl is pressed
        if (!relativeCommandString.isEmpty()) {
            if (value == "none") {
                emit message(QObject::tr("You must input a distance first."));
            }
            else {
                m_relativeRay = value;
                emit command("@" + relativeCommandString);
            }
        }
        return;
    }

    switch (e->key()) {
        case Qt::Key_Up:
            if (!m_historyList.isEmpty() && it > m_historyList.begin()) {
                it--;
                setText(*it);
            }
            return;

        case Qt::Key_Down:
            if (!m_historyList.isEmpty() && it < m_historyList.end()) {
                it++;
                if (it < m_historyList.end()) {
                    setText(*it);
                }
                else {
                    setText("");
                }
            }
            return;

        case Qt::Key_Enter:
        case Qt::Key_Return:
            processInput(text());
            break;
        case Qt::Key_Space:
            if (LC_GET_ONE_BOOL("Keyboard","EvaluateCommandOnSpace", false)) {
                processInput(text());
            }
            else if (!text().isEmpty()) {
                QLineEdit::keyPressEvent(e);
            }
            break;
        case Qt::Key_Escape:
            if (text().isEmpty()) {
                emit escape();
            }
            else {
                setText("");
            }
            break;

        default:
            QLineEdit::keyPressEvent(e);
            break;
    }

    if (m_keycodeMode) {
        const auto input = text();
        if (input.size() == 2) {
            emit keycode(input);
        }
    }
}

void QG_CommandEdit::evaluateExpression(QString input) {
    static QRegularExpression regex(R"~(([\d\.]+)deg|d)~");
    input.replace(regex, R"~(\1*pi/180)~");
    bool ok = true;
    const double result = RS_Math::eval(input, &ok);
    if (ok) {
        emit message(input + " = " + QString::number(result, 'g', 12));
    }
    else {
        emit message(QObject::tr("Calculator error for input: ") + input);
    }
}

void QG_CommandEdit::focusInEvent(QFocusEvent *e) {
    emit focusIn();
    QLineEdit::focusInEvent(e);
}

void QG_CommandEdit::focusOutEvent(QFocusEvent *e) {
    emit focusOut();
    QLineEdit::focusOutEvent(e);
}

void QG_CommandEdit::processInput(QString input) {
    // author: ravas

    // convert 10..0 to @10,0
    const QRegularExpression regex(R"~(@?([-\w\.\\]+)\.\.)~");
    input.replace(regex, "@\\1,");

    if (isForeignCommand(input)) {
        if (input.contains(";")) {
            foreach(auto str, input.split(";")) {
                if (str.contains("\\")) {
                    processVariable(str);
                }
                else {
                    emit command(str);
                }
            }
        }
        else {
            if (input.contains("\\")) {
                processVariable(input);
            }
            else {
                emit command(input);
            }
        }

        m_historyList.append(input);
        it = m_historyList.end();
    }
    else if (input.isEmpty()) {
        emit command("");
    }
    clear();
}

/**
 * @brief extractCliCal, filter cli calculator math expression
 * @param cmd string
 * @return empty string, if calculation is performed; the input string, otherwise
 */
QString QG_CommandEdit::filterCliCal(const QString& cmd) {
    QString str = cmd.trimmed();
    const int commandLength = calculatorCommandLength(str);
    if (commandLength < 0) {
        return cmd;
    }
    int index = commandLength;
    const bool spaceFound = index < str.size() && str.at(index).isSpace();
    str = str.mid(index);
    static QRegularExpression reSpace(R"(\S)");
    index = str.indexOf(reSpace);
    if (!(spaceFound && index >= 0)) {
        return cmd;
    }
    str = str.mid(index);
    if (!str.isEmpty()) {
        // Do calculation
        bool okay = false;
        const double result = RS_Math::eval(str, &okay);
        if (okay) {
            emit message(QString("%1 =%2").arg(str).arg(result, 12, 'g'));
            return {};
        }
    }
    return cmd;
}

bool QG_CommandEdit::isForeignCommand(QString input) {
    bool r_value = true;

    if (input == tr("clear")) {
        emit clearCommandsHistory();
        r_value = false;
    }
    else if ((input = filterCliCal(input)).isEmpty()) {  // fixme - sand - rework this!!!
        r_value = false;
    }
    else if (calculatorCommandLength(input.trimmed(), true) >= 0) {
        // Allow inline calculation. Tweak the calculator mode only if there's
        // no expression after "cal " or "cal:"
        if (!calculatorEvaluation(input)) {
            m_calculatorMode = !m_calculatorMode;
            if (m_calculatorMode) {
                emit message(QObject::tr("Calculator mode: On"));
            }
            else {
                emit message(QObject::tr("Calculator mode: Off"));
            }
        }
        r_value = false;
    }
    else if (m_calculatorMode) {
        evaluateExpression(input);
        r_value = false;
    }
    else if (input.contains("=")) {
        auto var_value = input.split("=");
        m_variables[var_value[0]] = var_value[1];
        r_value = false;
    }
    return r_value;
}

void QG_CommandEdit::processVariable(QString input) {
    const auto separator = input.contains(',') ? input.indexOf(',') : input.indexOf('<');
    if (separator >= 0) {
        const QString first = input.left(separator).trimmed();
        const QString second = input.mid(separator + 1).trimmed();
        const int prefix = (first.startsWith('@') || first.startsWith('!')) ? 1 : 0;
        emit command(first.left(prefix) + expandCoordinateValue(first.mid(prefix).trimmed(), m_variables)
                     + input.at(separator) + expandCoordinateValue(second, m_variables));
        return;
    }

    input.remove("\\");
    if (m_variables.contains(input)) {
        input = m_variables[input];
        if (input.contains(";")) {
            foreach(auto str, input.split(";")) {
                if (str.contains("\\")) {
                    processVariable(str);
                }
                else {
                    emit command(str);
                }
            }
        }
        else {
            emit command(input);
        }
    }
}

void QG_CommandEdit::readCommandFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    // keep the pos of the read part
    size_t pos = 0;
    bool ended = false;
    while (!ended) {
        if (!file.isOpen()) {
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                break;
            }
            file.skip(pos);
        }

        // read lines to buffer and close the file immediately
        QTextStream txt_stream(&file);
        QStringList lines;
        for (unsigned i = 0; i < g_maxLinesToRead; ++i) {
            if (txt_stream.atEnd()) {
                break;
            }
            lines << txt_stream.readLine(g_maxLineLength);
        }
        ended = txt_stream.atEnd();
        pos = txt_stream.pos();

        // Issue #1803: close the file to avoid blocking command loading
        file.close();

        // Process the commands while the file is closed
        for (QString line : std::as_const(lines)) {
            line.remove(" ");
            if (!line.startsWith("#")) {
                processInput(line);
            }
        }
    }
}

void QG_CommandEdit::modifiedPaste() {
    auto txt = qApp->clipboard()->text();
    txt.replace("\n", ";");
    setText(txt);
}

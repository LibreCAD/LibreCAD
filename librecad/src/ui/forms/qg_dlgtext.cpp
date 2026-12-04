/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
**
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
#include "lc_icon.h"
#include "qg_dlgtext.h"

#include <QTextCodec>
#include <QTextStream>
#include <QFileDialog>
#include "rs_system.h"
#include "rs_settings.h"
#include "rs_graphic.h"
#include "rs_math.h"

/*
 *  Constructs a QG_DlgText as a child of 'parent', with the
 *  name 'name' and widget flags set to 'f'.
 *
 *  The dialog will by default be modeless, unless you set 'modal' to
 *  true to construct a modal dialog.
 */
QG_DlgText::QG_DlgText(QWidget* parent, bool modal, Qt::WindowFlags fl)
    : QDialog(parent, fl), saveSettings(true)
{
    setModal(modal);
    setupUi(this);
    bClear->setIcon(LC_Icon::fromSvg(":/icons/new.svg"));
    bLoad->setIcon(LC_Icon::fromSvg(":/icons/open.svg"));
    bSave->setIcon(LC_Icon::fromSvg(":/icons/save.svg"));
    bCut->setIcon(LC_Icon::fromSvg(":/icons/cut.svg"));
    bCopy->setIcon(LC_Icon::fromSvg(":/icons/copy.svg"));
    bPaste->setIcon(LC_Icon::fromSvg(":/icons/paste.svg"));
    bBC->setIcon(LC_Icon::fromSvg(":/icons/text_align_bottomcenter.svg"));
    bBR->setIcon(LC_Icon::fromSvg(":/icons/text_align_bottomright.svg"));
    bMR->setIcon(LC_Icon::fromSvg(":/icons/text_align_middleright.svg"));
    bBL->setIcon(LC_Icon::fromSvg(":/icons/text_align_bottomleft.svg"));
    bML->setIcon(LC_Icon::fromSvg(":/icons/text_align_middleleft.svg"));
    bLL->setIcon(LC_Icon::fromSvg(":/icons/text_align_baselineleft.svg"));
    bTC->setIcon(LC_Icon::fromSvg(":/icons/text_align_topcenter.svg"));
    bLR->setIcon(LC_Icon::fromSvg(":/icons/text_align_baselineright.svg"));
    bLC->setIcon(LC_Icon::fromSvg(":/icons/text_align_baselinecenter.svg"));
    bTL->setIcon(LC_Icon::fromSvg(":/icons/text_align_topleft.svg"));
    bTR->setIcon(LC_Icon::fromSvg(":/icons/text_align_topright.svg"));
    bMC->setIcon(LC_Icon::fromSvg(":/icons/text_align_middlecenter.svg"));

    init();
}

/*
 *  Destroys the object and frees any allocated resources
 */
QG_DlgText::~QG_DlgText()
{
    destroy();
    // no need to delete child widgets, Qt does it all for us
}

/*
 *  Sets the strings of the subwidgets using the current
 *  language.
 */
void QG_DlgText::languageChange()
{
    retranslateUi(this);
}

void QG_DlgText::init() {
    cbFont->init();
    font=NULL;
    text = NULL;
    isNew = false;
    leOblique->setDisabled(true);
    updateUniCharComboBox(0);
    updateUniCharButton(0);

    /*
     * Ensure tabbing order of the widgets is as we would like. Using the Edit Tab
     * Order tool in Qt Designer omits the "pen" compound widget from the tabbing
     * list (as the tool is not aware that this user-written widget is a tabbable
     * thing). The .ui file can be manually edited, but then if Qt Designer is used
     * again to alter the layout, the pen widget gets dropped out of the order once
     * more. Seems that the only reliable way of ensuring the order is correct is
     * to set it programmatically.
     */
    QWidget::setTabOrder(cbLayer, wPen); // Layer -> Pen compound widget
    QWidget::setTabOrder(wPen, cbFont); // Pen compound widget -> Font widget
    QWidget::setTabOrder(cbFont, leHeight); // etc
    QWidget::setTabOrder(leHeight, leAngle);
    QWidget::setTabOrder(leAngle, leOblique);
    QWidget::setTabOrder(leOblique, leWidthRel);
    QWidget::setTabOrder(leWidthRel, bTL);
    QWidget::setTabOrder(bTL, bTC);
    QWidget::setTabOrder(bTC, bTR);
    QWidget::setTabOrder(bTR, bML);
    QWidget::setTabOrder(bML, bMC);
    QWidget::setTabOrder(bMC, bMR);
    QWidget::setTabOrder(bMR, bLL);
    QWidget::setTabOrder(bLL, bLC);
    QWidget::setTabOrder(bLC, bLR);
    QWidget::setTabOrder(bLR, bBL);
    QWidget::setTabOrder(bBL, bBC);
    QWidget::setTabOrder(bBC, bBR);
    QWidget::setTabOrder(bBR, rbFit);
    QWidget::setTabOrder(rbFit, rbAligned);
    QWidget::setTabOrder(rbAligned, rbMiddle);
    QWidget::setTabOrder(rbMiddle, cbSymbol);
    QWidget::setTabOrder(cbSymbol, cbUniPage);
    QWidget::setTabOrder(cbUniPage, cbUniChar);
    QWidget::setTabOrder(cbUniChar, bUnicode);
    QWidget::setTabOrder(bUnicode, buttonBox);
    QWidget::setTabOrder(buttonBox, bClear);
    QWidget::setTabOrder(bClear, bLoad);
    QWidget::setTabOrder(bLoad, bSave);
    QWidget::setTabOrder(bSave, bCut);
    QWidget::setTabOrder(bCut, bCopy);
    QWidget::setTabOrder(bCopy, bPaste);
    QWidget::setTabOrder(bPaste, teText); // Paste loops back to Text
    QWidget::setTabOrder(teText, cbLayer); // Text widget -> Layer widget
}


void QG_DlgText::updateUniCharComboBox(int) {
    QString t = cbUniPage->currentText();
    int i1 = t.indexOf('-');
    int i2 = t.indexOf(']');
    int min = t.mid(1, i1-1).toInt(NULL, 16);
    int max = t.mid(i1+1, i2-i1-1).toInt(NULL, 16);

    cbUniChar->clear();
    for (int c=min; c<=max; c++) {
        char buf[5];
        snprintf(buf, 5, "%04X", c);
        cbUniChar->addItem(QString("[%1] %2").arg(buf).arg(QChar(c)));
    }
}

//set saveText to false, so, settings won't be saved during destroy, feature request#3445306
void QG_DlgText::reject() {
    saveSettings=false;
    QDialog::reject();
}

void QG_DlgText::destroy() {
    if (isNew&&saveSettings) {
        RS_SETTINGS->beginGroup("/Draw");
        RS_SETTINGS->writeEntry("/TextHeight", leHeight->text());
        RS_SETTINGS->writeEntry("/TextFont", cbFont->currentText());
        RS_SETTINGS->writeEntry("/TextAlignmentT", getAlignment());
        RS_SETTINGS->writeEntry("/TextWidthRelation", leWidthRel->text());
        RS_SETTINGS->writeEntry("/TextStringT", teText->text());
        RS_SETTINGS->writeEntry("/TextAngle", leAngle->text());
        RS_SETTINGS->endGroup();
    }
}


/**
 * Sets the text entity represented by this dialog.
 */
void QG_DlgText::setText(RS_Text& t, bool isNew) {
    text = &t;
    this->isNew = isNew;

    QString fon;
    QString height;
    QString def;
    QString alignment;
    //QString letterSpacing;
    //QString wordSpacing;
    QString widthRelation;
    QString str;
    //QString shape;
    QString angle;

    if (isNew) {
        wPen->hide();
        lLayer->hide();
        cbLayer->hide();
        RS_SETTINGS->beginGroup("/Draw");
        //default font depending on locale
        //default font depending on locale (RLZ-> check this: QLocale::system().name() returns "fr_FR")
        QByteArray iso = RS_System::localeToISO(QLocale::system().name().toLocal8Bit());
        if (iso=="ISO8859-7") {
            fon = RS_SETTINGS->readEntry("/TextFont", "greekc");
        } else if (iso=="KOI8-U" || iso=="KOI8-R") {
            fon = RS_SETTINGS->readEntry("/TextFont", "cyrillic_ii");
        }
        if (fon.isEmpty()) {
            fon = RS_SETTINGS->readEntry("/TextFont", "standard");
        }
        height = RS_SETTINGS->readEntry("/TextHeight", "1.0");
        def = RS_SETTINGS->readEntry("/TextDefault", "1");
        alignment = RS_SETTINGS->readEntry("/TextAlignmentT", "7");
        widthRelation = RS_SETTINGS->readEntry("/TextWidthRelation", "1");
        str = RS_SETTINGS->readEntry("/TextStringT", "");
        angle = RS_SETTINGS->readEntry("/TextAngle", "0");
        RS_SETTINGS->endGroup();
    } else {
        fon = text->getStyle();
        setFont(fon);
        height = QString("%1").arg(text->getHeight());
        widthRelation = QString("%1").arg(text->getWidthRel());
        alignment = QString("%1").arg(text->getAlignment());
        str = text->getText();
        angle = QString("%1").arg(RS_Math::rad2deg(text->getAngle()));

        RS_Graphic* graphic = text->getGraphic();
        if (graphic) {
            cbLayer->init(*(graphic->getLayerList()), false, false);
        }
        RS_Layer* lay = text->getLayer(false);
        if (lay) {
            cbLayer->setLayer(*lay);
        }

        wPen->setPen(text, lay, "Pen");
    }

    setFont(fon);
    leHeight->setText(height);
    setAlignment(alignment.toInt());
//    setwidthRel(widthRelation.toDouble());
    leWidthRel->setText(widthRelation);
    teText->setText(str);
    leAngle->setText(angle);
    teText->setFocus();
    teText->selectAll();
}


/**
 * Updates the text entity represented by the dialog to fit the choices of the user.
 */
void QG_DlgText::updateText() {
    if (text) {
        text->setStyle(cbFont->currentText());
        text->setHeight(leHeight->text().toDouble());
        text->setWidthRel(leWidthRel->text().toDouble());

        text->setText(teText->text());
        text->setAlignment(getAlignment());
        text->setAngle(RS_Math::deg2rad(leAngle->text().toDouble()));
    }
    if (text && !isNew) {
        text->setPen(wPen->getPen());
        text->setLayer(cbLayer->currentText());
        text->update();
    }
}


/*void QG_DlgText::setwidthRel(double rel) {
    lWidthRel->setText(rel);
}*/

void QG_DlgText::setAlignmentTL() {
    setAlignment(1);
}

void QG_DlgText::setAlignmentTC() {
    setAlignment(2);
}

void QG_DlgText::setAlignmentTR() {
    setAlignment(3);
}

void QG_DlgText::setAlignmentML() {
    setAlignment(4);
}

void QG_DlgText::setAlignmentMC() {
    setAlignment(5);
}

void QG_DlgText::setAlignmentMR() {
    setAlignment(6);
}

void QG_DlgText::setAlignmentLL() {
    setAlignment(7);
}

void QG_DlgText::setAlignmentLC() {
    setAlignment(8);
}

void QG_DlgText::setAlignmentLR() {
    setAlignment(9);
}

void QG_DlgText::setAlignmentBL() {
    setAlignment(10);
}

void QG_DlgText::setAlignmentBC() {
    setAlignment(11);
}

void QG_DlgText::setAlignmentBR() {
    setAlignment(12);
}

void QG_DlgText::setAlignmentFit() {
    setAlignment(13);
}

void QG_DlgText::setAlignmentAlign() {
    setAlignment(14);
}

void QG_DlgText::setAlignmentMiddle() {
    setAlignment(15);
}

void QG_DlgText::setAlignment(int a) {
    bTL->setChecked(false);
    bTC->setChecked(false);
    bTR->setChecked(false);
    bML->setChecked(false);
    bMC->setChecked(false);
    bMR->setChecked(false);
    bLL->setChecked(false);
    bLC->setChecked(false);
    bLR->setChecked(false);
    bBL->setChecked(false);
    bBC->setChecked(false);
    bBR->setChecked(false);
    rbFit->setChecked(false);
    rbAligned->setChecked(false);
    rbMiddle->setChecked(false);

    switch (a) {
    case 1:
        bTL->setChecked(true);
        break;
    case 2:
        bTC->setChecked(true);
        break;
    case 3:
        bTR->setChecked(true);
        break;
    case 4:
        bML->setChecked(true);
        break;
    case 5:
        bMC->setChecked(true);
        break;
    case 6:
        bMR->setChecked(true);
        break;
    case 7:
        bLL->setChecked(true);
        break;
    case 8:
        bLC->setChecked(true);
        break;
    case 9:
        bLR->setChecked(true);
        break;
    case 10:
        bBL->setChecked(true);
        break;
    case 11:
        bBC->setChecked(true);
        break;
    case 12:
        bBR->setChecked(true);
        break;
    case 13:
        rbFit->setChecked(true);
        break;
    case 14:
        rbAligned->setChecked(true);
        break;
    case 15:
        rbMiddle->setChecked(true);
        break;
    default:
        break;
    }
}

int QG_DlgText::getAlignment() {
    if (bTL->isChecked()) {
        return 1;
    } else if (bTC->isChecked()) {
        return 2;
    } else if (bTR->isChecked()) {
        return 3;
    } else if (bML->isChecked()) {
        return 4;
    } else if (bMC->isChecked()) {
        return 5;
    } else if (bMR->isChecked()) {
        return 6;
    } else if (bLL->isChecked()) {
        return 7;
    } else if (bLC->isChecked()) {
        return 8;
    } else if (bLR->isChecked()) {
        return 9;
    } else if (bBL->isChecked()) {
        return 10;
    } else if (bBC->isChecked()) {
        return 11;
    } else if (bBR->isChecked()) {
        return 12;
    } else if (rbFit->isChecked()) {
        return 13;
    } else if (rbAligned->isChecked()) {
        return 14;
    } else if (rbMiddle->isChecked()) {
        return 15;
    }

    return 7;
}

void QG_DlgText::setFont(const QString& f) {
   int index = cbFont->findText(f);
    // Issue #2069: default to the last font, likely unicode.lff
    if (index < 0)
       index = cbFont->count() - 1;
    if (index >= 0)
        cbFont->setCurrentIndex(index);
    font = cbFont->getFont();
//    defaultChanged(false);
}

/*void QG_DlgText::defaultChanged(bool) {
    if (cbDefault->isChecked() && font) {
        leLineSpacingFactor->setText(
                        QString("%1").arg(font->getLineSpacingFactor()));
    }
}*/

void QG_DlgText::loadText() {
    QString fn = QFileDialog::getOpenFileName( this, QString(), QString());
    if (!fn.isEmpty()) {
        load(fn);
    }
}

void QG_DlgText::load(const QString& fn) {
    QFile f(fn);
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }

    QTextStream ts(&f);
    teText->setText(ts.readAll());
}

void QG_DlgText::saveText() {
    QString fn = QFileDialog::getSaveFileName(this, QString(), QString());
    if (!fn.isEmpty()) {
        save(fn);
    }
}

void QG_DlgText::save(const QString& fn) {
    QString text = teText->text();
    QFile f(fn);
    if (f.open(QIODevice::WriteOnly)) {
        QTextStream t(&f);
        t << text;
        f.close();
    }
}

void QG_DlgText::insertSymbol(int) {
    QString str = cbSymbol->currentText();
    int i=str.indexOf('(');
    if (i!=-1) {
//        teText->textCursor().insertText(QString("%1").arg(str.at(i+1)));
        teText->insert(QString("%1").arg(str.at(i+1)));
    }
}

void QG_DlgText::updateUniCharButton(int) {
    QString t = cbUniChar->currentText();
    int i1 = t.indexOf(']');
    int c = t.mid(1, i1-1).toInt(NULL, 16);
    bUnicode->setText(QString("%1").arg(QChar(c)));
}

void QG_DlgText::insertChar() {
    QString t = cbUniChar->currentText();
    int i1 = t.indexOf(']');
    int c = t.mid(1, i1-1).toInt(NULL, 16);
//    teText->textCursor().insertText( QString("%1").arg(QChar(c)) );
    teText->insert( QString("%1").arg(QChar(c)) );
}

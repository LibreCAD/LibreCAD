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
#include "qg_dlginitial.h"

#include <QLayout>
#include <QLocale>
#include <QSettings>

#include "lc_releasechecker.h"
#include "rs_settings.h"
#include "rs_system.h"
#include "rs_units.h"

/*
 *  Constructs a QG_DlgInitial as a child of 'parent', with the
 *  name 'name' and widget flags set to 'f'.
 *
 *  The dialog will by default be modeless, unless you set 'modal' to
 *  true to construct a modal dialog.
 */
QG_DlgInitial::QG_DlgInitial(QWidget* parent, const bool modal, const Qt::WindowFlags fl)
    : QDialog(parent, fl) {
    setModal(modal);
    setupUi(this);

    init();
}

QG_DlgInitial::~QG_DlgInitial() {
}

void QG_DlgInitial::showEvent(QShowEvent* event) {
    // Measure the wrapped instructions after the font, logo and visible rows are set.
    setMinimumHeight(qMax(minimumHeight(), layout()->totalHeightForWidth(width())));
    QDialog::showEvent(event);
}

/*
 *  Sets the strings of the subwidgets using the current
 *  language.
 */
void QG_DlgInitial::languageChange(){
    retranslateUi(this);
}

void QG_DlgInitial::init() const {
    const bool fromStore = LC_ReleaseChecker::runsFromStorePackage();
    cbCheckNewVersion->setVisible(!fromStore);
    if (!fromStore) {
        // FirstLoad is cleared even if Welcome is dismissed. Persist the opt-out
        // before reading the setting, since RS_Settings also caches read defaults.
        if (!RS_SETTINGS->getSettings()->contains("Startup/CheckForNewVersions")) {
            LC_SET_ONE("Startup", "CheckForNewVersions", false);
        }
        cbCheckNewVersion->setChecked(LC_GET_ONE_BOOL("Startup", "CheckForNewVersions", false));
    }

    // Fill combobox with languages:
    QStringList languageList = RS_SYSTEM->getLanguageList();
    QStringList listed;
    for (const QString &language: std::as_const(languageList)) {
        QString l = RS_SYSTEM->symbolToLanguage(language);
        if (!l.isEmpty() && cbLanguage->findData(language) == -1) {
            cbLanguage->addItem(l, language);
            cbLanguageCmd->addItem(l, language);
            listed << language;
        }
    }


    // units:
    for (int i=RS2::None; i<RS2::LastUnit; i++) {
        cbUnit->addItem(RS_Units::unitToString(static_cast<RS2::Unit>(i)));
    }

    cbUnit->setCurrentIndex( cbUnit->findText("Millimeter") );

    // The list holds canonical codes ("en_US" for librecad_en.qm), so select by
    // code: the GUI follows the user's preferred languages, commands stay English.
    const QString english = RS_System::matchLanguage(listed, "en");
    QString guiLanguage;
    for (const QString& uiLanguage : QLocale().uiLanguages()) {
        guiLanguage = RS_System::matchLanguage(listed, uiLanguage);
        if (!guiLanguage.isEmpty()) {
            break;
        }
    }
    if (guiLanguage.isEmpty()) {
        guiLanguage = english;
    }
    cbLanguage->setCurrentIndex( cbLanguage->findData(guiLanguage) );
    cbLanguageCmd->setCurrentIndex( cbLanguageCmd->findData(english) );
}

void QG_DlgInitial::setText(const QString& t) const {
    lWelcome->setText(t);
}

void QG_DlgInitial::setPixmap(const QPixmap& p) const {
    lImage->setPixmap(p);
}

void QG_DlgInitial::ok() {
    LC_GROUP_GUARD("Appearance"); {
        LC_SET("Language",cbLanguage->itemData(cbLanguage->currentIndex()).toString());
        LC_SET("LanguageCmd",cbLanguageCmd->itemData(cbLanguageCmd->currentIndex()).toString());
    }

    LC_SET_ONE("Defaults", "Unit", cbUnit->currentText());

    if (!cbCheckNewVersion->isHidden()) {
        LC_SET_ONE("Startup", "CheckForNewVersions", cbCheckNewVersion->isChecked());
    }
    accept();
}

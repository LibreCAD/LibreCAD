/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
** Copyright (C) 2026 LibreCAD (librecad.org)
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

#include <QMessageBox>
#include <QSettings>
#ifdef Q_OS_LINUX
#include <QDialogButtonBox>
#include <QStyle>
#endif

#include "qg_filedialog.h"

#include "rs_debug.h"
#include "rs_settings.h"
#include "rs_system.h"

namespace {
    QString getExtension(const RS2::FormatType type) {
        switch (type) {
            case RS2::FormatLFF:
                return QString(".lff");
            case RS2::FormatJWW:
                return QString(".jww");
            case RS2::FormatCXF:
                return QString(".cxf");
            case RS2::FormatSHP:
                return QString(".shp");
#ifdef DWGSUPPORT
            case RS2::FormatDWG:
            case RS2::FormatDWG2004:
            case RS2::FormatDWG2007:
            case RS2::FormatDWG2010:
            case RS2::FormatDWG2013:
            case RS2::FormatDWG2018:
                return QString(".dwg");
#endif
            default:
                return QString(".dxf");
        }
    }
} // namespace

RS2::FormatType QG_FileDialog::getType(const QString& filter) const {
    if (filter == fLff) {
        return RS2::FormatLFF;
    }
    if (filter == fCxf) {
        return RS2::FormatCXF;
    }
    if (filter == fDxfrw2018) {
        return RS2::FormatDXFRW2018;
    }
    if (filter == fDxfrw2013) {
        return RS2::FormatDXFRW2013;
    }
    if (filter == fDxfrw2010) {
        return RS2::FormatDXFRW2010;
    }
    if (filter == fDxfrw2007 || filter == fDxfrw) {
        return RS2::FormatDXFRW;
    }
    if (filter == fDxfrw2004) {
        return RS2::FormatDXFRW2004;
    }
    if (filter == fDxfrw2000) {
        return RS2::FormatDXFRW2000;
    }
    if (filter == fDxfrw14) {
        return RS2::FormatDXFRW14;
    }
    if (filter == fDxfrw12) {
        return RS2::FormatDXFRW12;
#ifdef DWGSUPPORT
    }
    if (filter == fDwg) {
        return RS2::FormatDWG;
#endif
    }
    if (filter == fJww) {
        return RS2::FormatJWW;
    }
    if (filter == fShp) {
        return RS2::FormatSHP;
    }
    if (filter == fDxf1) {
        return RS2::FormatDXF1;
    }
    return RS2::FormatDXFRW;
}

QG_FileDialog::QG_FileDialog(QWidget* parent, Qt::WindowFlags f, FileType type)
    : QFileDialog(parent, f), m_fileType(type) {
    // obsolete:
    //    check if system are linux+KDE to use QFileDialog instead "native" FileDialog
    //    KDE returns the first filter that match the pattern "*.dxf" instead the selected
    // new:
    //    on startup, when UseQtFileOpenDialog is not set, it is set to 1 for all Linux
    //    and 0 for other OS
    //    this is because QFileDialog is case insensitive for filters and the native not

    setOption(QFileDialog::DontUseNativeDialog,LC_GET_ONE_BOOL("Defaults", "UseQtFileOpenDialog", false));
    setOption(QFileDialog::HideNameFilterDetails, false);
    m_type = RS2::FormatDXFRW;

    fDxfrw2018 = tr("Drawing Exchange DXF 2018 %1").arg("(*.dxf)");
    fDxfrw2013 = tr("Drawing Exchange DXF 2013 %1").arg("(*.dxf)");
    fDxfrw2010 = tr("Drawing Exchange DXF 2010 %1").arg("(*.dxf)");
    fDxfrw2007 = tr("Drawing Exchange DXF 2007 %1").arg("(*.dxf)");
    fDxfrw2004 = tr("Drawing Exchange DXF 2004 %1").arg("(*.dxf)");
    fDxfrw2000 = tr("Drawing Exchange DXF 2000 %1").arg("(*.dxf)");
    fDxfrw14 = tr("Drawing Exchange DXF R14 %1").arg("(*.dxf)");
    fDxfrw12 = tr("Drawing Exchange DXF R12 %1").arg("(*.dxf)");
    fDxfrw = tr("Drawing Exchange %1").arg("(*.dxf)");

    fLff = tr("LFF Font %1").arg("(*.lff)");
#ifdef DWGSUPPORT
    fDwg = tr("dwg Drawing %1").arg("(*.dwg)");
#endif
    fCxf = tr("QCad Font %1").arg("(*.cxf)");
    fJww = tr("Jww Drawing %1").arg("(*.jww)");
    fShp = tr("ESRI Shapefile %1").arg("(*.shp)");
    fDxf1 = tr("QCad 1.x file %1").arg("(*.dxf)");
    switch (type) {
        case TemplateFile:
            m_name = tr("Template", "drawing template");
            break;
        case BlockFile:
            m_name = tr("Block", "block file");
            break;
        default:
            m_name = tr("Drawing", "drawing file");
    }
}

QString QG_FileDialog::getOpenFile(RS2::FormatType* type) {
    setAcceptMode(QFileDialog::AcceptOpen);
    const bool isTemplate = m_fileType == TemplateFile;
    const QString directoryKey = isTemplate ? "OpenTemplate" : "Open";
    const QString filterKey = isTemplate ? "OpenTemplateFilter" : "OpenFilter";

    // RS_Settings caches defaults and skips writes equal to them. Apply the
    // drawing folder fallback only after reading the saved template folder.
    QString defDir = LC_GET_ONE_STR("Paths", "Open", RS_SYSTEM->getHomeDir());
    if (isTemplate) {
        const QString folder = LC_GET_ONE_STR("Paths", directoryKey, {});
        if (!folder.isEmpty() && QDir(folder).exists()) {
            defDir = folder;
        }
    }
    const QString openFilter = LC_GET_ONE_STR("Paths", filterKey, {});

    RS_DEBUG->print("defDir: %s", defDir.toLatin1().data());
    QString fn = "";
    QStringList filters;
#ifdef DWGSUPPORT
    filters << fDxfrw << fDxf1 << fDwg << fLff << fCxf << fJww << fShp;
#else
    filters << fDxfrw << fDxf1 << fLff << fCxf << fJww << fShp;
#endif

    setWindowTitle(tr("Open %1").arg(m_name));
    setNameFilters(filters);
    setDirectory(defDir);
    setFileMode(QFileDialog::ExistingFile);
    selectNameFilter(filters.contains(openFilter) ? openFilter : fDxfrw);
    m_type = RS2::FormatDXFRW;
    RS_DEBUG->print("defFilter: %s", fDxfrw.toLatin1().data());

    /* preview RVT PORT preview is currently not supported by QT4
    RS_Graphic* gr = new RS_Graphic;
    QG_GraphicView* prev = new QG_GraphicView(parent);
    prev->setContainer(gr);
    prev->setBorders(1, 1, 1, 1);
    fileDlg->setContentsPreviewEnabled(true);
    fileDlg->setContentsPreview(prev, prev); */

    if (exec() == QDialog::Accepted) {
        QStringList fl = selectedFiles();
        if (!fl.isEmpty()) {
            fn = fl[0];
        }
        fn = QDir::toNativeSeparators(QFileInfo(fn).absoluteFilePath());

        m_type = getType(selectedNameFilter());
        if (type != nullptr) {
            *type = m_type;
        }

        // store new default settings:
        LC_SET_ONE("Paths", directoryKey, QFileInfo(fn).absolutePath());
        LC_SET_ONE("Paths", filterKey, selectedNameFilter());
    }

    RS_DEBUG->print("QG_FileDialog::getOpenFileName: fileName: %s", fn.toLatin1().data());
    RS_DEBUG->print("QG_FileDialog::getOpenFileName: OK");

    // RVT PORT delete prev;
    // RVT PORT delete gr;
    return fn;
}

QString QG_FileDialog::getSaveFile(RS2::FormatType* type, const QString& currentName) {
    setAcceptMode(QFileDialog::AcceptSave);
    // read default settings:

    QString defDir = LC_GET_ONE_STR("Paths", "Save",RS_SYSTEM->getHomeDir());

    if (!defDir.endsWith("/") && !defDir.endsWith("\\")) {
        defDir += QDir::separator();
    }

    RS_DEBUG->print("defDir: %s", defDir.toLatin1().data());

    // setup filters
    QStringList filters;

#ifdef JWW_WRITE_SUPPORT
    filters << fDxfrw2018 << fDxfrw2013 << fDxfrw2010 << fDxfrw2007 << fDxfrw2004 << fDxfrw2000 << fDxfrw14 << fDxfrw12 << fJww << fLff << fCxf;
#else
    filters << fDxfrw2018 << fDxfrw2013 << fDxfrw2010 << fDxfrw2007 << fDxfrw2004 << fDxfrw2000 << fDxfrw14 << fDxfrw12 << fLff << fCxf;
#endif
#ifdef DWGSUPPORT
    filters << fDwg;
#endif

    m_type = RS2::FormatDXFRW;
    RS_DEBUG->print("defFilter: %s", fDxfrw2007.toLatin1().data());

    // when defFilter is added the below should use the default extension.
    // generate an untitled name

    QString defaultFileName = tr("Untitled");
    if (!currentName.isEmpty()) {
        const QFileInfo currentFileInfo(currentName);
        const QString currentNameWithoutExtension = currentFileInfo.baseName();
        defaultFileName = currentNameWithoutExtension;
    }
    const auto extension = getExtension(m_type);
    const QString fileNameBase = defDir + defaultFileName;
    const QString fileNameGuess = fileNameBase + extension;
    if (QFile::exists(fileNameGuess)) {
        int fileCount = 1;
        while (QFile::exists(fileNameBase + QString("%1").arg(fileCount) + extension)) {
            ++fileCount;
        }
        defaultFileName += QString("%1").arg(fileCount);
    }

    // initialize dialog properties
    setWindowTitle(tr("Save %1 As").arg(m_name));
    setFileMode(QFileDialog::AnyFile);
    setDirectory(defDir);
    setNameFilters(filters);
    selectNameFilter(fDxfrw2007);
    selectFile(defaultFileName);
    setDefaultSuffix(extension.mid(1));
    // Keep the filename offered for overwrite confirmation in sync with the
    // format the block exporter will actually write.
    const auto suffixConnection = connect(this, &QFileDialog::filterSelected, this,
        [this](const QString& filter) { setDefaultSuffix(getExtension(getType(filter)).mid(1)); });

    // only return non empty string when we have a complete, user approved, file name.
    const auto result = exec();
    disconnect(suffixConnection);
    if (result != Accepted) {
        return QString();
    }

    QStringList filesList = selectedFiles();
    if (filesList.isEmpty()) {
        return QString();
    }

    const auto firstSelectedFile = QFileInfo(filesList[0]);
    defaultFileName = QDir::toNativeSeparators(firstSelectedFile.absoluteFilePath());
    m_type = getType(selectedNameFilter());
    if (type != nullptr) {
        *type = m_type;
    }

    // A native panel may leave the suffix off. If we have to change the
    // path, the panel did not confirm replacement of that final file.
    const auto selectedExtension = getExtension(m_type);
    if (!defaultFileName.endsWith(selectedExtension, Qt::CaseInsensitive)) {
        defaultFileName += selectedExtension;
        if (QFileInfo::exists(defaultFileName) &&
            QMessageBox::question(parentWidget(), windowTitle(),
                                  tr("Replace the existing file “%1”?").arg(defaultFileName),
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
            return {};
        }
    }
    // store new default settings:
    LC_SET_ONE("Paths", "Save", firstSelectedFile.absolutePath());

    return defaultFileName;
}

/**
 * Shows a dialog for choosing a file name. Saving the file is up to
 * the caller.
 *
 * @param parent
 * @param type Will contain the file type that was chosen by the user.
 *             Can be NULL to be ignored.
 *
 * @return File name with path and extension to determine the file type
 *         or an empty string if the dialog was cancelled.
 */
QString QG_FileDialog::getSaveFileName(QWidget* parent, RS2::FormatType* type) {
    // read default settings:
    QString defDir, defFilter;
    LC_GROUP("Paths");
    {
        defDir = LC_GET_STR("Save",RS_SYSTEM->getHomeDir());
        defFilter = LC_GET_STR("SaveFilter", "Drawing Exchange DXF 2007 (*.dxf)");
        //QString defFilter = "Drawing Exchange (*.dxf)";
    }
    LC_GROUP_END();

    // prepare file save as dialog:
    auto fileDlg = QFileDialog(parent, "Save as");
    QStringList filters;
    bool done = false;
    bool cancel = false;
    QString fn = "";

    filters.append("Drawing Exchange DXF 2007 (*.dxf)");
    filters.append("Drawing Exchange DXF 2004 (*.dxf)");
    filters.append("Drawing Exchange DXF 2000 (*.dxf)");
    filters.append("Drawing Exchange DXF R14 (*.dxf)");
    filters.append("Drawing Exchange DXF R12 (*.dxf)");
    filters.append("LFF Font (*.lff)");
    filters.append("Font (*.cxf)");
    filters.append("JWW (*.jww)");

    fileDlg.setNameFilters(filters);
    fileDlg.setFileMode(QFileDialog::AnyFile);
    fileDlg.setWindowTitle(QObject::tr("Save Drawing As"));
    fileDlg.setDirectory(defDir);
    fileDlg.setAcceptMode(QFileDialog::AcceptSave);
    fileDlg.selectNameFilter(defFilter);

    // run dialog:
    do {
        // accepted:
        if (fileDlg.exec() == QDialog::Accepted) {
            QStringList fl = fileDlg.selectedFiles();
            if (!fl.isEmpty()) {
                fn = fl[0];
            }
            fn = QDir::toNativeSeparators(QFileInfo(fn).absoluteFilePath());
            cancel = false;

            // append default extension:
            // TODO, since we are starting to support more extensions, we need to find a better way to add the default
            if (QFileInfo(fn).fileName().indexOf('.') == -1) {
                if (fileDlg.selectedNameFilter() == "LFF Font (*.lff)") {
                    fn += ".lff";
                }
                else if (fileDlg.selectedNameFilter() == "Font (*.cxf)") {
                    fn += ".cxf";
                }
                else {
                    fn += ".dxf";
                }
            }

            // set format:
            if (type != nullptr) {
                if (fileDlg.selectedNameFilter() == "LFF Font (*.lff)") {
                    *type = RS2::FormatLFF;
                }
                else if (fileDlg.selectedNameFilter() == "Font (*.cxf)") {
                    *type = RS2::FormatCXF;
                }
                else if (fileDlg.selectedNameFilter() == "Drawing Exchange DXF 2004 (*.dxf)") {
                    *type = RS2::FormatDXFRW2004;
                }
                else if (fileDlg.selectedNameFilter() == "Drawing Exchange DXF 2000 (*.dxf)") {
                    *type = RS2::FormatDXFRW2000;
                }
                else if (fileDlg.selectedNameFilter() == "Drawing Exchange DXF R14 (*.dxf)") {
                    *type = RS2::FormatDXFRW14;
                }
                else if (fileDlg.selectedNameFilter() == "Drawing Exchange DXF R12 (*.dxf)") {
                    *type = RS2::FormatDXFRW12;
                }
                else if (fileDlg.selectedNameFilter() == "JWW (*.jww)") {
                    *type = RS2::FormatJWW;
                }
                else {
                    *type = RS2::FormatDXFRW;
                }
            }

#if !defined (_WIN32) && !defined (__APPLE__)
            // overwrite warning:
            if (QFileInfo(fn).exists()) {
                int choice = QMessageBox::warning(parent, QObject::tr("Save Drawing As"),
                                                  QObject::tr("%1 already exists.\n" "Do you want to replace it?").arg(fn),
                                                  QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Cancel);

                switch (choice) {
                    case QMessageBox::Yes:
                        done = true;
                        break;
                    default:
                        done = false;
                        break;
                }
            }
            else {
                done = true;
            }
#else
            done = true;
#endif
        }
        else {
            done = true;
            cancel = true;
            fn.clear();
        }
    }
    while (!done);

    // store new default settings:
    if (!cancel) {
        LC_SET_ONE("Paths", "Save", QFileInfo(fn).absolutePath());
        //RS_SETTINGS->writeEntry("/SaveFilter", fileDlg->selectedFilter());
    }
    return fn;
}

/**
 * Shows a dialog for choosing a file name. Opening the file is up to
 * the caller.
 *
 * @return File name with path and extension to determine the file type
 *         or an empty string if the dialog was cancelled.
 */
QString QG_FileDialog::getOpenFileName(QWidget* parent, RS2::FormatType* type) {
    RS_DEBUG->print("QG_FileDialog::getOpenFileName");

    // read default settings:
    LC_GROUP("Paths");
    const QString defDir = LC_GET_STR("Open", RS_SYSTEM->getHomeDir());
    //QString defFilter = RS_SETTINGS->readEntry("/OpenFilter",
    //                      "Drawing Exchange (*.dxf *.DXF)");
    const QString defFilter = "Drawing Exchange (*.dxf)";
    LC_GROUP_END();

    RS_DEBUG->print("defDir: %s", defDir.toLatin1().data());
    RS_DEBUG->print("defFilter: %s", defFilter.toLatin1().data());

    // QString fDxfOld(QObject::tr("Old Drawing Exchange %1").arg("(*.dxf *.DXF)"));
    const QString fDxfrw(QObject::tr("Drawing Exchange %1").arg("(*.dxf)"));

#ifdef DWGSUPPORT
    const QString fDwg(QObject::tr("dwg Drawing %1").arg("(*.dwg)"));
#endif
    const QString fDxf1(QObject::tr("QCad 1.x file %1").arg("(*.dxf *.DXF)"));
    const QString fLff(QObject::tr("LFF Font %1").arg("(*.lff)"));
    const QString fCxf(QObject::tr("Font %1").arg("(*.cxf)"));
    const QString fJww(QObject::tr("Jww %1").arg("(*.jww)"));
    const QString fShp(QObject::tr("ESRI Shapefile %1").arg("(*.shp)"));

    RS_DEBUG->print("fDxfrw: %s", fDxfrw.toLatin1().data());
    RS_DEBUG->print("fDxf1: %s", fDxf1.toLatin1().data());
    RS_DEBUG->print("fCxf: %s", fCxf.toLatin1().data());
    RS_DEBUG->print("fJww: %s", fJww.toLatin1().data());

    QString fn = "";
    bool cancel = false;

    auto fileDlg = QFileDialog(parent, "File Dialog");

    QStringList filters;
    filters.append(fDxfrw);
#ifdef DWGSUPPORT
    filters.append(fDwg);
#endif
    filters.append(fDxf1);
    filters.append(fLff);
    filters.append(fCxf);
    filters.append(fJww);
    filters.append(fShp);

    fileDlg.setNameFilters(filters);
    fileDlg.setFileMode(QFileDialog::ExistingFile);
    fileDlg.setWindowTitle(QObject::tr("Open Drawing"));
    fileDlg.setDirectory(defDir);
    fileDlg.selectNameFilter(defFilter);

    /** preview RVT PORT preview is currently not supported by QT4
    RS_Graphic* gr = new RS_Graphic;
    QG_GraphicView* prev = new QG_GraphicView(parent);
    prev->setContainer(gr);
    prev->setBorders(1, 1, 1, 1);
    fileDlg->setContentsPreviewEnabled(true);
    fileDlg->setContentsPreview(prev, prev);
    */

    if (fileDlg.exec() == QDialog::Accepted) {
        QStringList fl = fileDlg.selectedFiles();
        if (!fl.isEmpty()) {
            fn = fl[0];
        }
        fn = QDir::toNativeSeparators(QFileInfo(fn).absoluteFilePath());
        if (type != nullptr) {
            if (fileDlg.selectedNameFilter() == fDxf1) {
                *type = RS2::FormatDXF1;
            }
            else if (fileDlg.selectedNameFilter() == fDxfrw) {
                *type = RS2::FormatDXFRW;
#ifdef DWGSUPPORT
            }
            else if (fileDlg.selectedNameFilter() == fDwg) {
                *type = RS2::FormatDWG;
#endif
            }
            else if (fileDlg.selectedNameFilter() == fCxf) {
                *type = RS2::FormatCXF;
            }
            else if (fileDlg.selectedNameFilter() == fJww) {
                *type = RS2::FormatJWW;
            }
            else if (fileDlg.selectedNameFilter() == fShp) {
                *type = RS2::FormatSHP;
            }
        }
        cancel = false;
    }
    else {
        cancel = true;
    }

    // store new default settings:
    if (!cancel) {
        LC_GROUP("Paths");
        LC_SET("Open", QFileInfo(fn).absolutePath());
        LC_SET("OpenFilter", fileDlg.selectedNameFilter());
        LC_GROUP_END();
    }

    RS_DEBUG->print("QG_FileDialog::getOpenFileName: fileName: %s", fn.toLatin1().data());
    RS_DEBUG->print("QG_FileDialog::getOpenFileName: OK");
    return fn;
}

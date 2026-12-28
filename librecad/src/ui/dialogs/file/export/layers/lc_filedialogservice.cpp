/*
 * **************************************************************************
 * This file is part of the LibreCAD project, a 2D CAD program
 *
 * Copyright (C) 2025 LibreCAD.org
 * Copyright (C) 2025 sand1024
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
 * *********************************************************************
 *
 */

#include "lc_filedialogservice.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QMessageBox>

#include "lc_layerexportoptions.h"
#include "rs_debug.h"
#include "rs_settings.h"

class QCheckBox;

namespace {

/* Constant variables initialization - START */
    const QStringList FILTERS_STRING_LIST = {
        /* Drawing filters */
        "Drawing Exchange DXF 2018 (*.dxf)",
        "Drawing Exchange DXF 2013 (*.dxf)",
        "Drawing Exchange DXF 2010 (*.dxf)",
        "Drawing Exchange DXF 2007 (*.dxf)",
        "Drawing Exchange DXF 2004 (*.dxf)",
        "Drawing Exchange DXF 2000 (*.dxf)",
        "Drawing Exchange DXF R14 (*.dxf)",
        "Drawing Exchange DXF R12 (*.dxf)",

#ifdef DWGSUPPORT
        "DWG Drawing 2018 (*.dwg)",
        "DWG Drawing 2013 (*.dwg)",
        "DWG Drawing 2010 (*.dwg)",
        "DWG Drawing 2007 (*.dwg)",
        "DWG Drawing 2004 (*.dwg)",
        "DWG Drawing (*.dwg)",
#endif

        "LFF Font (*.lff)",
        "QCAD Font (*.cxf)"

#ifdef JWW_WRITE_SUPPORT
        , "JWW Drawing (*.jww)"
#endif
    };

    const QList<RS2::FormatType> FILTERS_TYPE_LIST =
    {
        /* Drawing filters */
        RS2::FormatDXFRW2018,
        RS2::FormatDXFRW2013,
        RS2::FormatDXFRW2010,
        RS2::FormatDXFRW,
        RS2::FormatDXFRW2004,
        RS2::FormatDXFRW2000,
        RS2::FormatDXFRW14,
        RS2::FormatDXFRW12,

#ifdef DWGSUPPORT
        RS2::FormatDWG2018,
        RS2::FormatDWG2013,
        RS2::FormatDWG2010,
        RS2::FormatDWG2007,
        RS2::FormatDWG2004,
        RS2::FormatDWG,
#endif

        RS2::FormatLFF,
        RS2::FormatCXF

#ifdef JWW_WRITE_SUPPORT
            , RS2::FormatJWW
#endif
    };

    /*
            Number of values pertaining to the open file dialog mode,
            as defined in one of the relevant lists below.
        */
    [[maybe_unused]] constexpr int NUMBER_OF_OPEN_FILE_MODES = 0;

    const QStringList FILTER_SETTINGS_PATHS =
    {
        "SaveDrawingFilter", /* SaveDrawing mode           */
        "SaveDrawingFilter", /* ExportLayersSelected mode  */
        "SaveDrawingFilter" /* ExportLayersVisible mode   */
    };

    const QStringList FILE_IO_SETTINGS_PATHS =
    {
        "Save", /* SaveDrawing mode           */
        "Save", /* ExportLayersSelected mode  */
        "Save" /* ExportLayersVisible mode   */
    };

    const QStringList FILE_DIALOG_TITLES =
    {
        /* List of save modes. */
        "Save Drawing as", /* SaveDrawing mode           */
        "Export selected layer(s)", /* ExportLayersSelected mode  */
        "Export visible layer(s)" /* ExportLayersVisible mode   */
    };

    void updateFileExtension(LC_FileDialogService::FileDialogResult& result, const QString& selectedFilter) {
        QString saveFileExtension = selectedFilter.mid (selectedFilter.lastIndexOf ('.'));
        saveFileExtension.chop(1);
        result.fileExtension = saveFileExtension;
        if (!result.fileName.endsWith(result.fileExtension, Qt::CaseInsensitive)) {
            result.filePath += result.fileExtension;
        }
        if (result.fileName.endsWith(saveFileExtension)) {
            result.fileName.resize(result.fileName.size() - result.fileExtension.size());
        }
    }

    RS2::FormatType getFormatType(const QString& formatString){
        const int index = FILTERS_STRING_LIST.indexOf(formatString);
        return (index >= 0 && index < FILTERS_TYPE_LIST.count()) ? FILTERS_TYPE_LIST.at(index) : RS2::FormatDXFRW;
    }

    std::pair<QString, QString> readDefaultDirFilter() {
        LC_GROUP_GUARD("Paths");
        {
            QString defaultDir = LC_GET_STR("Save", QDir::toNativeSeparators(QDir::homePath()));
            // DXF 2007 stays the default, as before the newer versions were listed.
            QString defaultFilter = LC_GET_STR("SaveDrawingFilter", FILTERS_STRING_LIST.at(FILTERS_TYPE_LIST.indexOf(RS2::FormatDXFRW)));
            return {defaultDir, defaultFilter};
        }
    }
}

/*
    This service class centralizes the file I/O user interface.
*/
// fixme - sand - decide what to do with this method, whether it's possible to have truly reusable generic file dialogs service?
LC_FileDialogService::FileDialogResult LC_FileDialogService::getFileDetails (const FileDialogMode fileDialogMode,
                                                                             const QString &currentFileName,
                                                                             const RS2::FormatType preferredType){
    RS_DEBUG->print("LC_FileDialogService::getFileName");

    auto [initialDir, nameFilter] = readDefaultDirFilter();
    const int preferredFilter = FILTERS_TYPE_LIST.indexOf(preferredType);
    if (preferredFilter >= 0) {
        nameFilter = FILTERS_STRING_LIST.at(preferredFilter);
    }

    // If the caller passes the current file path, use its directory as the
    // starting location and pre-select its base name (without extension).
    QString preselectName;
    if (!currentFileName.isEmpty()) {
        QFileInfo fi(currentFileName);
        if (fi.dir().exists()) {
            initialDir = fi.absolutePath();
        }
        preselectName = fi.completeBaseName();
    } else if (fileDialogMode == SaveDrawing) {
        preselectName = QCoreApplication::translate("QG_FileDialog", "Untitled");
    }

    auto saveFileDialog = std::make_unique<QFileDialog>( nullptr,
                                                         FILE_DIALOG_TITLES.at (fileDialogMode),
                                                         initialDir,
                                                         FILTERS_STRING_LIST.join(";;"));

    saveFileDialog->selectNameFilter (nameFilter);
    if (!preselectName.isEmpty()) {
        saveFileDialog->selectFile(preselectName);
    }
    saveFileDialog->setAcceptMode (QFileDialog::AcceptSave);
    saveFileDialog->setOption (QFileDialog::HideNameFilterDetails, false);

    const bool useQtFileDialog = LC_GET_ONE_BOOL("Defaults","UseQtFileOpenDialog");
    saveFileDialog->setOption (QFileDialog::DontUseNativeDialog, useQtFileDialog);

    // Overwrite confirmation is handled once, below, on the final
    // (extension-corrected) path. Suppress the Qt-drawn dialog's own built-in
    // confirmation so it does not stack with ours into a double prompt.
    saveFileDialog->setOption (QFileDialog::DontConfirmOverwrite, true);

    // Styling the QFileDialog widget
    std::unique_ptr<QCheckBox> checkBoxCombinedSave;

    if ((fileDialogMode == ExportLayersSelected) || (fileDialogMode == ExportLayersVisible))    {
       saveFileDialog->setOption (QFileDialog::DontUseNativeDialog, true);
       QLayout* layout = saveFileDialog->layout();
       if (layout != nullptr) {
           checkBoxCombinedSave = std::make_unique<QCheckBox>(QObject::tr("Combine all layers"));
           // layout->addWidget(checkBox_combinedSave.get());

           auto* gridLayout = dynamic_cast<QGridLayout*>(layout);
           if (gridLayout != nullptr) {
               auto* exportOptionsWidget = new LC_LayerExportOptionsWidget(saveFileDialog.get());
               gridLayout->addWidget(exportOptionsWidget, 5, 0, 1, 3);
           }
       }
    }

    // A native OS file panel (macOS/Windows) confirms overwrite itself and
    // ignores DontConfirmOverwrite; only a Qt-drawn dialog needs our manual
    // confirmation. Gate it so we never add a second prompt on top of the
    // native panel's own (the cause of the double "replace?" dialog).
    const bool qtDrawnDialog =
        saveFileDialog->testOption(QFileDialog::DontUseNativeDialog) ||
        QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);

    FileDialogResult result{};
    while (true) {
        if (saveFileDialog->QFileDialog::exec() == QDialog::Accepted) {
            result.filePath = QDir::toNativeSeparators(QFileInfo(saveFileDialog->QFileDialog::selectedFiles().at(0)).absoluteFilePath());
            result.dirPath = QFileInfo(result.filePath).absolutePath();
            result.fileName = QFileInfo(result.filePath).fileName();

            const QString selectedFilter = saveFileDialog->QFileDialog::selectedNameFilter();
            result.fileType = getFormatType(selectedFilter);

            // update file extension info
            updateFileExtension(result, selectedFilter);

            /* Confirm overwrite for the Qt-drawn dialog only; a native panel
               already asked. */
            if (qtDrawnDialog && QFileInfo::exists(result.filePath)) {
                const int replaceFileResponse = QMessageBox::warning(
                    QApplication::activeWindow(),
                    FILE_DIALOG_TITLES.at(fileDialogMode),
                    QObject::tr(R"(File "%1" already exists. Do you want to replace it?)").arg(result.fileName),
                    QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Cancel
                );

                if (replaceFileResponse != QMessageBox::Yes) {
                    continue;
                }
            }

            if (checkBoxCombinedSave != nullptr) {
                result.checkState = checkBoxCombinedSave->checkState();
            }

            LC_GROUP_GUARD("Paths");
            {
                LC_SET(FILE_IO_SETTINGS_PATHS.at(fileDialogMode), result.dirPath);
                LC_SET(FILTER_SETTINGS_PATHS.at(fileDialogMode), selectedFilter);
            }

            break;
        }
        result = {};
        break;
    }

    RS_DEBUG->print("LC_FileDialogService::getFileName: OK");
    return result;
}

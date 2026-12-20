/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2025 LibreCAD.org
 Copyright (C) 2025 sand1024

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

#include "lc_documentsstorage.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTemporaryFile>
#include <filesystem>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include "lc_filedialogservice.h"
#include "lc_filefingerprint.h"
#include "lc_layernames.h"
#include "qg_filedialog.h"
#include "rs_debug.h"
#include "rs_dialogfactory.h"
#include "rs_dialogfactoryinterface.h"
#include "rs_document.h"
#include "rs_fileio.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"
#include "rs_settings.h"

namespace {
    bool skipLayerNameWarnings = false;

    QString resolvedFilePath(QString path) {
        for (int i = 0; i < 16; ++i) {
            const QFileInfo info(path);
            if (info.isSymLink()) {
                path = info.symLinkTarget();
                if (path.isEmpty()) return {};
                continue;
            }
            const QString parent = info.dir().canonicalPath();
            return QDir::cleanPath(parent.isEmpty() ? info.absoluteFilePath() : QDir(parent).filePath(info.fileName()));
        }
        return {};
    }

    bool sameFilePath(const QString& first, const QString& second) {
        if (first.isEmpty() || second.isEmpty()) return false;
        std::error_code error;
        if (std::filesystem::equivalent(std::filesystem::u8path(first.toUtf8().constData()),
                                        std::filesystem::u8path(second.toUtf8().constData()), error)) return true;
        const QString a = resolvedFilePath(first);
        const QString b = resolvedFilePath(second);
        if (a.isEmpty() || b.isEmpty()) return true;
#ifdef Q_OS_WIN
        return a.compare(b, Qt::CaseInsensitive) == 0;
#else
        return a == b;
#endif
    }

    QString validatedFileAffix(const QString& affix, const QString& fallback) {
        for (const QChar character : affix) {
            if (character.unicode() < 0x20 || QStringLiteral("<>:\"/\\|?*").contains(character)) {
                return fallback;
            }
        }
        return affix;
    }

    QString backupFilePath(const QString& path) {
#ifndef Q_OS_WIN
        const QFileInfo info(path);
        if (LC_GET_ONE_BOOL("Defaults", "HideBackupFiles", true) && !info.fileName().startsWith('.')) {
            return info.dir().filePath("." + info.fileName());
        }
#endif
        return path;
    }

    void hideBackupFile([[maybe_unused]] const QString& path) {
#ifdef Q_OS_WIN
        if (!LC_GET_ONE_BOOL("Defaults", "HideBackupFiles", true)) {
            return;
        }
        QString nativePath = QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
        if (!nativePath.startsWith("\\\\?\\")) {
            if (nativePath.startsWith("\\\\")) {
                nativePath = "\\\\?\\UNC\\" + nativePath.mid(2);
            } else {
                nativePath.prepend("\\\\?\\");
            }
        }
        const auto* fileName = reinterpret_cast<const wchar_t*>(nativePath.utf16());
        const DWORD attributes = GetFileAttributesW(fileName);
        if (attributes == INVALID_FILE_ATTRIBUTES
            || !SetFileAttributesW(fileName, (attributes & ~FILE_ATTRIBUTE_NORMAL) | FILE_ATTRIBUTE_HIDDEN)) {
            const DWORD error = GetLastError();
            LC_ERR << "Could not hide backup file " << path << ": Windows error " << error;
        }
#endif
    }

    /**
     * Whether Save can write the drawing back to its file, in the format the
     * file was read from. It cannot for a format LibreCAD only reads, such as
     * a Shapefile or a DWG older than R2000.
     */
    bool canSaveInPlace(const RS_Graphic* graphic) {
        return RS_FileIO::instance()->canExport(graphic->getFormatType());
    }

    QString recoveryCopyName(const QString& fileName) {
        const QFileInfo info(fileName);
        return info.dir().filePath(info.completeBaseName() + QStringLiteral("_recovered.dxf"));
    }
}

LC_DocumentsStorage::LC_DocumentsStorage() = default;

bool LC_DocumentsStorage::checkLayerNames(RS_Graphic& graphic, RS2::FormatType type) {
    const auto error = LC_LayerNames::blockingError(graphic, type);
    if (!error.isEmpty()) {
        confirmLayerNames(error, true);
        return false;
    }
    if (skipLayerNameWarnings) {
        return true;
    }
    const auto issues = LC_LayerNames::warnings(graphic, type);
    return issues.isEmpty() || confirmLayerNames(issues, false);
}

bool LC_DocumentsStorage::confirmLayerNames(const QString& details, bool blocked) {
    QMessageBox box(QMessageBox::Warning, tr("Layer names"), {}, QMessageBox::Cancel,
                    QApplication::activeWindow());
    box.setTextFormat(Qt::PlainText);
    box.setDefaultButton(QMessageBox::Cancel);
    box.setInformativeText(details);
    if (blocked) {
        box.setText(tr("Cannot save these layer names in the selected format."));
        box.exec();
        return false;
    }

    box.setText(tr("Other CAD programs may reject this drawing. Cancel to rename the layers or save with the current names."));
    auto* save = box.addButton(tr("Save unchanged"), QMessageBox::AcceptRole);
    box.setCheckBox(new QCheckBox(tr("Skip layer name warnings for this session")));
    box.exec();
    if (box.clickedButton() != save) {
        return false;
    }
    skipLayerNameWarnings = box.checkBox()->isChecked();
    return true;
}

bool LC_DocumentsStorage::saveDocument(RS_Document* document, RS_GraphicView * graphicView,  bool &cancelled) {
    bool result = false;
    cancelled = false;

    if (document != nullptr) {
        document->setGraphicView(graphicView);
        RS_Graphic* graphic = document->getGraphic();
        const auto fileName = graphic->getFilename();
        if (graphic->isDxfRecoverySourceFile(fileName)) {
            RS_DIALOGFACTORY->commandMessage(
                tr("The original legacy DXF is protected. Choose a different name for the recovered drawing."));
            result = doSaveGraphicAs(graphic, graphicView, cancelled,
                                     recoveryCopyName(fileName), graphic->getFormatType());
        } else if (fileName.isEmpty()) {
            result = doSaveGraphicAs(graphic, graphicView, cancelled);
        } else if (graphic->sourceFileIdentity().valid && !graphic->sourceFileIdentity().matches(fileName)) {
            RS_DIALOGFACTORY->commandMessage(
                tr("The source drawing changed since it was opened. Choose another name to avoid overwriting it."));
            result = doSaveGraphicAs(graphic, graphicView, cancelled, fileName, graphic->getFormatType());
        } else if (!canSaveInPlace(graphic)) {
            // writing another format under the file's name would destroy it
            RS_DIALOGFACTORY->commandMessage(
                tr("LibreCAD cannot save \"%1\" in its own format. Choose a name to save the drawing as.")
                    .arg(QFileInfo(fileName).fileName()));
            result = doSaveGraphicAs(graphic, graphicView, cancelled, fileName, RS2::FormatDXFRW);
        } else {
            const QFileInfo info(fileName);
            if (!info.isWritable()) {
                return false;
            }
            if (!checkLayerNames(*graphic, graphic->getFormatType())) {
                cancelled = true;
                return true;
            }
            QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));
            result = doSave(graphic, true);
            QApplication::restoreOverrideCursor();
        }
    }
    return result;
}

bool LC_DocumentsStorage::doSaveGraphicAs(RS_Graphic* graphic, RS_GraphicView *graphicView, bool &cancelled, const QString& currentFileName,
                                          const RS2::FormatType preferredType){
    auto dialogResult = askSaveFileDetails(currentFileName, preferredType);

    const QString fileName = dialogResult.filePath;
    RS2::FormatType saveFormat = dialogResult.fileType;

    bool result = false;
    if (fileName.isEmpty() || !checkLayerNames(*graphic, saveFormat)) {
        // cancel is not an error - returns true
        result = true;
        cancelled = true;
    } else {
        QApplication::setOverrideCursor( QCursor(Qt::WaitCursor));
        graphic->setGraphicView(graphicView);
        result = saveGraphicAs(graphic, fileName, saveFormat, true);
        QApplication::restoreOverrideCursor();
    }
    return result;
}

LC_FileDialogService::FileDialogResult LC_DocumentsStorage::askSaveFileDetails(const QString& currentFileName,
                                                                               const RS2::FormatType preferredType) {
    return LC_FileDialogService::getFileDetails(LC_FileDialogService::SaveDrawing, currentFileName, preferredType);
}

bool LC_DocumentsStorage::autoSaveDocument(RS_Document* document, RS_GraphicView * graphicView, QString& autosaveFileName){
    bool result = false;
    if (document != nullptr) {
        document->setGraphicView(graphicView);
        result = autoSaveGraphic(document->getGraphic(), autosaveFileName);
    }
    return result;
}

bool LC_DocumentsStorage::saveBlockAs(RS_Graphic* block, const QString& fileName, RS2::FormatType format) {
    if (!block || fileName.isEmpty() || !checkLayerNames(*block, format)) {
        return false;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool result = RS_FileIO::instance()->fileExport(*block, fileName, format);
    QApplication::restoreOverrideCursor();
    return result;
}

bool LC_DocumentsStorage::saveDocumentAs(const RS_Document* document, RS_GraphicView * graphicView, bool &cancelled) {
    cancelled = false;
    bool result = false;
    if (document != nullptr) {
        RS_Graphic* graphic = document->getGraphic();
        auto fileName = graphic->getFilename();
        if (graphic->isDxfRecoverySourceFile(fileName))
            fileName = recoveryCopyName(fileName);
        result = doSaveGraphicAs(graphic, graphicView, cancelled, fileName);
    }
    return result;
}

bool LC_DocumentsStorage::loadDocument(const RS_Document *document, const QString &fileName) const {
    return loadDocument(document, fileName, RS2::FormatUnknown);
}

bool LC_DocumentsStorage::loadDocument(const RS_Document* document, const QString& fileName, const RS2::FormatType type,
                                      const RS2::DxfTextEncoding encoding) const {
    bool result = false;
    if (document != nullptr && !fileName.isEmpty()) {
        // cosmetics..
        qApp->processEvents(QEventLoop::AllEvents, 1000);
        result = loadGraphic(document->getGraphic(), fileName, type, encoding);
    } else {
        //statusBar()->showMessage(tr("Opening aborted"), 2000);
    }
    return result;
}

bool LC_DocumentsStorage::loadDocumentFromTemplate(const RS_Document* document, const RS_GraphicView * graphicView, const QString& fileName, const RS2::FormatType type) const {
    bool result = false;

    if (document==nullptr || fileName.isEmpty()) {
        return result;
    }

    result = loadGraphicFromTemplate(document->getGraphic(), fileName, type);

    if (result) {
        graphicView->zoomAuto(false);
    }
    return result;
}

/**
 * Loads the given file into this graphic.
 */
bool LC_DocumentsStorage::loadGraphicFromTemplate(RS_Graphic* graphic, const QString &templateFileName, const RS2::FormatType type) const {
    // clean all:
    graphic->initForNewDocument();

    // import template file:
    const bool ret = RS_FileIO::instance()->fileImport(*graphic, templateFileName, type);
    finalizeTemplateGraphic(*graphic);
    return ret;
}

void LC_DocumentsStorage::finalizeTemplateGraphic(RS_Graphic& graphic) const {
    const QString autosaveFilename = createAutoSaveFileName(QFileInfo(QDir::tempPath() + "/" + tr("Unnamed") + ".dxf"));
    graphic.setFilename(QString{});
    graphic.clearSourceFileIdentity();
    graphic.setFormatType(RS2::FormatDXFRW);
    graphic.markSaved(QFileInfo().lastModified());
    graphic.setAutosaveFileName(autosaveFilename);
}

bool LC_DocumentsStorage::loadGraphic(RS_Graphic* graphic, const QString &filename, const RS2::FormatType type,
                                     const RS2::DxfTextEncoding encoding) const {
    graphic->initForNewDocument();
    const LC_FileIdentity sourceIdentity = LC_FileIdentity::capture(filename);

    const bool ret = RS_FileIO::instance()->fileImport(*graphic, filename, type, nullptr, encoding);

    if (ret) {
        graphic->setSourceFileIdentity(sourceIdentity);
        finalizeLoadedGraphic(*graphic, filename);
    }
    return ret;
}

void LC_DocumentsStorage::finalizeLoadedGraphic(RS_Graphic& graphic, const QString& filename) const {
    graphic.onLoadingCompleted();
    const QFileInfo finfo(filename);
    graphic.setAutosaveFileName(availableAutoSaveFileName(finfo, graphic));
    graphic.setFilename(filename);
    if (!graphic.sourceFileIdentity().valid ||
        !graphic.sourceFileIdentity().refersToPath(filename)) {
        graphic.setSourceFileIdentity(LC_FileIdentity::capture(filename));
    }
    // Keep repairs and recovery imports dirty after markSaved clears the flag.
    const bool importMutated = graphic.takeImportGeometryMutated();
    graphic.markSaved(finfo.lastModified());
    if (importMutated || !graphic.dxfRecoverySourceFile().isEmpty())
        graphic.setModified(true);
}

bool LC_DocumentsStorage::doSave(RS_Graphic* graphic, const bool sameFile) {
    bool result = false;
    const RS2::FormatType actualType = graphic->getFormatType();

//	- This is not an AutoSave operation.  This is a manual
//	  save operation.  So, ...
//		- Set working file name to the drawing file name.
//		- Backup drawing file (if necessary).
//	------------------------------------------------------
    const QString filename = graphic->getFilename();

    // Refuse before making a backup or changing either on-disk file.
    if (graphic->isDxfRecoverySourceFile(filename)) {
        RS_DIALOGFACTORY->commandMessage(
            tr("The original legacy DXF is protected. Save the recovered drawing to a different file."));
        return false;
    }

    const QFileInfo finfo(filename);
    const QDateTime fileLastModifyTime = finfo.lastModified();
    const QDateTime graphicLastSaveTime = graphic->getLastSaveTime();
    //bug#3414993

    //modifiedTime should only be used for the same filename
    if (sameFile && graphicLastSaveTime.isValid() && fileLastModifyTime != graphicLastSaveTime) {
        //file modified by others
        RS_DIALOGFACTORY->commandMessage(
            QObject::tr("File on disk modified. Please save to another file to avoid data loss! File modified: %1").arg(filename));
        return false;
    }
    const auto& sourceIdentity = graphic->sourceFileIdentity();
    const bool isOriginalSourcePath = sourceIdentity.refersToPath(filename) ||
        (sourceIdentity.valid && QFileInfo(filename).canonicalFilePath() == sourceIdentity.canonicalPath);
    const bool isOriginalSourceObject = sourceIdentity.refersToSameObject(filename);
    if (sourceIdentity.valid && !sourceIdentity.matches(filename) &&
        (isOriginalSourcePath || isOriginalSourceObject)) {
        RS_DIALOGFACTORY->commandMessage(
            QObject::tr("File identity changed on disk. Please save to another file to avoid data loss! File: %1").arg(filename));
        return false;
    }

    const QString& actualName = filename;
    if (LC_GET_ONE_BOOL("Defaults","AutoBackupDocument", true)) {
        backupDrawingFile(filename, graphic);
    }

    /*	Save drawing file if able to created associated object. */
    if (!actualName.isEmpty()) {
        graphic->prepareForSave();
        result = RS_FileIO::instance()->fileExport(*graphic, actualName, actualType);
        // a drawing that failed to save still has changes to lose
        if (result) {
            const QFileInfo actualFileInfo(actualName);
            graphic->markSaved(actualFileInfo.lastModified());
            graphic->setSourceFileIdentity(LC_FileIdentity::capture(actualName));
            if (actualType == RS2::FormatDXFRW12) {
                const QStringList names = graphic->getLineTypeList().namesOutsideR12();
                if (!names.isEmpty()) {
                    RS_DIALOGFACTORY->commandMessage(
                        tr("R12 holds line type names of up to 31 letters, digits, $, - and _; programs that read R12 may reject: %1")
                            .arg(names.join(QStringLiteral(", "))));
                }
            }
        }
    }

    // A proposed autosave name can become another window's Save As destination.
    // Only clean up an unchanged copy this document actually wrote.
    if (result) {
        const QString autosave = graphic->getAutoSaveFileName();
        if (!autosave.isEmpty() && QFileInfo(autosave) != QFileInfo(filename) &&
            !graphic->isDxfRecoverySourceFile(autosave) && graphic->hasCurrentAutosave()) {
            QFile::remove(autosave);
        }
    }
    return result;
}

bool LC_DocumentsStorage::autoSaveGraphic(RS_Graphic* graphic, QString& fileName) {
    bool ret = false;
    RS_DEBUG->print("LC_DocumentsStorage::autoSaveGraphic: isModified=%d", graphic->isModified());
    if (graphic->isModified()) {
        // Autosave writes DXF, whatever format the drawing is saved in: DXF is
        // what LibreCAD writes most reliably, and it can write it for every
        // drawing. createAutoSaveFileName() names the file *.dxf.
        const RS2::FormatType actualType = RS2::FormatDXFRW;
        QString autosaveFileName = graphic->getAutoSaveFileName();
        RS_DEBUG->print("LC_DocumentsStorage::autoSaveGraphic: autosaveFileName='%s'", autosaveFileName.toLatin1().data());
        if (!autosaveFileName.isEmpty()) {
            if (sameFilePath(autosaveFileName, graphic->getFilename()) ||
                graphic->sourceFileIdentity().refersToSameObject(autosaveFileName)) {
                RS_DIALOGFACTORY->commandMessage(tr("Autosave was skipped because its path points to the source drawing."));
                fileName = autosaveFileName;
                return false;
            }
            const QFileInfo pending(autosaveFileName);
            if ((pending.exists() || pending.isSymLink()) && !graphic->hasCurrentAutosave()) {
                const QString filename = graphic->getFilename();
                autosaveFileName = availableAutoSaveFileName(filename.isEmpty() ? pending : QFileInfo(filename), *graphic);
                graphic->setAutosaveFileName(autosaveFileName);
            }
            RS_DEBUG->print("LC_DocumentsStorage::autoSaveGraphic: attempting export to '%s'", autosaveFileName.toLatin1().data());
            ret = RS_FileIO::instance()->fileExport(*graphic, autosaveFileName, actualType);
            if (ret) {
                hideBackupFile(autosaveFileName);
                graphic->recordAutosave();
            }
            RS_DEBUG->print("LC_DocumentsStorage::autoSaveGraphic: export result=%d", ret);
            /*
             fixme - sand - don't mark file as non-modified on auto-save.
             *QFileInfo finfo(autosaveFileName);
            graphic->markSaved(finfo.lastModified());
            */
        } else {
            RS_DEBUG->print("LC_DocumentsStorage::autoSaveGraphic: autosaveFileName is empty, skipping export");
        }
        fileName = autosaveFileName;
    } else {
        // file not modified
        RS_DEBUG->print("LC_DocumentsStorage::autoSaveGraphic: file not modified, skipping");
        ret = true;
    }
    return ret;
}

bool LC_DocumentsStorage::exportGraphics(RS_Graphic* graphic, const QString& fileName, const RS2::FormatType formatType) {
    if (fileName.isEmpty() || graphic->isDxfRecoverySourceFile(fileName) || !checkLayerNames(*graphic, formatType)) {
        return false;
    }
    graphic->setFilename(fileName);
    graphic->setFormatType(formatType);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool result = RS_FileIO::instance()->fileExport(*graphic, fileName, formatType);
    QApplication::restoreOverrideCursor();
    if (result) {
        graphic->markSaved(QFileInfo(fileName).lastModified());
    }
    return result;
}

bool LC_DocumentsStorage::saveGraphicAs(RS_Graphic* graphic, const QString &filename, const RS2::FormatType type, const bool forceSave) {
    if (graphic->isDxfRecoverySourceFile(filename)) {
        RS_DIALOGFACTORY->commandMessage(
            tr("The original legacy DXF is protected. Save the recovered drawing to a different file."));
        return false;
    }
    bool ret = false;

    // Check/memorize if file name we want to use as new file
   // name is the same as the actual file name.

    const auto filenameSaved = graphic->getFilename();
    bool filenameIsSame = filename == filenameSaved;
    const auto formatTypeSaved = graphic->getFormatType();

    graphic->setFilename(filename);
    graphic->setFormatType(type);

    // When drawing is saved using a different name than the actual
    // drawing file name, make LibreCAD think that drawing file
    // has been modified, to make sure the drawing file saved.
    if (!filenameIsSame || forceSave) {
        graphic->setModified(true);
        filenameIsSame = false;
    }
    ret = doSave(graphic, filenameIsSame);

    if (ret) {
        graphic->setAutosaveFileName(availableAutoSaveFileName(QFileInfo(filename), *graphic));
    } else {
        //do not modify filenames:
        graphic->setFilename(filenameSaved);
        graphic->setFormatType(formatTypeSaved);
    }
    return ret;
}

bool LC_DocumentsStorage::backupDrawingFile(const QString &drawingFileName, const RS_Graphic* graphic) {
    const QString backupFileSuffix = LC_GET_ONE_STR("Defaults", "BackupFileSuffix", "~");
    return backupDrawingFile(drawingFileName, backupFileSuffix, graphic);
}

bool LC_DocumentsStorage::backupDrawingFile(const QString &drawingFileName, const QString& backupSuffix,
                                           const RS_Graphic* graphic) {
    const QString suffix = validatedFileAffix(backupSuffix, QStringLiteral("~"));
    QFile source(drawingFileName);
    if (drawingFileName.isEmpty() || suffix.isEmpty() || !QFileInfo(source).isFile() ||
        !source.open(QIODevice::ReadOnly)) {
        return false;
    }

    // Only rotate a backup we published for this source and destination.
    // Derive candidate names locally, never from stored settings.
    const QByteArray origin = QFileInfo(source).absoluteFilePath().toUtf8();
    for (int slot = 0; ; ++slot) {
        const QString number = slot == 0 ? QString() : "." + QString::number(slot);
        const QString path = backupFilePath(drawingFileName + number + suffix);
        if (graphic && graphic->isDxfRecoverySourceFile(path)) {
            RS_DIALOGFACTORY->commandMessage(
                tr("Skipped a backup that would replace the protected original legacy DXF."));
            return false;
        }
        const QFileInfo target(path);
        if (target.isSymLink() || (target.exists() && (!target.isFile() || !target.isWritable()))) {
            continue;
        }
        const QByteArray paths = origin + '\0' + target.absoluteFilePath().toUtf8();
        const QString key = QString::fromLatin1(QCryptographicHash::hash(paths, QCryptographicHash::Sha256).toHex());
        const bool rotate = target.exists();
        QByteArray expected;
        if (rotate) {
            expected = QByteArray::fromHex(LC_GET_ONE_STR("BackupFingerprints", key, "").toLatin1());
            if (expected.isEmpty()) {
                continue;
            }
        }

        // A fresh backup must not replace a file created during the copy.
        // For rotation, stage the copy before checking the previous backup.
        QTemporaryFile fresh(target.dir().filePath(".librecad-backup-XXXXXX"));
        QSaveFile replacement(path);
        replacement.setDirectWriteFallback(false);
        if (rotate && !replacement.open(QIODevice::WriteOnly)) {
            continue;
        }
        if (!rotate && !fresh.open()) {
            return false;
        }
        QIODevice* output = rotate ? static_cast<QIODevice*>(&replacement) : &fresh;
        const QByteArray digest = lc::file::contentDigest(source, output);
        if (digest.isEmpty()) {
            return false;
        }
        if (rotate) {
            if (lc::file::fingerprint(QFileInfo(path), expected) != expected) {
                // Do not stage the same rejected candidate again on each save.
                LC_SET_ONE("BackupFingerprints", key, QString());
                if (!source.seek(0)) {
                    return false;
                }
                continue;
            }
            if (!replacement.commit()) {
                return false;
            }
        } else {
            if (!fresh.flush() || !fresh.rename(path)) {
                return false;
            }
            fresh.setAutoRemove(false);
        }
        hideBackupFile(path);
        QFile backup(path);
        if (backup.open(QIODevice::ReadOnly)) {
            const QByteArray id = lc::file::identity(backup);
            if (!id.isEmpty()) {
                const QByteArray fingerprint = id + digest;
                LC_SET_ONE("BackupFingerprints", key, QString::fromLatin1(fingerprint.toHex()));
            }
        }
        return true;
    }
}

QString LC_DocumentsStorage::availableAutoSaveFileName(const QFileInfo& fileInfo, const RS_Graphic& graphic) const {
    // A file already beside the drawing may itself be a Save As destination.
    // Keep it out of both autosave writes and cleanup after a manual save.
    QFileInfo candidate(createAutoSaveFileName(fileInfo));
    QString prefix = QStringLiteral("#recovered_");
    while (candidate.exists() || candidate.isSymLink() || graphic.isDxfRecoverySourceFile(candidate.filePath())) {
        candidate.setFile(createAutoSaveFileName(fileInfo, prefix));
        prefix.prepend('#');
    }
    return candidate.filePath();
}

QString LC_DocumentsStorage::createAutoSaveFileName(const QFileInfo &fileInfo) const {
    return createAutoSaveFileName(fileInfo, LC_GET_ONE_STR("Defaults", "AutosaveFilePrefix", "#"));
}

QString LC_DocumentsStorage::createAutoSaveFileName(const QFileInfo &fileInfo, const QString &filePrefix) const {
    QString autosaveFileName = createAutoSaveFileName(fileInfo.path(), filePrefix, fileInfo.fileName());
    // autosave writes DXF: name the file so that it opens as DXF
    if (fileInfo.suffix().compare("dxf", Qt::CaseInsensitive) != 0) {
        autosaveFileName += ".dxf";
    }
    return autosaveFileName;
}

QString LC_DocumentsStorage::createAutoSaveFileName(const QString& path, const QString &filePrefix,  const QString& fileName) const {
    const QString prefix = validatedFileAffix(filePrefix.isEmpty() ? QStringLiteral("#") : filePrefix,
                                            QStringLiteral("#"));
    return backupFilePath(QDir(path).filePath(prefix + fileName));
}

/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2011 Rallaz (rallazz@gmail.com)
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

#include "qg_librarywidget.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QKeyEvent>
#include <QListView>
#include <QPushButton>
#include <QSplitter>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTimer>
#include <QTreeView>
#include <QVBoxLayout>

#include "lc_action_block_library_insert.h"
#include "lc_containertraverser.h"
#include "lc_graphicviewport.h"
#include "lc_offsetimportsession.h"
#include "lc_printviewportrenderer.h"
#include "qg_actionhandler.h"
#include "rs_actioninterface.h"
#include "rs_debug.h"
#include "rs_fileio.h"
#include "rs_graphic.h"
#include "rs_painter.h"
#include "rs_settings.h"
#include "rs_system.h"

namespace {
    // fixme - sand - rework, use reusable class
    bool writePng(const QString& pngPath, const QPixmap& pixmap) {
        QImageWriter iio;
        QImage img = pixmap.toImage();
        img = img.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        // iio.setImage(img);
        iio.setFileName(pngPath);
        iio.setFormat("PNG");
        if (!iio.write(img)) {
            RS_DEBUG->print(RS_Debug::D_ERROR, "QG_LibraryWidget::getPathToPixmap: Cannot write thumbnail: '%s'",
                            pngPath.toLatin1().data());
            return false;
        }
        return true;
    }
}

/*
 *  Constructs a QG_LibraryWidget as a child of 'parent', with the
 *  name 'name' and widget flags set to 'f'.
 *
 * @author Rallaz
 */
QG_LibraryWidget::QG_LibraryWidget(const QG_ActionHandler* actionHandler, QWidget* parent, const char* name, const Qt::WindowFlags fl)
    : LC_GraphicViewAwareWidget(parent, name, fl), m_actionHandler{actionHandler} {
    m_thumbnailCacheRoot = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
        QDir::separator() + "iconCache" + QDir::separator();
    const auto vboxLayout = new QVBoxLayout(this);
    vboxLayout->setSpacing(2);
    vboxLayout->setContentsMargins(2, 2, 2, 2);
    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->setChildrenCollapsible(false);
    m_dirView = new QTreeView(splitter);
    m_dirView->setRootIsDecorated(true);
    m_dirView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    splitter->addWidget(m_dirView);
    m_ivPreview = new QListView(splitter);
    m_ivPreview->setViewMode(QListView::IconMode);
    splitter->addWidget(m_ivPreview);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    vboxLayout->addWidget(splitter);
    m_bInsert = new QPushButton(tr("Insert"), this);
    vboxLayout->addWidget(m_bInsert);

    const auto refreshButtonsLayout = new QHBoxLayout();
    m_bRefresh = new QPushButton(tr("Refresh"), this);
    refreshButtonsLayout->addWidget(m_bRefresh);
    m_bRebuild = new QPushButton(tr("Rebuild"), this);
    refreshButtonsLayout->addWidget(m_bRebuild);
    vboxLayout->addLayout(refreshButtonsLayout);

    buildTree();

    connect(m_dirView, &QTreeView::expanded, this, &QG_LibraryWidget::expandView);
    connect(m_dirView, &QTreeView::collapsed, this, &QG_LibraryWidget::collapseView);
    connect(m_dirView, &QTreeView::clicked, this, &QG_LibraryWidget::updatePreview);
    connect(m_bInsert, &QPushButton::clicked, this, &QG_LibraryWidget::insert);
    connect(m_bRefresh, &QPushButton::clicked, this, &QG_LibraryWidget::refresh);
    connect(m_bRebuild, &QPushButton::clicked, this, &QG_LibraryWidget::buildTree);

    updateWidgetSettings();
}

QG_LibraryWidget::~QG_LibraryWidget() = default;

void QG_LibraryWidget::setGraphicView([[maybe_unused]] RS_GraphicView* gview) {
    // todo - add further processing later
}

void QG_LibraryWidget::setActionHandler(const QG_ActionHandler* ah) {
    m_actionHandler = ah;
}

/**
 * Escape releases focus.
 */
void QG_LibraryWidget::keyPressEvent(QKeyEvent* e) {
    switch (e->key()) {
        case Qt::Key_Escape: emit escape();
            break;
        default:
            QWidget::keyPressEvent(e);
            break;
    }
}

/**
 * Insert.
 */
void QG_LibraryWidget::insert() {
    const QItemSelectionModel* selIconView = m_ivPreview->selectionModel();
    const QModelIndex idx = selIconView->currentIndex();
    const QStandardItem* item = m_iconModel->itemFromIndex(idx);
    if (item == nullptr) {
        return;
    }

    QString dxfPath = getItemPath(item);

    if (QFileInfo(dxfPath).isReadable()) {
        if (m_actionHandler != nullptr) {
            const std::shared_ptr<RS_ActionInterface> a = m_actionHandler->setCurrentAction(RS2::ActionLibraryInsert);
            if (a) {
                auto* action = static_cast<LC_ActionBlockLibraryInsert*>(a.get());
                action->setFile(std::move(dxfPath));
            }
            else {
                RS_DEBUG->print(RS_Debug::D_ERROR, "QG_LibraryWidget::insert:" "Cannot create action RS_ActionLibraryInsert");
            }
        }
    }
    else {
        RS_DEBUG->print(RS_Debug::D_ERROR, "QG_LibraryWidget::insert: Can't read file: '%s'", dxfPath.toLatin1().data());
    }
}

/**
 * Refresh
 */
void QG_LibraryWidget::refresh() {
    scanTree();
    updatePreview(m_dirView->selectionModel()->currentIndex());
}

/**
 * Scan library tree for new items
 */
void QG_LibraryWidget::scanTree() {
    QStringList directoryList = RS_SYSTEM->getDirectoryList("library");
    foreach(auto& directory, directoryList) {
        appendTree(nullptr, directory);
    }

    const QString customPath = LC_GET_ONE_STR("Paths", "Library", "");

    if (customPath.size() > 0) {
        //todo: make the custom path more flexible
        appendTree(nullptr, customPath);
    }
}

/**
 * (Re)build dirModel and iconModel from scratch
 */
void QG_LibraryWidget::buildTree() {
    m_dirModel = std::make_unique<QStandardItemModel>();
    m_iconModel = std::make_unique<QStandardItemModel>();
    scanTree();
    m_dirView->setModel(m_dirModel.get());
    m_ivPreview->setModel(m_iconModel.get());
    m_dirModel->setHorizontalHeaderLabels(QStringList(tr("Directories")));
}

/**
 * Appends the given directory to the given list view item. Called recursively until all
 * library directories are appended.
 *
 * @author Rallaz
 */
void QG_LibraryWidget::appendTree(QStandardItem* item, const QString& directory) {
    //    QStringList::Iterator it;
    const QDir dir(directory);

    if (!dir.exists()) {
        return;
    }

    // read subdirectories of this directory:
    QStringList lDirectoryList = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);

    if (item == nullptr) {
        item = m_dirModel->invisibleRootItem();
    }

    foreach(const auto& lDirectory, lDirectoryList) {
        QStandardItem* newItem = nullptr;

        // Look for an item already existing and take this
        //   instead of making a new one:
        for (int j = 0; j < item->rowCount(); ++j) {
            QStandardItem* const searchItem = item->child(j);
            if (searchItem->text() == lDirectory) {
                newItem = searchItem;
                break;
            }
        }

        // Create new item if no existing was found:
        if (newItem == nullptr) {
            newItem = new QStandardItem(QIcon(":/icons/folderclosed.lci"), lDirectory);
            item->setChild(item->rowCount(), newItem);
        }
        appendTree(newItem, directory + QDir::separator() + lDirectory);
    }
    item->sortChildren(0, Qt::AscendingOrder);
}

/**
 * Change the icon item when is expanded.
 *
 * @author Rallaz
 */
void QG_LibraryWidget::expandView(const QModelIndex& idx) const {
    QStandardItem* item = m_dirModel->itemFromIndex(idx);
    if (item != nullptr) {
        item->setIcon(QIcon(":/icons/fileopen.lci"));
    }
}

/**
 * Change the icon item when is collapsed.
 *
 * @author Rallaz
 */
void QG_LibraryWidget::collapseView(const QModelIndex& idx) const {
    QStandardItem* item = m_dirModel->itemFromIndex(idx);
    if (item != nullptr) {
        item->setIcon(QIcon(":/icons/folderclosed.lci"));
    }
}

QLayout* QG_LibraryWidget::getTopLevelLayout() const {
    return layout();
}

/**
 * Updates the icon preview.
 *
 * @author Rallaz
 */
void QG_LibraryWidget::updatePreview(const QModelIndex& idx) {
    const QStandardItem* item = m_dirModel->itemFromIndex(idx);
    if (item == nullptr) {
        return;
    }

    ++m_thumbnailGeneration;
    if (m_thumbnailSession) {
        m_thumbnailSession->cancel();
        delete m_thumbnailSession.data();
        m_thumbnailSession = nullptr;
    }
    m_pendingThumbnails.clear();
    m_nextThumbnail = 0;

    QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));

    // dir from the point of view of the library browser (e.g. /mechanical/screws)
    const QString directory = getItemDir(item); //RLZ change to do-while
    m_iconModel->clear();

    // List of all directories that contain part libraries:
    const QStringList directoryList = RS_SYSTEM->getDirectoryList("library");
    QDir itemDir;
    QStringList itemPathList;

    // look in all possible system directories for DXF files in the current library path:
    for (const auto & i : directoryList) {
        itemDir.setPath(i + directory);

        if (itemDir.exists()) {
            QStringList itemNameList = itemDir.entryList(QStringList("*.dxf"), QDir::Files, QDir::Name);
            for (const auto & j : itemNameList) {
                itemPathList += itemDir.path() + QDir::separator() + j;
            }
        }
    }

    // Sort entries:
    itemPathList.sort();

    // Fill items into icon view:
    for (int i = 0; i < itemPathList.size(); ++i) {
        const QString sourcePath = itemPathList.at(i);
        const QFileInfo sourceInfo(sourcePath);
        const QString label = sourceInfo.completeBaseName();
        const QString cachedPath = getPathToPixmap(directory, sourceInfo.fileName(), sourcePath);
        const QIcon icon = cachedPath.isEmpty() ? QIcon(QPixmap(64, 64)) : QIcon(cachedPath);
        const auto newItem = new QStandardItem(icon, label);
        m_iconModel->setItem(i, newItem);
        if (cachedPath.isEmpty()) {
            m_pendingThumbnails.push_back({sourcePath, getThumbnailOutputPath(directory, sourcePath),
                                           m_iconModel->index(i, 0), m_thumbnailGeneration});
        }
    }
    QApplication::restoreOverrideCursor();
    if (!m_pendingThumbnails.empty()) {
        QTimer::singleShot(0, this, &QG_LibraryWidget::processNextThumbnail);
    }
}

//RLZ change to do-while
/**
 * @return Directory (in terms of the List view) to the given item (e.g. /mechanical/screws)
 */
QString QG_LibraryWidget::getItemDir(const QStandardItem* item) {
    if (item == nullptr) {
        return {};
    }

    const QStandardItem* parent = item->parent();
    return getItemDir(parent) + QDir::separator() + QString("%1").arg(item->text());
}

/**
 * @return Path of the DXF file that is represented by the given item.
 */
QString QG_LibraryWidget::getItemPath(const QStandardItem* item) {
    if (item == nullptr) {
        return {};
    }
    const QItemSelectionModel* selDirView = m_dirView->selectionModel();
    const QModelIndex idx = selDirView->currentIndex();
    const QStandardItem* dirItem = m_dirModel->itemFromIndex(idx);
    const QString dir = getItemDir(dirItem);

    // List of all directories that contain part libraries:
    QStringList directoryList = RS_SYSTEM->getDirectoryList("library");

    // look in all possible system directories for DXF files in the current library path:
    for (auto & it : directoryList) {
        QDir itemDir(it + dir);
        if (itemDir.exists()) {
            QString dxfFile = it + dir + QDir::separator() + item->text() + ".dxf";
            if (QFileInfo(dxfFile).isReadable()) {
                return dxfFile;
            }
        }
    }

    return {};
}

/**
 * @return Pixmap that serves as icon for the given DXF File.
 * The existing PNG file is returned or created and returned..
 *
 * @param dir Library directory (e.g. "/mechanical/screws")
 * @param dxfFile File name (e.g. "screw1.dxf")
 * @param dxfPath Full path to the existing DXF file on disk
 *                          (e.g. /home/tux/.qcad/library/mechanical/screws/screw1.dxf)
 */
/**
 * @return Path to an existing, current thumbnail or an empty string if it must be regenerated.
 */
QString QG_LibraryWidget::getPathToPixmap(const QString& dir, const QString& dxfFile, const QString& dxfPath) {
    RS_DEBUG->print("QG_LibraryWidget::getPathToPixmap: " "dir: '%s' dxfFile: '%s' dxfPath: '%s'", dir.toLatin1().data(),
                    dxfFile.toLatin1().data(), dxfPath.toLatin1().data());

    // List of all directories that contain part libraries:
    QStringList directoryList = RS_SYSTEM->getDirectoryList("library");
    directoryList.prepend(m_thumbnailCacheRoot);

    QFileInfo fiDxf(dxfPath);

    // look in all possible system directories for PNG files
    //  in the current library path:
    foreach(QString path, directoryList) {
        QString itemDir = path + dir;
        QString pngPath = itemDir + QDir::separator() + fiDxf.baseName() + ".png";
        RS_DEBUG->print("QG_LibraryWidget::getPathToPixmap: checking: '%s'", pngPath.toLatin1().data());
        QFileInfo fiPng(pngPath);

        // the thumbnail exists:
        if (fiPng.isFile()) {
            RS_DEBUG->print("QG_LibraryWidget::getPathToPixmap: dxf date: %s, png date: %s",
                            fiDxf.lastModified().toString().toLatin1().data(), fiPng.lastModified().toString().toLatin1().data());
            if (fiPng.lastModified() > fiDxf.lastModified()) {
                RS_DEBUG->print("QG_LibraryWidget::getPathToPixmap: thumbnail found: '%s'", pngPath.toLatin1().data());
                return pngPath;
            }
            RS_DEBUG->print("QG_LibraryWidget::getPathToPixmap: thumbnail needs to be updated: '%s'", pngPath.toLatin1().data());
        }
    }

    return {};
}

QString QG_LibraryWidget::getThumbnailOutputPath(const QString& dir, const QString& dxfPath) const {
    return m_thumbnailCacheRoot + dir + QDir::separator() + QFileInfo(dxfPath).baseName() + ".png";
}

void QG_LibraryWidget::processNextThumbnail() {
    if (m_thumbnailSession) {
        return;
    }
    while (m_nextThumbnail < m_pendingThumbnails.size()) {
        const ThumbnailRequest request = m_pendingThumbnails[m_nextThumbnail++];
        if (request.generation != m_thumbnailGeneration || !request.item.isValid() ||
            request.item.model() != m_iconModel.get()) {
            continue;
        }
        const RS2::FormatType type = RS_FileIO::detectFormat(request.sourcePath);
        if (!LC_OffsetImportSession::supportsType(type)) {
            continue;
        }

        auto* session = new LC_OffsetImportSession(this);
        m_thumbnailSession = session;
        const QPointer<QG_LibraryWidget> alive(this);
        const QPointer<LC_OffsetImportSession> pending(session);
        if (!session->start(request.sourcePath, type, RS2::DxfTextEncoding::Declared, false,
            [alive, pending, request](LC_OffsetImportSession::Outcome outcome) {
                if (!alive || !pending || alive->m_thumbnailSession != pending) return;
                alive->m_thumbnailSession = nullptr;
                pending->deleteLater();
                if (request.generation == alive->m_thumbnailGeneration && request.item.isValid() &&
                    request.item.model() == alive->m_iconModel.get() &&
                    outcome.status == LC_OffsetImportSession::Status::Complete && outcome.graphic &&
                    !outcome.sourceUnverified && outcome.sourceStamp.matches(request.sourcePath) &&
                    alive->renderThumbnail(request.outputPath, *outcome.graphic)) {
                    alive->m_iconModel->setData(request.item, QIcon(request.outputPath), Qt::DecorationRole);
                }
                if (request.generation == alive->m_thumbnailGeneration) {
                    QTimer::singleShot(0, alive, &QG_LibraryWidget::processNextThumbnail);
                }
            })) {
            m_thumbnailSession = nullptr;
            delete session;
            continue;
        }
        return;
    }
    m_pendingThumbnails.clear();
    m_nextThumbnail = 0;
}

bool QG_LibraryWidget::renderThumbnail(const QString& pngPath, RS_Graphic& graphic) {
    RS_SYSTEM->createPaths(QFileInfo(pngPath).absolutePath());
    QPixmap buffer(128, 128); // fixme - sand - add settings for thumbnail size, generate per setting!
    RS_Painter painter(&buffer);
    painter.setBackground(RS_Color(255, 255, 255));
    painter.eraseRect(0, 0, 128, 128);

    LC_GraphicViewport viewport;
    viewport.setSize(128, 128);

    viewport.setDocument(&graphic);
    viewport.initAfterDocumentOpen();
    viewport.zoomAuto(false);

    LC_PrintViewportRenderer renderer(&viewport, &painter);
    renderer.loadSettings();
    renderer.setupPainter(&painter);

    for (RS_Entity* e : lc::LC_ContainerTraverser{graphic, RS2::ResolveAll}.entities()) {
        if (e != nullptr && e->rtti() != RS2::EntityHatch) {
            RS_Pen pen = e->getPen();
            pen.setColor(Qt::black);
            e->setPen(pen);
            renderer.justDrawEntity(&painter, e);
        }
    }

    // GraphicView deletes painter
    painter.end();

    // Write to PNG
    const bool written = writePng(pngPath, std::move(buffer));
    if (written) {
        LC_LOG << "Writing to " << pngPath << " OK";
    }
    return written;
}

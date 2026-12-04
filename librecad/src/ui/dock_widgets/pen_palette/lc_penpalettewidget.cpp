/*******************************************************************************
 *
 This file is part of the LibreCAD project, a 2D CAD program

 Copyright (C) 2024 LibreCAD.org
 Copyright (C) 2024 sand1024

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

#include "lc_penpalettewidget.h"

#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QScrollBar>
#include <QString>
#include <QStyleHints>
#include <QStyledItemDelegate>
#include <QTimer>

#include "lc_flexlayout.h"
#include "lc_linetypelist.h"
#include "lc_linetypenames.h"
#include "lc_mouse_tracking_table_view.h"
#include "lc_penitem.h"
#include "lc_penpalettedata.h"
#include "lc_penpalettemodel.h"
#include "lc_penpaletteoptions.h"
#include "lc_penpaletteoptionsdialog.h"
#include "lc_tableitem_delegate_base.h"
#include "qc_applicationwindow.h"
#include "qg_pentoolbar.h"
#include "rs_entity.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"
#include "rs_layer.h"
#include "rs_modification.h"
#include "rs_selection.h"

class QTableView;

static bool drawingRedefinesLineType(const RS_Graphic* graphic, RS2::LineType lineType) {
    if (graphic == nullptr) {
        return false;
    }
    const LC_LineType* entry = graphic->findLineType(LC_LineTypeNames::lineTypeToName(lineType));
    return entry != nullptr && LC_LineTypeList::redefinesBuiltIn(*entry);
}

// Palette rows use stock patterns. A named pen can refer to a drawing's own
// pattern even when it uses the built-in's canonical name.
static bool usesStockLineType(const RS_Pen& pen, bool drawingRedefinesBuiltIn) {
    return pen.getLineTypeFoldId() == 0 && (!drawingRedefinesBuiltIn || !pen.hasLineTypeName());
}

/**
 * Delegate used to paint underline lines for table grid
 */
class LC_PenPaletteGridDelegate : public LC_TableItemDelegateBase {
public:
    explicit LC_PenPaletteGridDelegate(LC_MouseTrackingTableView * parent,
                                       LC_PenPaletteOptions* options,
                                       LC_PenPaletteModel* model) : LC_TableItemDelegateBase(parent) {
        m_options = options;
        m_model = model;
        auto palette = parent->palette();
        // m_hoverRowBackgroundColor = palette.color(QPalette::AlternateBase);
        m_hoverRowBackgroundColor = palette.color(QPalette::Mid);
    }

    void doPaint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const int col = index.column();
        const int actualColor = m_model->translateColumn(col);
        if (actualColor  == LC_PenPaletteModel::COLUMNS::COLOR_ICON) {
            const auto pen = m_model->getPen(index.row());
            if (pen != nullptr){
                QRect colorRect = option.rect;
                const int originalWidth = colorRect.width();
                const int newWidth = colorRect.height() - 8;
                // center color box in cell
                const int widthDelta = originalWidth - newWidth;
                const int leftDelta = widthDelta / 2;
                const int rightDelta = widthDelta - leftDelta;

                colorRect.adjust(leftDelta+1, 6, -rightDelta-1, -6);

                painter->fillRect(colorRect, Qt::black);
                colorRect.adjust(1, 1, -1, -1);
                const auto color = pen->getColor();
                painter->fillRect(colorRect, color);
            }
        }
        else {
            QStyledItemDelegate::paint(painter, option, index);
        }
        const bool drawGrid = m_options != nullptr && m_options->showGrid;
        if (drawGrid) {
            drawHorizontalGridLine(painter, option);
        }
    }

private:
    LC_PenPaletteOptions* m_options{nullptr};
    LC_PenPaletteModel* m_model {nullptr};
};

/**
 * Overall initialization
 * @param title
 * @param parent
 */
LC_PenPaletteWidget::LC_PenPaletteWidget(const QString& title, QWidget* parent) : LC_GraphicViewAwareWidget(parent),
                                                                                  Ui::LC_PenPaletteWidget() {
    setupUi(this);

    // make buttons flexible
    auto* layButtonsFlex = new LC_FlexLayout(0, 3, 3);
    layButtonsFlex->fillFromLayout(layButtons);
    int buttonsPosition = gridLayout->indexOf(layButtons);
    QLayoutItem* pItem = gridLayout->takeAt(buttonsPosition);
    delete pItem;

    int settingsWidgetPosition = gridLayout->indexOf(tbSettings);
    QLayoutItem* pLayoutItem = gridLayout->takeAt(settingsWidgetPosition);
    delete pLayoutItem;

    gridLayout->addLayout(layButtonsFlex, 0, 0, 1, 1);
    gridLayout->addWidget(tbSettings, 0, 1, 1, 1);
    gridLayout->setAlignment(tbSettings, Qt::AlignTop);

    // make controls flexible

    auto* layPenColorFlex = new LC_FlexLayout(0, 3, 3, 45);
    layPenColorFlex->fillFromLayout(layPenColor);
    layPenColorFlex->fillFromLayout(layTypeWidth);
    layPenColorFlex->setSoftBreakItems({2, 4, 6});
    layPenColorFlex->setFullWidthItems({1, 3, 5, 7});
    gridLayout->addLayout(layPenColorFlex, 4, 0, 1, 2);

    setWindowTitle(title);

    // load generic options
    auto options = new LC_PenPaletteOptions();
    options->loadFromSettings();

    // load pens data from storage
    m_penPaletteData = new LC_PenPaletteData(options);
    bool itemsLoaded = m_penPaletteData->loadItems();
    if (!itemsLoaded) {
        // todo... potentially, it is possible to show dialog there - yet probably it's better stay with default pens..
    }

    m_penPaletteModel = new LC_PenPaletteModel(options, m_penPaletteData);

    initPenEditor();
    initFilteringSection();
    initTableView();
    initToolBar();

    // set first pen item
    if (m_penPaletteModel->rowCount(QModelIndex()) > 0) {
        LC_PenItem* item = m_penPaletteModel->getPen(0);
        m_penPaletteModel->setActivePen(item);
    }
    else {
        tbRemove->setEnabled(false);
    }
    updateWidgetSettings();
}

/**
 * Just initialization of button handlers
 */
void LC_PenPaletteWidget::initToolBar() const {
    connect(tbEditApplyToSelection, &QToolButton::clicked, this, &LC_PenPaletteWidget::applyEditorPenToSelection);
    connect(tbEditSelectEntities, &QToolButton::clicked, this, &LC_PenPaletteWidget::selectEntitiesWithAttributesPenByPenEditor);
    connect(tbEditSelectEntitiesByResolvedPen, &QToolButton::clicked, this, &LC_PenPaletteWidget::selectEntitiesWithDrawingPenByPenEditor);
    connect(tbEditSelectFromEntity, &QToolButton::clicked, this, &LC_PenPaletteWidget::fillPenEditorBySelectedEntityAttributesPen);
    connect(tbEditSelectResolvedFromEntity, &QToolButton::clicked, this, &LC_PenPaletteWidget::fillPenEditorBySelectedEntityDrawingPen);
    connect(tbEditApplyFromCurrent, &QToolButton::clicked, this, &LC_PenPaletteWidget::fillPenEditorByPenToolBarPen);
    connect(tbSetAsCurrent, &QToolButton::clicked, this, &LC_PenPaletteWidget::applyEditorPenToPenToolBar);
    connect(tbEditSave, &QToolButton::clicked, this, &LC_PenPaletteWidget::createOrUpdatePenItem);

    connect(tbRemove, &QToolButton::clicked, this, &LC_PenPaletteWidget::removeActivePenItem);
    connect(tbPickFromActiveLayer, &QToolButton::clicked, this, &LC_PenPaletteWidget::fillPenEditorByActiveLayer);
    connect(tbApplyToActiveLayer, &QToolButton::clicked, this, &LC_PenPaletteWidget::applyEditorPenToActiveLayer);
    connect(tbUpdateCurrentPenByActiveLayer, &QToolButton::clicked, this, &LC_PenPaletteWidget::updatePenToolbarByActiveLayer);
    connect(tbSettings, &QToolButton::clicked, this, &LC_PenPaletteWidget::invokeOptionsDialog);
}

/**
 * setup of table view
 */
void LC_PenPaletteWidget::initTableView() {
    tableView->setModel(m_penPaletteModel);

    QHeaderView* horizontalHeader = tableView->horizontalHeader();
    horizontalHeader->setMinimumSectionSize(21);
    horizontalHeader->setSectionResizeMode(QHeaderView::ResizeMode::ResizeToContents);
    horizontalHeader->setStretchLastSection(true);
    horizontalHeader->hide();

    tableView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tableView->setFocusPolicy(Qt::NoFocus);
    tableView->setMinimumHeight(140);
    tableView->setSelectionBehavior(QAbstractItemView::SelectRows);

    tableView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tableView->setShowGrid(false);

    QHeaderView* verticalHeader = tableView->verticalHeader();
    const QFontMetrics fm(font());
    const int itemHeight = fm.height() + 5;
    verticalHeader->setDefaultSectionSize(itemHeight);
    verticalHeader->setOffset(2);
    verticalHeader->hide();

    tableView->setColumnWidth(m_penPaletteModel->translateColumn(LC_PenPaletteModel::COLOR_ICON), itemHeight);
    tableView->setColumnWidth(m_penPaletteModel->translateColumn(LC_PenPaletteModel::COLOR_NAME), itemHeight * 5);
    tableView->setColumnWidth(m_penPaletteModel->translateColumn(LC_PenPaletteModel::TYPE_ICON), itemHeight);
    tableView->setColumnWidth(m_penPaletteModel->translateColumn(LC_PenPaletteModel::WIDTH_ICON), itemHeight);
#ifndef DONT_FORCE_WIDGETS_CSS
    tableView->setStyleSheet("QWidget {background-color: white;}  QScrollBar{ background-color: none }");
#endif

    connect(tableView, &QTableView::clicked, this, &LC_PenPaletteWidget::onTableClicked);
    connect(tableView, &QTableView::customContextMenuRequested, this, &LC_PenPaletteWidget::onTableViewContextMenuInvoked);
    connect(tableView->selectionModel(), &QItemSelectionModel::selectionChanged, this, &LC_PenPaletteWidget::onTableSelectionChanged);

    connect(m_penPaletteModel, &LC_PenPaletteModel::modelChange, this, &LC_PenPaletteWidget::onModelChanged);
    connect(m_penPaletteData, &LC_PenPaletteData::modelDataChange, this, &LC_PenPaletteWidget::onPersistentItemsChanged);

    tableView->setContextMenuPolicy(Qt::CustomContextMenu);
    tableView->setTrackingItemDelegate(new LC_PenPaletteGridDelegate(tableView, m_penPaletteModel->getOptions(), m_penPaletteModel));
}

/**
 * Handler for changes of persistent model (pen data).
 * Here save of pen data model occurs - and if file may not be opened for save, the user is prompted to change the option for correct file location.
 * If the user decide not to change options with file - file will not be saved, and this logic will be involved on next modification of model.
 * If there will not be modifications and the user will exist the application - well, all not saved changes will be lost.
 *
 */
void LC_PenPaletteWidget::onPersistentItemsChanged() {
    bool itemsSaved = m_penPaletteData->saveItems();
    while (!itemsSaved) {
        const bool showOptions = invokeUnableToSavePenDataDialog();
        if (showOptions) {
            invokeOptionsDialog(true);
            itemsSaved = m_penPaletteData->saveItems();
        }
        else {
            // user skipped options, so we still cant' save data - yet that's to user. Will ask next time, however
            itemsSaved = true;
        }
    }
}

/**
 * setup of editor area
 */
void LC_PenPaletteWidget::initPenEditor() {
    cbColor->init(true, true);
    cbWidth->init(true, true);
    cbType->init(true, true);
    connect(lePenName, &QLineEdit::textChanged, this, &LC_PenPaletteWidget::onPenEditorChanged);
    connect(lePenName, &QLineEdit::returnPressed, this, &LC_PenPaletteWidget::createOrUpdatePenItem);
    connect(cbColor, &QG_ColorBox::currentIndexChanged, this, &LC_PenPaletteWidget::onPenEditorColorChanged);
    connect(cbWidth, &QG_WidthBox::currentIndexChanged, this, &LC_PenPaletteWidget::onPenEditorWidthChanged);
    connect(cbType, &QG_LineTypeBox::currentIndexChanged, this, &LC_PenPaletteWidget::onPenEditorLineTypeChanged);
}

/**
 * Filtering section initialization
 */
void LC_PenPaletteWidget::initFilteringSection() {
    // restore mode for filter
    cbHighlightMode->setChecked(m_penPaletteModel->getOptions()->filterIsInHighlightMode);
    // add handlers
    connect(leFilterMask, &QLineEdit::textChanged, this, &LC_PenPaletteWidget::filterMaskChanged);
    connect(cbHighlightMode, &QCheckBox::clicked, this, &LC_PenPaletteWidget::filterMaskChanged);
}

/**
 * Context menu for table view
 * @param pos
 */
void LC_PenPaletteWidget::onTableViewContextMenuInvoked([[maybe_unused]] const QPoint& pos) {
    const int itemsCount = m_penPaletteModel->rowCount(QModelIndex());
    const int selectedItemsCount = tableView->selectionModel()->selectedRows().size();
    if (itemsCount > 0 && selectedItemsCount > 0) {
        auto contextMenu = std::make_unique<QMenu>(this);
        /*QLabel *caption = new QLabel(tr("Pens Menu"), this);
        QPalette palette;
        palette.setColor(caption->backgroundRole(), RS_Color(0, 0, 0));
        palette.setColor(caption->foregroundRole(), RS_Color(255, 255, 255));
        caption->setPalette(palette);
        caption->setAlignment(Qt::AlignCenter);*/

        using ActionMemberFunc = void (LC_PenPaletteWidget::*)();
        const auto addActionFunc = [this, &contextMenu](const QString& iconName, const QString& name, ActionMemberFunc func) {
            contextMenu->addAction(QIcon(":/icons/" + iconName + ".lci"), name, this, func);
        };

        if (selectedItemsCount == 1) {
            addActionFunc("pen_apply_to_selection", tr("&Apply Pen To Selection"), &LC_PenPaletteWidget::applySelectedPenToSelection);
            addActionFunc("pen_2_current", tr("&Set As Current Pen"), &LC_PenPaletteWidget::applySelectedPenItemToPenToolBar);
            addActionFunc("pen_to_layer", tr("&Apply Pen To Active Layer"), &LC_PenPaletteWidget::applySelectedPenItemToActiveLayer);
            addActionFunc("select_by_pen_resolved", tr("&Select Entities With Attributes Pen"),
                          &LC_PenPaletteWidget::selectEntitiesWithAttributesPenBySelectedPenItem);
            addActionFunc("select_by_pen_drawing", tr("&Select Entities With Drawing Pen"),
                          &LC_PenPaletteWidget::selectEntitiesWithDrawingPenBySelectedPenItem);

            contextMenu->addSeparator();
            addActionFunc("rename_active_block", tr("&Edit Pen"), &LC_PenPaletteWidget::editSelectedPenItem);
            addActionFunc("remove", tr("&Remove Pen"), &LC_PenPaletteWidget::removeSelectedPenItem);
        }
        else {
            // for multiselect - only rename
            addActionFunc("remove", tr("&Remove Pens"), &LC_PenPaletteWidget::removeSelectedPenItems);
        }
        contextMenu->exec(QCursor::pos());
    }
}

/**
 * Handles changes in the model to properly update remove button
 */
void LC_PenPaletteWidget::onModelChanged() const {
    const int count = m_penPaletteModel->rowCount(QModelIndex());
    const bool hasActivePen = m_penPaletteModel->getActivePen() != nullptr;
    tbRemove->setEnabled((count > 0) && hasActivePen);
}

/**
 * Handler for table item activation
 * @param modelIndex
 */
void LC_PenPaletteWidget::onTableClicked(const QModelIndex& modelIndex) {
    if (!modelIndex.isValid()) {
        return;
    }

    // increase clicks count. Double click should be processed additionally, as QT does not work well if both clicked and doubleClicked
    // slots are used for table view.  So on first click - we'll activate item, and start the time for potential double click processing
    m_clicksCount++;

    if (m_clicksCount == 1) {
        // if we're in first call, we'll activate clicked row and pen item

        LC_PenItem* pen = m_penPaletteModel->getPen(modelIndex.row());
        if (pen == nullptr) {
            return;
        }

        // just make pen active and put it into editor
        m_penPaletteModel->setActivePen(pen);
        fillPenEditorByPenItem(pen);

        // invoke double click processing via one-shot timer. If double click will occur - we'll handle this on timer's call
        const QStyleHints* styleHints = QGuiApplication::styleHints();
        const int interval = styleHints->mouseDoubleClickInterval();
        QTimer::singleShot(interval, this, &LC_PenPaletteWidget::doDoubleClick);
    }
}

void LC_PenPaletteWidget::doDoubleClick() {
    if (m_clicksCount == 2) {
        // that's actual double click, call appropriate method
        onTableRowDoubleClicked();
    }
    // hm... it seems that it was single click where timer was fired.. so clear the counter
    m_clicksCount = 0;
}

/**
 * handler for double click on table view item
 */
void LC_PenPaletteWidget::onTableRowDoubleClicked() {
    // execute command specified by option
    switch (m_penPaletteModel->getOptions()->doubleClickOnTableMode) {
        case LC_PenPaletteOptions::DOUBLE_CLICK_DOES_NOTHING:
            break;
        case LC_PenPaletteOptions::DOUBLE_CLICK_SELECT_ENTITIES_BY_ATTRIBUTES_PEN:
            selectEntitiesWithAttributesPenBySelectedPenItem();
            break;
        case LC_PenPaletteOptions::DOUBLE_CLICK_SELECT_ENTITIES_BY_DRAWING_PEN:
            selectEntitiesWithAttributesPenByPenEditor();
            break;
        default:
            break;
    }
}

/**
 * Handler for table selection change
 * @param selected
 * @param deselected
 */
void LC_PenPaletteWidget::onTableSelectionChanged(const QItemSelection& selected, const QItemSelection& deselected) const {
    QItemSelectionModel* selectionModel{tableView->selectionModel()};

    for (auto index : selected.indexes()) {
        selectionModel->select(QItemSelection(index, index), QItemSelectionModel::Select);
    }

    for (auto index : deselected.indexes()) {
        selectionModel->select(QItemSelection(index, index), QItemSelectionModel::Deselect);
    }
}

/**
 * Displays options dialogs and applies changes, if necessary
 */
void LC_PenPaletteWidget::invokeOptionsDialog(const bool focusOnFile) {
    LC_PenPaletteOptions* options = m_penPaletteModel->getOptions();
    auto dlg = LC_PenPaletteOptionsDialog(this, options, focusOnFile);
    const QString oldFileName = options->pensFileName;
    const int dialogResult = dlg.exec();
    if (dialogResult == QDialog::Accepted) {
        options->saveToSettings();
        m_penPaletteModel->update(true);
        update();
        if (!focusOnFile) {
            // this is normal invocation via settings button
            const QString newFileName = options->pensFileName;
            if (oldFileName != newFileName) {
                // next time, we'll try to read pens from new file. It's safer to do this rather
                // than save pen items to new file (yet this is still may be possible if the user will
                // change pens data and so save attempt will be performed to new file...
                // potentially, it is possible just to save new file in settings and use current file util restart
                // yet this is also quite a messy way... So let's ask for restart.
                QMessageBox::warning(this, tr("Pen palette"),
                                     tr(
                                         "Location of pens file is changed, please restart the application so new pens file will be used.\n\n"
                                         "Please note that if you'll save pen via editor without restart, current pens from palette will be saved "
                                         "in the new file and therefore existing content of it will be overridden."));
            }
        }
    }
}

/**
 * Creates new pen item or updates existing one (based on pen's name).
 * If name was not changed - pen will be updated, otherwise - new one will be created.
 */
void LC_PenPaletteWidget::createOrUpdatePenItem() {
    const QString penName = lePenName->text();
    if (!penName.isEmpty()) {
        const QString actualPenName = penName.trimmed();

        // try to find the pen with such name
        LC_PenItem* penItem = m_penPaletteModel->findPenForName(actualPenName);
        bool existingPen = true;
        if (penItem == nullptr) {
            // no pen name found, need to create
            penItem = m_penPaletteModel->createNewItem(penName);
            existingPen = false;
        }

        RS2::LineType lineType = RS2::LineType::LineTypeUnchanged;
        const int lineTypeIndex = cbType->currentIndex();
        if (lineTypeIndex > 0) {
            // 0 is unchanged
            lineType = cbType->getLineType();
        }
        penItem->setLineType(lineType);

        RS2::LineWidth width = RS2::LineWidth::WidthUnchanged;
        const int widthIndex = cbWidth->currentIndex();
        if (widthIndex > 0) {
            // 0 is unchanged
            width = cbWidth->getWidth();
        }

        penItem->setLineWidth(width);

        RS_Color color = LC_PenInfoRegistry::createUnchangedColor();

        const int colorIndex = cbColor->currentIndex();
        if (colorIndex > 0) {
            color = cbColor->getColor();
        }

        penItem->setColor(color);

        // store pen in model
        if (existingPen) {
            m_penPaletteModel->itemEdited(penItem);
        }
        else {
            m_penPaletteModel->addItem(penItem);
        }

        // cleanup pen editor and make it unchanged
        markEditingPenChanged(false);
    }
}

/**
 * Applies pen item that is currently selected in the table to selected entities in drawing
 */
void LC_PenPaletteWidget::applySelectedPenToSelection() {
    LC_PenItem* item = getSelectedPenItem();
    if (item != nullptr) {
        const RS2::LineType lineType = item->getLineType();
        const RS2::LineWidth width = item->getLineWidth();
        const RS_Color color = item->getColor();
        const bool colorCheck = !LC_PenInfoRegistry::isUnchangedColor(color);

        doApplyPenAttributesToSelection(lineType, width, color, colorCheck);

        redrawDrawing();
    }
}

/**
 * Applies pen from editor to selected entities in drawing
 */
void LC_PenPaletteWidget::applyEditorPenToSelection() const {
    const int lineTypeIndex = cbType->currentIndex();
    RS2::LineType lineType = RS2::LineType::LineTypeUnchanged;
    if (lineTypeIndex > 0) {
        // not unchanged
        lineType = cbType->getLineType();
    }
    RS2::LineWidth width = RS2::LineWidth::WidthUnchanged;
    const int widthIndex = cbWidth->currentIndex();
    if (widthIndex > 0) {
        // 0 is unchanged
        width = cbWidth->getWidth();
    }

    RS_Color color = LC_PenInfoRegistry::createUnchangedColor();
    const int colorIndex = cbColor->currentIndex();
    bool colorCheck = false;
    if (colorIndex > 0) {
        // 0 is unchanged
        color = cbColor->getColor();
        colorCheck = true;
    }

    doApplyPenAttributesToSelection(lineType, width, color, colorCheck);

    redrawDrawing();
}

/**
 * Actual method for applying of pen to selection. Basically, this is really similar to Change Attributes action,
 * pen attributes are applied to selected entities via RS_Modification  (so internally, this is like normal
 * change of attributes)
 * @param lineType
 * @param width
 * @param color
 * @param modifyColor
 */
void LC_PenPaletteWidget::doApplyPenAttributesToSelection(RS2::LineType lineType, RS2::LineWidth width, RS_Color color,
                                                          bool modifyColor) const {
    if (m_graphicView != nullptr) {
        const auto doc = m_graphicView->getDocument();
        const auto selectedSet = doc->getSelection();
        if (!selectedSet->isEmpty()) {
            QList<RS_Entity*> selectedEntities;
            selectedSet->collectSelectedEntities(selectedEntities);
            if (!selectedEntities.isEmpty()) {
                doc->undoableModify(m_graphicView->getViewPort(),
                                    [color, width, lineType, modifyColor, selectedEntities](LC_DocumentModificationBatch& ctx)-> bool {
                                        RS_AttributesData data;
                                        data.pen = RS_Pen(color, width, lineType);
                                        data.changeColor = modifyColor;
                                        data.changeLineType = lineType != RS2::LineTypeUnchanged;
                                        data.changeWidth = width != RS2::WidthUnchanged;
                                        data.changeLayer = false;
                                        RS_Modification::changeAttributes(selectedEntities, data, ctx);
                                        // The clones already carry the edited pen and keep their own layer.
                                        ctx.dontSetActiveLayerAndPen();
                                        return true;
                                    }, [](const LC_DocumentModificationBatch& ctx, RS_Document* d)-> void {
                                        d->select(ctx.entitiesToAdd);
                                    });
            }
        }
    }
}

/**
 * Picks pen from selected entities attributes and fill pen editor by them.
 * Pen is not resolved, so it corresponds pen stored in selected entity
 */
void LC_PenPaletteWidget::fillPenEditorBySelectedEntityAttributesPen() {
    doFillPenEditorBySelectedEntity(false);
}

/**
 * Picks pen from selected entities and fill pen editor by them.
 * Pen is resolved, so it corresponds to the pen that is used for actual drawing of selected entity.
 */
void LC_PenPaletteWidget::fillPenEditorBySelectedEntityDrawingPen() {
    doFillPenEditorBySelectedEntity(true);
}

/**
 * Utility method for filling pen editor by selected entity pen
 * First it checks whether only one entity is selected, an if so - extracts pen's attributes
 * @param resolvePenOnEntitySelect flag that indicates whether resolved pen should be applied to the editor (if true) or just pen from entity's attributes
 */
void LC_PenPaletteWidget::doFillPenEditorBySelectedEntity(const bool resolvePenOnEntitySelect) {
    if (m_graphicView == nullptr) {
        return;
    }
    // first we collect selected entitites
    QList<RS_Entity*> selectedEntities;
    const auto graphic = m_graphicView->getGraphic(true);
    graphic->collectSelected(selectedEntities);

    if (selectedEntities.size() != 1) {
        // only one entity selected is expected
        showEntitySelectionInfoDialog();
    }
    else {
        const RS_Entity* entity = selectedEntities.at(0);

        // retrieve pen to apply
        const RS_Pen pen = entity->getPen(resolvePenOnEntitySelect);

        // apply pen to editor controls
        doFillPenEditorByPen(pen);
    }
}

/**
 * Select entities with attributes pen that matched to pen info that is selected in the table
 */
void LC_PenPaletteWidget::selectEntitiesWithAttributesPenBySelectedPenItem() {
    doSelectEntitiesBySelectedPenItem(false, false);
}

/**
 * Select entities with drawing pen that matches pen info that is selected in the table
 */
void LC_PenPaletteWidget::selectEntitiesWithDrawingPenBySelectedPenItem() {
    doSelectEntitiesBySelectedPenItem(true, true);
}

/**
 * Selects entities that matches to pen item that is selected in the table
 * @param resolvePens - flag that indicates that entity's pen should be resolved
 * @param resolveLayers - flat that indicates that entity's layer should be resolved
 */
void LC_PenPaletteWidget::doSelectEntitiesBySelectedPenItem(const bool resolvePens, const bool resolveLayers) const {
    // obtain selected item
    LC_PenItem* item = getSelectedPenItem();
    if (item != nullptr) {
        // prepare pen attributes
        const RS2::LineType lineType = item->getLineType();
        const RS2::LineWidth lineWidth = item->getLineWidth();
        const RS_Color color = item->getColor();
        const bool colorCheck = !LC_PenInfoRegistry::isUnchangedColor(color);

        // do actual selection of entities by pen
        doSelectEntitiesThatMatchToPenAttributes(lineType, lineWidth, color, colorCheck, resolvePens, resolveLayers);
    }
}

/**
 * Selects entities with pen attributes as it is set in editor pen
 */
void LC_PenPaletteWidget::selectEntitiesWithAttributesPenByPenEditor() const {
    constexpr bool resolvePens = false;
    constexpr bool resolveLayers = false;
    doSelectEntitiesByPenEditor(resolvePens, resolveLayers);
}

/**
 * Selects entities with drawing pen attributes as it is set in editor pen
 */
void LC_PenPaletteWidget::selectEntitiesWithDrawingPenByPenEditor() const {
    constexpr bool resolvePens = true;
    constexpr bool resolveLayers = true;
    doSelectEntitiesByPenEditor(resolvePens, resolveLayers);
}

/**
 * Common method for selecting entities by pen attributes specified by editor's pen
 * @param resolvePens - true if entity's pen should be resolved, false otherwise
 * @param resolveLayers  - true entity's layer should be resolve, false otherwise
 */
void LC_PenPaletteWidget::doSelectEntitiesByPenEditor(const bool resolvePens, const bool resolveLayers) const {
    const int lineTypeIndex = cbType->currentIndex();
    RS2::LineType lineType = RS2::LineTypeUnchanged;
    if (lineTypeIndex > 0) {
        // not unchanged
        lineType = cbType->getLineType();
    }
    RS2::LineWidth width = RS2::WidthUnchanged;
    const int widthIndex = cbWidth->currentIndex();
    if (widthIndex > 0) {
        // not unchanged
        width = cbWidth->getWidth();
    }

    RS_Color color = LC_PenInfoRegistry::createUnchangedColor();
    const int colorIndex = cbColor->currentIndex();
    bool colorCheck = false;
    if (colorIndex > 0) {
        // not unchanged
        color = cbColor->getColor();
        colorCheck = true;
    }

    // do actual selection
    doSelectEntitiesThatMatchToPenAttributes(lineType, width, color, colorCheck, resolvePens, resolveLayers);
}

/**
 * Inner method of selecting entities that matches to given pen attributes.
 * It take cares of "unchanged" values that acts as "any value is suitable" condition for entity selection.
 * Due to this, it is possible have quite a powerful selection functionality and select entities that match the pen only partially - say, entities with
 * specified color only and so on.
 *
 * From the logic point of view, entities are selected using logical AND logic - i.e entities are selected only if their pens matches ALL specified attributes.
 * Without a doubt, it is easy to add also "OR" logic of match there, however, it might be quite confusing for the user...
 *
 * @param lineType - target line type
 * @param width - target line width
 * @param color - target color
 * @param colorCheck - flag that indicates that color should be checked during entity match
 * @param resolvePens - indicates whether entity's pen should be resolved or not for match
 * @param resolveLayers - indicates whether entity's layer should resolved on not for match
 */
void LC_PenPaletteWidget::doSelectEntitiesThatMatchToPenAttributes(const RS2::LineType lineType, const RS2::LineWidth width,
                                                                   const RS_Color& color, const bool colorCheck, const bool resolvePens,
                                                                   const bool resolveLayers) const {
    if (m_graphicView == nullptr) {
        return;
    }
    const auto graphic = m_graphicView->getGraphic(true);
    const bool matchLineType = lineType != RS2::LineTypeUnchanged;
    const bool redefinedLineType = matchLineType && drawingRedefinesLineType(graphic, lineType);
    int selectedCount = 0;
    bool hasEntitiesOnFrozenLayers = false;
    bool hasEntitiesOnLockedLayers = false;
    QList<RS_Entity*> entitiesToSelect;
    foreach(auto e, graphic->getEntityList()) {
        // fixme - review and change!

        // based on parameter, we'll use either entity's attributes pen - or resolved pen that is actually used for drawing
        RS_Pen pen = e->getPen(resolvePens);

        if (matchLineType && (pen.getLineType() != lineType || !usesStockLineType(pen, redefinedLineType))) {
            continue;
        }

        if (width != RS2::WidthUnchanged) {
            // test line width  match only if target line width is not "unchanged" (which means "any")
            if (width != pen.getWidth()) {
                continue;
            }
        }

        if (colorCheck) {
            // check for color if it is requested by parameter
            // todo - check and verify equality implementation... should we take care of flags there?
            if (color != pen.getColor()) {
                continue;
            }
        }

        // additional check - if entity is matched, might it be that it is on layer which is hidden or frozen?
        const RS_Layer* layer = e->getLayer(resolveLayers);
        if (layer->isFrozen()) {
            hasEntitiesOnFrozenLayers = true;
        }
        if (layer->isLocked()) {
            hasEntitiesOnLockedLayers = true;
        }
        else {
            // we are on normal layer and entity is matched - so simply select it
            entitiesToSelect.append(e);
            selectedCount++;
        }
    }

    if (selectedCount == 0) {
        // no entities are actually selected
        if (m_penPaletteModel->getOptions()->showNoSelectionMessage) {
            // based by options, we'll let know the user that we can't select
            showNoSelectionDialog(hasEntitiesOnFrozenLayers, hasEntitiesOnLockedLayers);
        }
    }
    else {
        // just update drawing with selected entities
        RS_Selection::selectEntitiesList(m_graphicView->getDocument(), m_graphicView->getViewPort(), entitiesToSelect, true);
        redrawDrawing();
    }
}

/**
 * Updates actual pen in pen toolbar by the pen of current active layer.
 * This is just nice convenient shortcut and  usability improvement.
 * The pen tool bar's pen is updated on active layer change - yet only if the user didn't modify actual pen manually.
 * Therefore, if it is necessary to return active pen to "by layer" state, it's necessary to do this manually and set all 3 attributes of pen there.
 * This method eliminates that and simply sets the pen of active layer to pen toolbar in one click.
 */
void LC_PenPaletteWidget::updatePenToolbarByActiveLayer() const {
    if (!isVisible()) {
        return;
    }
    QG_PenToolBar* penToolBar = QC_ApplicationWindow::getAppWindow()->getPenToolBar();
    if (penToolBar != nullptr) {
        if (m_layerList != nullptr) {
            const RS_Layer* layer = m_layerList->getActive();
            if (layer != nullptr) {
                const RS_Pen layerPen = layer->getPen();
                penToolBar->setLayerLineType(layerPen, true);
                penToolBar->setLayerWidth(layerPen.getWidth(), true);
                penToolBar->setLayerColor(layerPen.getColor(), true);
            }
        }
    }
}

QLayout* LC_PenPaletteWidget::getTopLevelLayout() const {
    return layout();
}

/**
 *  Applies attributes of pen in the editor to the pen toolbar.
 *  Only attributes that are not "unchanged" are applied.
 */
void LC_PenPaletteWidget::applyEditorPenToPenToolBar() const {
    QG_PenToolBar* penToolBar = QC_ApplicationWindow::getAppWindow()->getPenToolBar();

    if (penToolBar != nullptr) {
        if (m_layerList != nullptr) {
            const RS_Layer* layer = m_layerList->getActive();
            if (layer != nullptr) {
                const RS_Pen layerPen = layer->getPen();
                const int lineTypeIndex = cbType->currentIndex();
                if (lineTypeIndex > 0) {
                    // it is not unchanged value
                    const RS2::LineType lineType = cbType->getLineType();

                    // todo... mmm - what is semantic of "by block" in pen toolbar?
                    if (lineType == RS2::LineType::LineByLayer) {
                        // we set pen from currently active layer
                        penToolBar->setLayerLineType(layerPen, true);
                    }
                    else {
                        // set linetype from editor
                        penToolBar->setLineType(lineType);
                    }
                }

                const int widthIndex = cbWidth->currentIndex();
                if (widthIndex > 0) {
                    // this is not "unchanged" value, so apply it
                    const RS2::LineWidth width = cbWidth->getWidth();
                    if (width == RS2::LineWidth::WidthByLayer) {
                        // for by layer we use pen from active layer
                        penToolBar->setLayerWidth(layerPen.getWidth(), true);
                    }
                    else {
                        // set width from editor
                        penToolBar->setWidth(width);
                    }
                }

                const int colorIndex = cbColor->currentIndex();
                if (colorIndex > 0) {
                    // again, proceed if color is not "unchanged"
                    const RS_Color color = cbColor->getColor();

                    if (color.isByLayer()) {
                        penToolBar->setLayerColor(layerPen.getColor(), true);
                    }
                    else {
                        penToolBar->setColor(color);
                    }
                }
            }
        }
    }
}

/**
 * Fills pen editor by pen attributes from pen toolbar.
 */
void LC_PenPaletteWidget::fillPenEditorByPenToolBarPen() {
    const QG_PenToolBar* penToolBar = QC_ApplicationWindow::getAppWindow()->getPenToolBar();
    if (penToolBar != nullptr) {
        doFillPenEditorByPen(penToolBar->getPen());
    }
}

/**
 * Removes pen info item that is currently active (if any) from the model and underlying storage
 */
void LC_PenPaletteWidget::removeActivePenItem() {
    LC_PenItem* activePenItem = m_penPaletteModel->getActivePen();
    if (activePenItem != nullptr) {
        doRemovePenItem(activePenItem);
    }
}

/**
 * Do actual removal of specific pen item from the model and underlying storage
 * @param penItem pen to remove
 */
void LC_PenPaletteWidget::doRemovePenItem(LC_PenItem* penItem) {
    const QString penName = penItem->getName();
    // invoke confirmation dialog
    const int dialogResult = invokeItemRemovalDialog(penName);
    if (dialogResult == QMessageBox::Ok) {
        // remove in model
        m_penPaletteModel->removeItem(penItem);
        updateModel();
    }
}

/**
 * Removes several pen items
 * @param penItems items to remove
 */
void LC_PenPaletteWidget::doRemovePenItems(const QList<LC_PenItem*>& penItems) {
    // ask for confirmation
    const int dialogResult = invokeItemMultiRemovalDialog(penItems);
    if (dialogResult == QMessageBox::Ok) {
        // remove each item
        const int count = penItems.count();
        for (int i = 0; i < count; i++) {
            LC_PenItem* item = penItems.at(i);
            m_penPaletteModel->removeItem(item);
        }
        updateModel();
    }
}

/**
 * Removes pen item that is currently selected in the table
 */
void LC_PenPaletteWidget::removeSelectedPenItem() {
    LC_PenItem* item = getSelectedPenItem();
    if (item != nullptr) {
        doRemovePenItem(item);
    }
}

/**
 * Removes pen items that are currently selected in the table
 */
void LC_PenPaletteWidget::removeSelectedPenItems() {
    const QList<LC_PenItem*> items = getSelectedPenItems();
    if (!items.isEmpty()) {
        doRemovePenItems(items);
    }
}

/**
 * Perform editing of selected pen item - just make the pen active and
 * fills pen editor by attributes of selected pen item
 */
void LC_PenPaletteWidget::editSelectedPenItem() {
    LC_PenItem* item = getSelectedPenItem();
    if (item != nullptr) {
        m_penPaletteModel->setActivePen(item);
        fillPenEditorByPenItem(item);
    }
}

/**
 * Applies attributes from selected pen item in the pens table to pen toolbar.
 * Only attributes that are not with 'unchanged' value are applied.
 */
void LC_PenPaletteWidget::applySelectedPenItemToPenToolBar() {
    LC_PenItem* item = getSelectedPenItem();
    if (item != nullptr) {
        QG_PenToolBar* penToolBar = QC_ApplicationWindow::getAppWindow()->getPenToolBar();

        if (penToolBar != nullptr) {
            if (m_layerList != nullptr) {
                // retrieve active layer
                const RS_Layer* layer = m_layerList->getActive();
                if (layer != nullptr) {
                    const RS_Pen layerPen = layer->getPen();

                    // handle line type
                    const RS2::LineType lineType = item->getLineType();
                    if (lineType != RS2::LineType::LineTypeUnchanged) {
                        // not unchanged
                        if (lineType == RS2::LineType::LineByLayer) {
                            // apply attributes from layer if it is by layer
                            penToolBar->setLayerLineType(layerPen, true);
                        }
                        else {
                            // apply attribute from pen
                            penToolBar->setLineType(lineType);
                        }
                    }

                    // handle line width
                    const RS2::LineWidth width = item->getLineWidth();
                    if (width != RS2::LineWidth::WidthUnchanged) {
                        if (width == RS2::LineWidth::WidthByLayer) {
                            // by layer, we rely on layer' attributes
                            penToolBar->setLayerWidth(layerPen.getWidth(), true);
                        }
                        else {
                            // set width from editor
                            penToolBar->setWidth(width);
                        }
                    }

                    // handle color
                    const RS_Color color = item->getColor();
                    if (!LC_PenInfoRegistry::isUnchangedColor(color)) {
                        if (color.isByLayer()) {
                            // for color by layer we pick actual color from active layer
                            penToolBar->setLayerColor(layerPen.getColor(), true);
                        }
                        else {
                            // set color from editor
                            penToolBar->setColor(color);
                        }
                    }
                }
            }
        }
    }
}

/**
 * Here we apply attributes of selected pen item in pens table to current active layer.
 */
void LC_PenPaletteWidget::applySelectedPenItemToActiveLayer() {
    LC_PenItem* selectedPenItem = getSelectedPenItem();
    if (selectedPenItem != nullptr) {
        if (m_layerList != nullptr && m_graphicView != nullptr) {
            RS_Layer* layer = m_layerList->getActive();
            if (layer != nullptr) {
                RS_Pen layerPen = layer->getPen();

                const RS_Pen penCopy = createPenByPenItem(layerPen, selectedPenItem);

                layer->setPen(penCopy);
                RS_Graphic* graphic = m_graphicView->getGraphic(true);
                graphic->activateLayer(layer, true);
            }
        }
        redrawDrawing();
    }
}

/**
 * Utility method that returns pen item that is currently selected in pens table.
 * Selected pen may differ from active pen. Method is used by operations that
 * expect existence of only one selected item.
 * @return selected pen item or null if none
 */
LC_PenItem* LC_PenPaletteWidget::getSelectedPenItem() const {
    LC_PenItem* selectedPenItem = nullptr;
    const QModelIndex selectedIndex = getSelectedItemIndex();
    if (selectedIndex.isValid()) {
        selectedPenItem = m_penPaletteModel->getItemForIndex(selectedIndex);
    }
    return selectedPenItem;
}

/**
 * Returns list of pen items selected in pens table
 * @return list of selected items (empty list if none)
 */
QList<LC_PenItem*> LC_PenPaletteWidget::getSelectedPenItems() const {
    QList<LC_PenItem*> result;
    const QModelIndexList selectedIndexes = tableView->selectionModel()->selectedRows();
    const int count = selectedIndexes.size();
    for (int i = 0; i < count; i++) {
        QModelIndex index = selectedIndexes.at(i);
        LC_PenItem* selectedPenItem = m_penPaletteModel->getItemForIndex(index);
        if (selectedPenItem != nullptr) {
            result << selectedPenItem;
        }
    }
    return result;
}

/**
 * Utility method that returns only one selected pen item
 * @return selected item (or null if no selection or more than one item is selected)
 */
QModelIndex LC_PenPaletteWidget::getSelectedItemIndex() const {
    QModelIndex result;
    const QModelIndexList selectedIndexes = tableView->selectionModel()->selectedRows();
    if (selectedIndexes.size() == 1) {
        // only one selected item is expected
        result = selectedIndexes.at(0);
    }
    return result;
}

/**
 * Fills fiels of pen' editor by attributes of pen for active layer
 */
void LC_PenPaletteWidget::fillPenEditorByActiveLayer() {
    if (m_layerList != nullptr) {
        const RS_Layer* layer = m_layerList->getActive();
        if (layer != nullptr) {
            const RS_Pen pen = layer->getPen();
            doFillPenEditorByPen(pen);
        }
    }
}

/**
 * Creates real RS_Pen by attributes in editor pen.
 * For original pen passed, a copy of it created and all attributes of pen from pen editor (except "unchanged" values) are applied to pen's copy.
 * @param originalPen original pen to which attributes from pen editor will be applied
 * @return copy of original pen with applied pen attributes from editor
 */
RS_Pen LC_PenPaletteWidget::createPenByEditor(const RS_Pen& originalPen) const {
    auto penCopy = RS_Pen(originalPen);

    // apply linetype
    const int lineTypeIndex = cbType->currentIndex();
    if (lineTypeIndex > 0) {
        // not unchanged
        const RS2::LineType lineType = cbType->getLineType();
        penCopy.setLineType(lineType);
    }

    // apply line width
    const int widthIndex = cbWidth->currentIndex();
    if (widthIndex > 0) {
        // not unchanged
        const RS2::LineWidth width = cbWidth->getWidth();
        penCopy.setWidth(width);
    }

    // apply color
    const int colorIndex = cbColor->currentIndex();
    if (colorIndex > 0) {
        const RS_Color color = cbColor->getColor();
        penCopy.setColor(color);
    }

    return penCopy;
}

/**
 * Creates real RS_Pen by pen attributes stored in provided item.
 * For original pen passed, a copy of it created and all attributes of pen from pen editor (except "unchanged" values) are applied to pen's copy.
 *
 * @param originalPen original pen to which attributes will be applied
 * @param item pen item that holds pen attributes
 * @return copy of original pen with applied pen attributes
 */
RS_Pen LC_PenPaletteWidget::createPenByPenItem(RS_Pen& originalPen, LC_PenItem* item) {
    auto penCopy = RS_Pen(originalPen);

    // apply linetype
    const RS2::LineType lineType = item->getLineType();
    if (lineType != RS2::LineType::LineTypeUnchanged) {
        // not unchanged
        penCopy.setLineType(lineType);
    }

    // apply line width
    const RS2::LineWidth lineWidth = item->getLineWidth();
    if (lineWidth != RS2::LineWidth::WidthUnchanged) {
        penCopy.setWidth(lineWidth);
    }

    // apply color
    const RS_Color color = item->getColor();
    if (!LC_PenInfoRegistry::isUnchangedColor(color)) {
        penCopy.setColor(color);
    }
    return penCopy;
}

/**
 * Applies pen attributes that are in pen editor to active layer.
 */
void LC_PenPaletteWidget::applyEditorPenToActiveLayer() const {
    if (m_layerList != nullptr && m_graphicView != nullptr) {
        RS_Layer* layer = m_layerList->getActive();
        if (layer != nullptr) {
            // original pen of layer
            const RS_Pen layerPen = layer->getPen();

            // we create a copy of layer's pen with applied attributes from editor
            const RS_Pen penCopy = createPenByEditor(layerPen);

            // apply pen to the layer
            layer->setPen(penCopy);

            // activate layer again for refreshing layers view
            RS_Graphic* graphic = m_graphicView->getGraphic(true);
            graphic->activateLayer(layer, true);
        }
    }
    redrawDrawing();
}

/**
 * Handles changes in filtering section (text or mode flag).
 * Simpy stores the value of filtering mode in setting and updates table model accordingly
 */
void LC_PenPaletteWidget::filterMaskChanged() const {
    const QString mask = leFilterMask->text();
    const bool highlightMode = cbHighlightMode->isChecked();

    // storing filtering mode in persistent settings
    LC_PenPaletteOptions* options = m_penPaletteModel->getOptions();
    options->filterIsInHighlightMode = highlightMode;
    options->saveToSettings();

    // update model
    m_penPaletteModel->setFilteringRegexp(mask);
    updateModel();
}

/**
 * Updates table view and pens model
 */
void LC_PenPaletteWidget::updateModel() const {
    // complete rebuild of the model and update of UI
    const int yPos = tableView->verticalScrollBar()->value();
    tableView->verticalScrollBar()->setValue(yPos);
    m_penPaletteModel->update(false);
    tableView->viewport()->update();
}

/**
 * Fills pen editor by attributes of provided pen item
 * @param pen pen item with attributes
 */
void LC_PenPaletteWidget::fillPenEditorByPenItem(LC_PenItem* pen) {
    // set flag that we're in setup of editor to disable handling of data change signals from editor's controls
    m_inEditorControlsSetup = true;

    // setup editor
    const QString name = pen->getName();
    lePenName->setText(name);
    const RS_Color color = pen->getColor();
    const RS2::LineWidth width = pen->getLineWidth();
    const RS2::LineType lineType = pen->getLineType();
    doUpdatePenEditorByPenAttributes(color, width, lineType);

    // allow processing of data change signals from editor controls again
    m_inEditorControlsSetup = false;
}

/**
 *  Fill pen editor by attributes from given pen
 * @param pen pen with attributes
 */
void LC_PenPaletteWidget::doFillPenEditorByPen(const RS_Pen& pen) {
    lePenName->setText("");
    const RS_Color color = pen.getColor();
    const RS2::LineWidth width = pen.getWidth();
    const RS2::LineType sourceLineType = pen.getLineType();
    const auto* graphic = m_graphicView != nullptr ? m_graphicView->getGraphic(true) : nullptr;
    const bool redefinedLineType = pen.hasLineTypeName() && drawingRedefinesLineType(graphic, sourceLineType);
    // Leave the line type unchanged when a palette row cannot represent the pen.
    const RS2::LineType lineType = usesStockLineType(pen, redefinedLineType) ? sourceLineType : RS2::LineTypeUnchanged;
    doUpdatePenEditorByPenAttributes(color, width, lineType);
}

/**
 * Setup controls of pen editors by provided pen attributes
 * @param color color
 * @param width line width
 * @param lineType line type
 */
void LC_PenPaletteWidget::doUpdatePenEditorByPenAttributes(const RS_Color& color, const RS2::LineWidth width,
                                                           const RS2::LineType lineType) {
    // item with 0 index for all comboboxes in editor is used for "unchanged" value due to editor controls setup

    // setup color
    if (LC_PenInfoRegistry::isUnchangedColor(color)) {
        cbColor->setCurrentIndex(0); // 0 is for unchanged. Potentially that might be incorporated into colorbox...
    }
    else {
        cbColor->setColor(color);
    }

    // setup linetype
    if (RS2::WidthUnchanged == width) {
        cbWidth->setCurrentIndex(0); // 0 is for unchanged value
    }
    else {
        cbWidth->setWidth(width);
    }

    // setup line width
    if (lineType == RS2::LineTypeUnchanged) {
        cbType->setCurrentIndex(0); // 0 is for unchanged value
    }
    else {
        cbType->setLineType(lineType);
    }
    // focus on name editor
    lePenName->setFocus();

    // disable save button in editor until something will be changed
    markEditingPenChanged(false);
}

/**
 * Handles changes in pen editor controls and enable save button if needed
 * @param changed flag whether pen change occurred
 */
void LC_PenPaletteWidget::markEditingPenChanged(const bool changed) {
    m_editorChanged = changed;
    if (changed) {
        // first check that we're not invoked from editor setup
        if (!m_inEditorControlsSetup) {
            const QString penName = lePenName->text();
            if (!penName.isEmpty()) {
                tbEditSave->setEnabled(true);
            }
            // as user started the pen editing, remove active pen in table
            m_penPaletteModel->setActivePen(nullptr);
            tableView->update();
        }
    }
    else {
        tbEditSave->setEnabled(false);
    }
}

/**
 * Handlers for controls chane in pen' editor
 */
void LC_PenPaletteWidget::onPenEditorChanged() {
    markEditingPenChanged(true);
}

void LC_PenPaletteWidget::onPenEditorColorChanged([[maybe_unused]] int index) {
    markEditingPenChanged(true);
}

void LC_PenPaletteWidget::onPenEditorWidthChanged([[maybe_unused]] int index) {
    markEditingPenChanged(true);
}

void LC_PenPaletteWidget::onPenEditorLineTypeChanged([[maybe_unused]] int index) {
    markEditingPenChanged(true);
}

void LC_PenPaletteWidget::setGraphicView(RS_GraphicView* gv) {
    if (gv == nullptr) {
        setLayerList(nullptr);
        m_graphicView = nullptr;
    }
    else {
        m_graphicView = gv;
        RS_Graphic* graphic = gv->getGraphic();
        if (graphic != nullptr) {
            setLayerList(graphic->getLayerList());
        }
        else {
            setLayerList(nullptr);
        }
    }
}

void LC_PenPaletteWidget::persist() const {
    m_penPaletteData->saveItems();
}

/**
 * setter for layers list
 * @param ll
 */
void LC_PenPaletteWidget::setLayerList(RS_LayerList* ll) {
    m_layerList = ll;
}

/**
 * Escape releases focus.
 */
void LC_PenPaletteWidget::keyPressEvent(QKeyEvent* e) {
    switch (e->key()) {
        case Qt::Key_Escape: emit escape();
            break;

        default:
            QWidget::keyPressEvent(e);
            break;
    }
}

/**
 * Utility method that forces redraw of graphic view
 */
void LC_PenPaletteWidget::redrawDrawing() const {
    if (m_graphicView != nullptr) {
        m_graphicView->redraw(RS2::RedrawDrawing);
    }
}

/**
 * Confirmation dialog for single pen removal
 * @param penName name of pen to be removed
 * @return dialog execution result. If QMessageBox::Ok - remove confirmed
 */
int LC_PenPaletteWidget::invokeItemRemovalDialog(const QString& penName) {
    const QString title(QMessageBox::tr("Remove pen"));
    const QStringList text_lines = {
        QMessageBox::tr("Pen will be removed from palette, drawing entities will not be affected."),
        "",
        QMessageBox::tr("Are you sure you'd like to proceed?"),
    };
    QStringList detail_lines = {QMessageBox::tr("Pen for removal:"), "",};
    detail_lines << penName;

    QMessageBox msgBox(QMessageBox::Warning, title, text_lines.join("\n"), QMessageBox::Ok | QMessageBox::Cancel);
    msgBox.setDetailedText(detail_lines.join("\n"));

    const int result = msgBox.exec();
    return result;
}

/**
 * Displays confirmation dialog for several items removal
 * @param penItems list of pen names to remove
 * @return result of the dialog execution. If QMessageBox::Ok - remove confirmed
 */
int LC_PenPaletteWidget::invokeItemMultiRemovalDialog(const QList<LC_PenItem*>& penItems) {
    const QString title(QMessageBox::tr("Remove pens"));
    const QStringList text_lines = {
        QMessageBox::tr("Pens will be removed from palette, drawing entities will not be affected."),
        "",
        QMessageBox::tr("Are you sure you'd like to proceed?"),
    };
    QStringList detail_lines = {QMessageBox::tr("Pens for removal:"), "",};
    const int count = penItems.count();
    for (int i = 0; i < count; i++) {
        QString penName = penItems.at(i)->getName();
        detail_lines << penName;
    }

    QMessageBox msgBox(QMessageBox::Warning, title, text_lines.join("\n"), QMessageBox::Ok | QMessageBox::Cancel);
    msgBox.setDetailedText(detail_lines.join("\n"));

    const int result = msgBox.exec();
    return result;
}

/**
 * Displays dialog which is shown if there are no items to select by pen
 *
 * @param hasOnFrozenLayers flag that entities that match pen are present on frozen layers
 * @param hasOnLockedLayers flag that entities that match pen are present on locked layers
 */
void LC_PenPaletteWidget::showNoSelectionDialog(const bool hasOnFrozenLayers, const bool hasOnLockedLayers) const {
    const QString title(QMessageBox::tr("Select Entities "));
    const QStringList text_lines = {
        QMessageBox::tr("There are no entities that matches pen on visible layers."),
        (hasOnFrozenLayers) ? QMessageBox::tr("Such entities exist on frozen layers.\n") : "",
        (hasOnLockedLayers) ? QMessageBox::tr("Such entities exist on locked layers.\n") : "",
        QMessageBox::tr("Please use different pen attributes."),
    };
    QMessageBox msgBox(QMessageBox::Warning, title, text_lines.join("\n"), QMessageBox::Ok | QMessageBox::Cancel);
    msgBox.exec();
}

/**
 * Displays message box notifying the user that only one entity should be selected for picking pen attributes
 */
void LC_PenPaletteWidget::showEntitySelectionInfoDialog() {
    const QString title(QMessageBox::tr("Set pen by entity"));
    const QString text = QMessageBox::tr("Please select only one entity to pick pen setting.");
    QMessageBox msgBox(QMessageBox::Information, title, text, QMessageBox::Ok);
    msgBox.exec();
}

/**
 * Displays dialog if error occurred during saving pens data and prompt the user to change location of pens file
 * @return true if user would like to change location
 */
bool LC_PenPaletteWidget::invokeUnableToSavePenDataDialog() {
    const QString title(QMessageBox::tr("Saving Pens Data"));
    const QString text = QMessageBox::tr(
        "Unable to save pens data to specified pens file. Would you like to specify correct path to the file?");
    QMessageBox msgBox(QMessageBox::Information, title, text, QMessageBox::Yes | QMessageBox::No);
    const int dlgResult = msgBox.exec();
    const bool result = dlgResult == QMessageBox::Yes;
    return result;
}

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

#include "qg_dlgoptionsdrawing.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QFont>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QSet>
#include <QStandardItemModel>
#include <QStringList>
#include <QToolButton>
#include <QTreeWidget>
#include <algorithm>
#include <cfloat>
#include <utility>
#include <vector>

#include "lc_colornumbers.h"
#include "lc_defaults.h"
#include "lc_dimstyleitem.h"
#include "lc_dimstylepreviewgraphicview.h"
#include "lc_dimstylepreviewpanel.h"
#include "lc_dimstylesexporter.h"
#include "lc_dimstylestreemodel.h"
#include "lc_dimstyletovariablesmapper.h"
#include "lc_dlgdimstylemanager.h"
#include "lc_dlgexportlinetypes.h"
#include "lc_dlglinetypeeditor.h"
#include "lc_dlgloadlinetypes.h"
#include "lc_dlgnewcustomvariable.h"
#include "lc_dlgnewdimstyle.h"
#include "lc_filenameselectionservice.h"
#include "lc_inputtextdialog.h"
#include "lc_linfile.h"
#include "lc_linetypelist.h"
#include "lc_linetypenames.h"
#include "lc_tolerance.h"
#include "qc_applicationwindow.h"
#include "qg_linetypebox.h"
#include "rs_debug.h"
#include "rs_filterdxfrw.h"
#include "rs_font.h"
#include "rs_math.h"
#include "rs_settings.h"
#include "rs_units.h"
#include "rs_vector.h"

#define $ENABLE_LEGACY_DIMENSIONS_TAB // fixme - sand - temporary, remove later

/*
 *  Constructs a QG_DlgOptionsDrawing as a child of 'parent', with the
 *  name 'name' and widget flags set to 'f'.
 *
 *  The dialog will by default be modeless, unless you set 'modal' to
 *  true to construct a modal dialog.
 */

QG_DlgOptionsDrawing::QG_DlgOptionsDrawing(QWidget* parent)
    : LC_Dialog(parent, "OptionsDrawing"), m_listPrec1(std::make_unique<QStringList>()), m_paperScene{new QGraphicsScene(parent)},
      m_spacing{std::make_unique<RS_Vector>()} {
    setupUi(this);

    connect(tabWidget, &QTabWidget::currentChanged, this, &QG_DlgOptionsDrawing::onTabCurrentChanged);

    connectPaperTab();
    connectUnitTab();
    connectGridTab();

#ifdef ENABLE_LEGACY_DIMENSIONS_TAB
    _to_remove_ConnectLegacyDimsTab();
#else
    tabWidget->removeTab(3);
#endif

    connectPointsTab();
    connectUserVarsTab();

    const bool autoRaise = LC_GET_ONE_BOOL("Widgets", "DockWidgetsFlatIcons", true);
    tbNew->setAutoRaise(autoRaise);
    tbRemove->setAutoRaise(autoRaise);
    tbEdit->setAutoRaise(autoRaise);
    tbRename->setAutoRaise(autoRaise);
    tbExport->setAutoRaise(autoRaise);
    tbLoad->setAutoRaise(autoRaise);
    connect(tbNew, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::newLineType);
    connect(tbRemove, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::removeCurrentLineType);
    connect(tbEdit, &QToolButton::clicked, this, [this] { editLineType(twLineTypes->currentItem()); });
    connect(tbRename, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::renameCurrentLineType);
    connect(tbExport, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::exportLineTypes);
    connect(tbLoad, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::loadLineTypesFromFile);
    connect(twLineTypes, &QTreeWidget::currentItemChanged, this,
            &QG_DlgOptionsDrawing::updateEditEnabled);
    connect(twLineTypes, &QTreeWidget::itemDoubleClicked, this, &QG_DlgOptionsDrawing::editLineType);
    tbNew->setEnabled(false);
    tbLoad->setEnabled(false);
    updateEditEnabled();
    updateExportEnabled();

    tabWidget->setCurrentIndex(0);
    init();
}

void QG_DlgOptionsDrawing::onTabCurrentChanged(const int index) const {
    if (index == 3) {
        // dimensions tab
        if (m_previewView != nullptr) {
            m_previewView->zoomAuto();
        }
    }
}

void QG_DlgOptionsDrawing::connectPointsTab() {
    connect(rbRelSize, &QRadioButton::toggled, this, &QG_DlgOptionsDrawing::onRelSizeToggled);
}

void QG_DlgOptionsDrawing::connectUserVarsTab() {
    connect(pbCustomVarAdd, &QPushButton::clicked, this, &QG_DlgOptionsDrawing::onCustomVariableAdd);
    connect(pbCustomVarDelete, &QPushButton::clicked, this, &QG_DlgOptionsDrawing::onCustomVariableDelete);
}

void QG_DlgOptionsDrawing::_to_remove_ConnectLegacyDimsTab() {
    connect(cbDimLUnit, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updateDimLengthPrecision);
    connect(cbDimAUnit, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updateDimAnglePrecision);
    connect(cbDimFxLon, &QCheckBox::toggled, this, &QG_DlgOptionsDrawing::onDimFxLonToggled);
}

/*
 *  Destroys the object and frees any allocated resources
 */
QG_DlgOptionsDrawing::~QG_DlgOptionsDrawing() {
    // no need to delete child widgets, Qt does it all for us
    /*
        // fixme - review and check what is affected by GridSpacingX, Y settings!!! it might be that they were used by previous grid drawing algorithm to set minimal grid spacing values!!!
        LC_GROUP_GUARD("Appearance");
        {
            LC_SET("IsometricGrid", rbIsometricGrid->isChecked() ? QString("1") : QString("0"));
            RS2::GridViewType chType(RS2::IsoTop);
            if (rbCrosshairLeft->isChecked()) {
                chType = RS2::IsoLeft;
            } else if (rbCrosshairTop->isChecked()) {
                chType = RS2::IsoTop;
            } else if (rbCrosshairRight->isChecked()) {
                chType = RS2::IsoRight;
            }
            LC_SET("CrosshairType", QString::number(static_cast<int>(chType)));
            if (spacing->valid) {
                LC_SET("GridSpacingX", spacing->x);
                LC_SET("GridSpacingY", spacing->y);
            }
        }
        */
}

void QG_DlgOptionsDrawing::connectPaperTab() {
    connect(cbPaperFormat, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updatePaperSize);
    connect(lePaperWidth, &QLineEdit::textChanged, this, &QG_DlgOptionsDrawing::updatePaperPreview);
    connect(lePaperHeight, &QLineEdit::textChanged, this, &QG_DlgOptionsDrawing::updatePaperPreview);
    connect(rbLandscape, &QRadioButton::toggled, this, &QG_DlgOptionsDrawing::onLandscapeToggled);
    connect(leMarginTop, &QLineEdit::textChanged, this, &QG_DlgOptionsDrawing::updatePaperPreview);
    connect(leMarginBottom, &QLineEdit::textChanged, this, &QG_DlgOptionsDrawing::updatePaperPreview);
    connect(leMarginRight, &QLineEdit::textChanged, this, &QG_DlgOptionsDrawing::updatePaperPreview);
    connect(leMarginLeft, &QLineEdit::textChanged, this, &QG_DlgOptionsDrawing::updatePaperPreview);
}

void QG_DlgOptionsDrawing::connectUnitTab() {
    connect(cbUnit, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updateUnitsPreview);
    // not only on a choice in the box: a length format can set the unit too
    connect(cbUnit, &QComboBox::currentIndexChanged, this, &QG_DlgOptionsDrawing::updatePaperUnit);
    connect(cbUnit, &QComboBox::currentIndexChanged, this, &QG_DlgOptionsDrawing::setupLineTypesTab);
    connect(cbLengthFormat, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updateLengthPrecision);
    connect(cbLengthFormat, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updateUnitsPreview);
    connect(cbLengthPrecision, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updateUnitsPreview);
    connect(cbAngleFormat, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updateAnglePrecision);
    connect(cbAngleFormat, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updateUnitsPreview);
    connect(cbAnglePrecision, QOverload<int>::of(&QComboBox::activated), this, &QG_DlgOptionsDrawing::updateUnitsPreview);
}

void QG_DlgOptionsDrawing::connectGridTab() {
    connect(rbIsoLeft, &QCheckBox::toggled, this, &QG_DlgOptionsDrawing::disableXSpacing);
    connect(rbIsoRight, &QCheckBox::toggled, this, &QG_DlgOptionsDrawing::disableXSpacing);
    connect(rbIsoTop, &QCheckBox::toggled, this, &QG_DlgOptionsDrawing::disableXSpacing);
    connect(rbOrthogonalGrid, &QCheckBox::toggled, this, &QG_DlgOptionsDrawing::enableXSpacing);
}

/*
 *  Sets the strings of the subwidgets using the current
 *  language.
 */
void QG_DlgOptionsDrawing::languageChange() {
    retranslateUi(this);
}

void QG_DlgOptionsDrawing::init() {
    m_graphic = nullptr;

    // precision list:
    for (int i = 0; i <= 8; i++) {
        *m_listPrec1 << QString("%1").arg(0.0, 0, 'f', i);
    }

    // Main drawing unit:
    for (int i = RS2::None; i < RS2::LastUnit; i++) {
        cbUnit->addItem(RS_Units::unitToString(static_cast<RS2::Unit>(i)));
    }

    fillLinearUnitsCombobox(cbLengthFormat);
    fillAngleUnitsCombobox(cbAngleFormat);
#ifdef ENABLE_LEGACY_DIMENSIONS_TAB
    fillLinearUnitsCombobox(cbDimLUnit); fillAngleUnitsCombobox(cbDimAUnit);
#endif

    // Paper format:
    for (RS2::PaperFormat i = RS2::FirstPaperFormat; RS2::NPageFormat > i; i = static_cast<RS2::PaperFormat>(i + 1)) {
        cbPaperFormat->addItem(RS_Units::paperFormatToString(i));
    }
    // Paper preview:
    gvPaperPreview->setScene(m_paperScene);
    gvPaperPreview->setBackgroundBrush(this->palette().color(QPalette::Window));
#ifdef ENABLE_LEGACY_DIMENSIONS_TAB
    cbDimTxSty->init();
#endif
}

#define TO_MM(v) RS_Units::convert(v, RS2::Millimeter, unit)

void QG_DlgOptionsDrawing::prepareDimStyleItems(QList<LC_DimStyleItem*>& items) const {
    const QString defaultDimStyleName = m_graphic->getDefaultDimStyleName();
    const LC_DimStyle* styleThatIsDefault = m_graphic->getDimStyleByName(defaultDimStyleName);
    QMap<QString, int> usages;
    const auto dimStylesList = m_graphic->getDimStyleList();
    const auto dimStyles = dimStylesList->getStylesList();
    collectStylesUsage(usages);

    for (const auto dimStyle : *dimStyles) {
        LC_DimStyle* ds = dimStyle->getCopy();
        const int usageCount = usages.value(dimStyle->getName(), 0);
        const auto item = new LC_DimStyleItem(ds, usageCount, styleThatIsDefault == dimStyle);
        items << item;
    }
}

void QG_DlgOptionsDrawing::setupDimStylesTab() {
    m_previewView = LC_DimStylePreviewGraphicView::init(this, m_graphic, RS2::EntityUnknown);

    auto* layout = new QVBoxLayout(gbDimStylesPreview);
    layout->setContentsMargins(0, 0, 0, 0);

    gbDimStylesPreview->setLayout(layout);
    layout->addWidget(m_previewView);

    const auto previewToolbar = new LC_DimStylePreviewPanel(gbDimStylesPreview);
    previewToolbar->setGraphicView(m_previewView);

    layout->addWidget(previewToolbar);
    layout->addWidget(m_previewView, 10);

    QList<LC_DimStyleItem*> items;
    prepareDimStyleItems(items);

    auto* model = new LC_DimStyleTreeModel(this, items, true);
    lvDimStyles->setModel(model);

    updateActiveStyleLabel(model);

    expandStylesTree();

    connect(tbDimNew, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::onDimStyleNew);
    connect(tbDimEdit, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::onDimStyleEdit);
    connect(tbDimRename, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::onDimStyleRename);
    connect(tbDimRemove, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::onDimStyleRemove);
    connect(tbDimExport, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::onDimStyleExport);
    connect(tbDimImport, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::onDimStyleImport);
    connect(tbDimDefault, &QToolButton::clicked, this, &QG_DlgOptionsDrawing::onDimStyleSetDefault);

    const bool autoRaiseButtons = LC_GET_ONE_BOOL("Widgets", "DockWidgetsFlatIcons", true);
    tbDimNew->setAutoRaise(autoRaiseButtons);
    tbDimEdit->setAutoRaise(autoRaiseButtons);
    tbDimRename->setAutoRaise(autoRaiseButtons);
    tbDimRemove->setAutoRaise(autoRaiseButtons);
    tbDimExport->setAutoRaise(autoRaiseButtons);
    tbDimImport->setAutoRaise(autoRaiseButtons);
    tbDimDefault->setAutoRaise(autoRaiseButtons);

    lvDimStyles->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(lvDimStyles->selectionModel(), &QItemSelectionModel::currentChanged, this, &QG_DlgOptionsDrawing::onDimCurrentChanged);

    const QModelIndex indexOfSelected = model->index(0, 0, QModelIndex());
    lvDimStyles->setCurrentIndex(indexOfSelected);

    connect(lvDimStyles, &QListView::customContextMenuRequested, this, &QG_DlgOptionsDrawing::onDimStylesListMenuRequested);
    connect(lvDimStyles, &QListView::doubleClicked, this, &QG_DlgOptionsDrawing::onDimStyleDoubleClick);

    // fixme - sand - hide for now, so far all blocks are created by default. Later, only requried blocks may be included
    // yet this is also related to unused elements purging, so rework this later.

    dbDimEmbeddArrowBlocks->setVisible(false);
}

void QG_DlgOptionsDrawing::collectStylesUsage(QMap<QString, int>& map) const {
    for (RS_Entity* e : m_graphic->getEntityList()) {
        auto entityType = e->rtti();
        if (e->isDeleted()) {
            continue;
        }

        QString styleName;
        if (RS2::isDimensionalEntity(entityType)) {
            auto* dim = dynamic_cast<RS_Dimension*>(e);
            if (dim == nullptr) {
                continue;
            }
            styleName = dim->getStyle();
        }
        else if (entityType == RS2::EntityTolerance) {
            auto* tolerance = dynamic_cast<LC_Tolerance*>(e);
            if (tolerance == nullptr) {
                continue;
            }
            styleName = tolerance->getData().dimStyleName;
        }
        else {
            continue;
        }

        auto dimStyleForNameAndType = m_graphic->getDimStyleByName(styleName, entityType);
        if (dimStyleForNameAndType != nullptr) {
            QString resolvedStyleName = dimStyleForNameAndType->getName();
            int value = map.value(resolvedStyleName, 0);
            value++;
            map[resolvedStyleName] = value;
        }
        else {
            // weird case - style is referenced in entity, but is not present in dim styles... looks like DXF error
        }
    }
}

void QG_DlgOptionsDrawing::setupMetaTab() const {
    const QString title = m_graphic->getVariableString("$TITLE", "");
    const QString subject = m_graphic->getVariableString("$SUBJECT", "");
    const QString author = m_graphic->getVariableString("$AUTHOR", "");
    const QString keywords = m_graphic->getVariableString("$KEYWORDS", "");
    const QString comments = m_graphic->getVariableString("$COMMENTS", "");

    leMetaTitle->setText(title);
    leMetaSubject->setText(subject);
    leMetaAuthor->setText(author);
    leMetaKeywords->setText(keywords);
    leMetaComments->setText(comments);
}

void QG_DlgOptionsDrawing::setupUserREditor(QLineEdit* edit, const QString& key) const {
    const double rval = m_graphic->getVariableDouble(key, 0.0);
    const QString val = QString::number(rval, 'g', 12);
    edit->setText(val);
}

void QG_DlgOptionsDrawing::setupUserTab() const {
    sbUserI1->setValue(m_graphic->getVariableInt("$USERI1", 0));
    sbUserI2->setValue(m_graphic->getVariableInt("$USERI2", 0));
    sbUserI3->setValue(m_graphic->getVariableInt("$USERI3", 0));
    sbUserI4->setValue(m_graphic->getVariableInt("$USERI4", 0));
    sbUserI5->setValue(m_graphic->getVariableInt("$USERI5", 0));

    setupUserREditor(leUserR1, "$USERR1");
    setupUserREditor(leUserR2, "$USERR2");
    setupUserREditor(leUserR3, "$USERR3");
    setupUserREditor(leUserR4, "$USERR4");
    setupUserREditor(leUserR5, "$USERR5");

    twCustomVars->setColumnCount(2);
    twCustomVars->setHorizontalHeaderLabels({tr("Name"), tr("Value")});

    const auto customVars = m_graphic->getCustomProperties();
    int row = 0;
    QHashIterator<QString, RS_Variable> it(customVars);
    while (it.hasNext()) {
        it.next();
        QString key = it.key();
        QString value = it.value().getString();
        twCustomVars->insertRow(row);
        const auto keyItem = new QTableWidgetItem(key);
        keyItem->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        twCustomVars->setItem(row, 0, keyItem);
        twCustomVars->setItem(row, 1, new QTableWidgetItem(value));
        row++;
    }
    if (row == 0) {
        pbCustomVarDelete->setEnabled(false);
    }
    // twCustomVars->resizeColumnsToContents();
    twCustomVars->horizontalHeader()->setStretchLastSection(true);
    twCustomVars->setSelectionBehavior(QAbstractItemView::SelectRows);
    twCustomVars->setSelectionMode(QAbstractItemView::SelectionMode::SingleSelection);
    twCustomVars->setSortingEnabled(true);
    twCustomVars->verticalHeader()->hide();
}

void QG_DlgOptionsDrawing::onCustomVariableAdd([[maybe_unused]] bool checked) {
    LC_DlgNewCustomVariable dlg(this);
    QStringList propertyNames;
    int rowCount = twCustomVars->rowCount();
    for (int row = 0; row < rowCount; row++) {
        QString propertyName = twCustomVars->item(row, 0)->text();
        propertyNames.push_back(propertyName);
    }
    dlg.setPropertyNames(&propertyNames);
    if (dlg.exec() == Accepted) {
        const QString propertyName = dlg.getPropertyName();
        const QString propertyValue = dlg.getPropertyValue();
        rowCount = twCustomVars->rowCount();
        twCustomVars->insertRow(rowCount);
        twCustomVars->setItem(rowCount, 0, new QTableWidgetItem(propertyName));
        twCustomVars->setItem(rowCount, 1, new QTableWidgetItem(propertyValue));
        pbCustomVarDelete->setEnabled(true);
    }
    // twCustomVars->resizeColumnsToContents();
    // twCustomVars->horizontalHeader()->setStretchLastSection(true);
    // twCustomVars->horizontalHeader()->setSectionR    esizeMode(QHeaderView::Stretch);
    twCustomVars->update();
}

void QG_DlgOptionsDrawing::onCustomVariableDelete([[maybe_unused]] bool checked) {
    const int row = twCustomVars->currentRow();
    if (row >= 0) {
        const QString propertyName = twCustomVars->item(row, 0)->text();
        const int response = QMessageBox::warning(this, tr("Delete Custom Property"),
                                                  tr("Are you sure you'd like to delete property [%1]?").arg(propertyName),
                                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

        if (response != QMessageBox::Yes) {
            return;
        }
        twCustomVars->removeRow(row);
    }
    if (twCustomVars->rowCount() == 0) {
        pbCustomVarDelete->setEnabled(false);
    }
}

void QG_DlgOptionsDrawing::onDimStyleDoubleClick() {
    onDimStyleEdit(false);
}

void QG_DlgOptionsDrawing::reject() {
    if (m_hasImportantModificationsToAskOnCancel || hasPendingLineTypes()) {
        const int response = QMessageBox::warning(this, tr("Drawing Options"),
                                                  tr(
                                                      "Settings were changed. Are you sure you'd like to skip saving changes (so they will not be saved)?"),
                                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No);

        if (response != QMessageBox::Yes) {
            return;
        }
    }
    m_pendingLineTypes.clear();
    m_pendingRemovals.clear();
    m_pendingRenames.clear();
    m_pendingNewKeys.clear();
    LC_Dialog::reject();
}

LC_DimStyleTreeModel* QG_DlgOptionsDrawing::getDimStylesModel() const {
    return static_cast<LC_DimStyleTreeModel*>(lvDimStyles->model());
}

void QG_DlgOptionsDrawing::onDimStylesListMenuRequested(const QPoint& pos) {
    auto* contextMenu = new QMenu(this);
    // auto* caption = new QLabel(tr("Dim Styles Menu"), this);
    /*QPalette palette;
    palette.setColor(caption->backgroundRole(), RS_Color(0, 0, 0));
    palette.setColor(caption->foregroundRole(), RS_Color(255, 255, 255));
    caption->setPalette(palette);
    caption->setAlignment(Qt::AlignCenter);*/

    const QModelIndex index = lvDimStyles->indexAt(pos);
    using ActionMemberFunc = void (QG_DlgOptionsDrawing::*)(bool);
    const auto addActionFunc = [this, &contextMenu](const QString& iconName, const QString& name, ActionMemberFunc func) {
        contextMenu->addAction(QIcon(":/icons/" + iconName + ".lci"), name, this, func);
    };

    if (index.isValid()) {
        const auto* model = getDimStylesModel();
        const LC_DimStyleItem* item = model->getItemForIndex(index);
        if (!item->isActive() && item->isBaseStyle()) {
            addActionFunc("dim_default", tr("&Set as Active"), &QG_DlgOptionsDrawing::onDimStyleSetDefault);
        }

        addActionFunc("add", tr("&Create Style"), &QG_DlgOptionsDrawing::onDimStyleNew);
        contextMenu->addSeparator();
        addActionFunc("attributes", tr("&Edit Style"), &QG_DlgOptionsDrawing::onDimStyleEdit);

        if (item->isNotUsedInDrawing()) {
            if (item->isBaseStyle()) {
                addActionFunc("rename_active_block", tr("&Rename Style"), &QG_DlgOptionsDrawing::onDimStyleRename);
            }
            addActionFunc("remove", tr("&Delete Style"), &QG_DlgOptionsDrawing::onDimStyleRemove);
        }

        contextMenu->addSeparator();
        addActionFunc("export", tr("E&xport Styles"), &QG_DlgOptionsDrawing::onDimStyleExport);
        addActionFunc("import", tr("&Import Styles"), &QG_DlgOptionsDrawing::onDimStyleImport);
    }
    else {
        addActionFunc("add", tr("&Create Style"), &QG_DlgOptionsDrawing::onDimStyleNew);
        addActionFunc("import", tr("&Import Styles"), &QG_DlgOptionsDrawing::onDimStyleImport);
    }
    contextMenu->exec(QCursor::pos());
    delete contextMenu;
}

QString QG_DlgOptionsDrawing::askForUniqueDimStyleName(const QString& caption, const QString& prompt, const QString& defaultText) {
    bool ok = false;
    bool styleNameNotUnique = false;
    QString styleName = "";
    QString value = defaultText;
    const auto* model = getDimStylesModel();
    int i = 1;
    do {
        styleName = LC_InputTextDialog::getText(this, caption, prompt, {}, true, value, &ok);
        styleName = styleName.trimmed();
        if (ok) {
            const auto foundStyle = model->findByName(styleName);
            styleNameNotUnique = foundStyle != nullptr;
            if (styleNameNotUnique) {
                value = styleName + "_" + QString::number(i);
                i++;
            }
        }
        else {
            return "";
        }
    }
    while (styleNameNotUnique);
    return styleName;
}

void QG_DlgOptionsDrawing::onDimStyleNew([[maybe_unused]] bool checked) {
    const QModelIndex selectedItemIndex = getSelectedDimStyleIndex();
    auto* model = getDimStylesModel();
    const LC_DimStyleItem* defaultItem = nullptr;
    if (selectedItemIndex.isValid()) {
        defaultItem = model->getItemForIndex(selectedItemIndex);
    }
    else {
        defaultItem = model->getActiveStyleItem();
        if (defaultItem == nullptr) {
            defaultItem = model->getStandardItem();
        }
    }

    LC_DlgNewDimStyle dlgNewDimStyle(this);
    QList<LC_DimStyleItem*> styleItems;
    model->collectAllStyleItems(styleItems);
    dlgNewDimStyle.setup(defaultItem, styleItems);
    if (dlgNewDimStyle.exec() == Accepted) {
        QString newStyleName = "";
        newStyleName = dlgNewDimStyle.getStyleName();
        const auto styleItemBaseOn = dlgNewDimStyle.getBaseDimStyle();
        const RS2::EntityType newDimType = dlgNewDimStyle.getDimensionType();

        doCreateDimStyle(newStyleName, model, styleItemBaseOn, newDimType);
    }
}

void QG_DlgOptionsDrawing::expandStylesTree() const {
    lvDimStyles->expandAll();
    lvDimStyles->setItemsExpandable(false);
}

void QG_DlgOptionsDrawing::doCreateDimStyle(const QString& newStyleName, LC_DimStyleTreeModel* model,
                                            const LC_DimStyleItem* styleItemBasedOn, const RS2::EntityType newDimType) {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto originalStyle = styleItemBasedOn->dimStyle();

    // prepare copy used during editing
    LC_DimStyle* styleCopyToEdit = originalStyle->getCopy();
    styleCopyToEdit->setName(newStyleName);
    styleCopyToEdit->setFromVars(false);
    styleCopyToEdit->resetFlags(true);

    LC_DlgDimStyleManager dimStyleManager(this, styleCopyToEdit, m_graphic, newDimType);

    // add relevant styles to the dialog
    QList<LC_DimStyleItem*> itemsMatchedStyle;
    model->collectAllItemsForStyle(styleCopyToEdit, &itemsMatchedStyle);
    for (const auto dsi : std::as_const(itemsMatchedStyle)) {
        const auto styleToAdd = dsi->dimStyle();
        if (styleToAdd->getName() != newStyleName) {
            dimStyleManager.addDimStyle(styleToAdd);
        }
    }

    dimStyleManager.setWindowTitle(tr("Style to Create - ") + LC_DimStyleItem::getDisplayDimStyleName(styleCopyToEdit));
    QApplication::restoreOverrideCursor();
    dimStyleManager.refreshPreview();

    if (dimStyleManager.exec() == QDialog::Accepted) {
        const auto item = new LC_DimStyleItem(styleCopyToEdit, 0, false);
        model->addItem(item);
        expandStylesTree();
        updateDimStylePreview(originalStyle, model);
        m_hasImportantModificationsToAskOnCancel = true;
    }
    else {
        delete styleCopyToEdit;
    }
}

void QG_DlgOptionsDrawing::onDimStyleEdit([[maybe_unused]] bool checked) {
    const QModelIndex selectedItemIndex = getSelectedDimStyleIndex();
    if (selectedItemIndex.isValid()) {
        const auto model = getDimStylesModel();
        const LC_DimStyleItem* itemToEdit = model->getItemForIndex(selectedItemIndex);

        const auto originalStyleToEdit = itemToEdit->dimStyle();

        const QString baseName = itemToEdit->baseName();
        const RS2::EntityType dimType = itemToEdit->forDimensionType();

        LC_DimStyle* styleCopyToEdit = originalStyleToEdit->getCopy();

        if (dimType != RS2::EntityUnknown) {
            // this is substyle for specific dim type
            const auto baseStyleItem = model->findByName(baseName);
            if (baseStyleItem != nullptr) {
                const LC_DimStyle* baseStyle = baseStyleItem->dimStyle();
                if (baseStyle != nullptr) {
                    styleCopyToEdit->mergeWith(baseStyle, LC_DimStyle::ModificationAware::UNSET, LC_DimStyle::ModificationAware::SET);
                }
            }
        }

        QApplication::setOverrideCursor(Qt::WaitCursor);
        LC_DlgDimStyleManager dimStyleManager(this, styleCopyToEdit, m_graphic, dimType);
        QList<LC_DimStyleItem*> itemsMatchedStyle;
        model->collectItemsForBaseStyleName(baseName, &itemsMatchedStyle);
        for (const auto dsi : std::as_const(itemsMatchedStyle)) {
            const auto styleToAdd = dsi->dimStyle();
            if (itemToEdit != dsi) {
                dimStyleManager.addDimStyle(styleToAdd);
            }
        }

        dimStyleManager.refreshPreview();
        dimStyleManager.setWindowTitle(tr("Dimension style editing - ") + LC_DimStyleItem::getDisplayDimStyleName(originalStyleToEdit));
        QApplication::restoreOverrideCursor();

        if (dimStyleManager.exec() == QDialog::Accepted) {
            styleCopyToEdit->copyTo(originalStyleToEdit);
            m_hasImportantModificationsToAskOnCancel = true;
            updateDimStylePreview(originalStyleToEdit, model);
        }
        delete styleCopyToEdit;
    }
}

QModelIndex QG_DlgOptionsDrawing::getSelectedDimStyleIndex() const {
    return lvDimStyles->selectionModel()->currentIndex();
}

void QG_DlgOptionsDrawing::onDimStyleRename([[maybe_unused]] bool checked) {
    const QModelIndex selectedItemIndex = getSelectedDimStyleIndex();
    if (selectedItemIndex.isValid()) {
        auto* model = getDimStylesModel();
        LC_DimStyleItem* item = model->getItemForIndex(selectedItemIndex);
        if (item->isBaseStyle() && item->isNotUsedInDrawing()) {
            const auto style = item->dimStyle();
            const QString originalStyleName = style->getName();
            const QString styleName = askForUniqueDimStyleName(tr("Rename Dimension Style"),
                                                               tr("Enter new unique name of dimension style (was \"%1\"):").arg(
                                                                   originalStyleName), originalStyleName);
            if (!styleName.isEmpty()) {
                item->setNewBaseName(styleName);
            }
            model->emitDataChanged();
            expandStylesTree();
            m_hasImportantModificationsToAskOnCancel = true;
        }
    }
}

void QG_DlgOptionsDrawing::onDimStyleRemove([[maybe_unused]] bool checked) {
    const QModelIndex selectedItemIndex = getSelectedDimStyleIndex();
    if (selectedItemIndex.isValid()) {
        auto* model = getDimStylesModel();
        LC_DimStyleItem* item = model->getItemForIndex(selectedItemIndex);
        const int itemsCount = model->itemsCount();
        if (itemsCount == 1) {
            QMessageBox msgBox(QMessageBox::Critical, tr("Removing Dimension Style"),
                               tr("Can't delete last dimension style. At least one should be present! "), QMessageBox::Ok);
            msgBox.exec();
            return;
        }

        if (item->usageCount() == 0) {
            const QString styleName = item->dimStyle()->getName();
            bool allowRemoval = false;

            if (item->childCount() > 0) {
                const bool hasUsedChildren = item->hasUsedChildren();
                if (hasUsedChildren) {
                    QMessageBox msgBox(QMessageBox::Critical, tr("Removing Dimension Style"),
                                       tr(
                                           "Can't delete dimension style as it's children is used in drawing. Only unused style may be deleted."),
                                       QMessageBox::Ok);
                    msgBox.exec();
                    allowRemoval = false;
                }
                else {
                    QMessageBox msgBox(QMessageBox::Warning, tr("Removing Dimension Style"),
                                       tr("Are you sure you want to remove the dimension style \"%1\" together with child styles?").
                                       arg(styleName), QMessageBox::Yes | QMessageBox::No);
                    allowRemoval = msgBox.exec() == QMessageBox::Yes;
                }
            }
            else {
                QMessageBox msgBox(QMessageBox::Warning, tr("Removing Dimension Style"),
                                   tr("Are you sure you want to remove the dimension style \"%1\"?").arg(styleName),
                                   QMessageBox::Yes | QMessageBox::No);
                allowRemoval = msgBox.exec() == QMessageBox::Yes;
            }

            if (allowRemoval) {
                model->removeItem(item);
                expandStylesTree();
                m_hasImportantModificationsToAskOnCancel = true;
            }
        }
    }
}

void QG_DlgOptionsDrawing::onDimStyleExport([[maybe_unused]] bool checked) {
    LC_DimStylesExporter exporter;
    // here we export styles from the dialog, not from the document!!!
    const auto model = getDimStylesModel();
    QList<LC_DimStyleItem*> dimStyleItems;
    model->collectAllStyleItems(dimStyleItems);
    exporter.exportStyles(this, dimStyleItems, m_graphic->getFilename());
}

void QG_DlgOptionsDrawing::onDimStyleImport([[maybe_unused]] bool checked) {
    LC_DimStylesExporter exporter;
    QList<LC_DimStyle*> items;
    if (exporter.importStyles(this, items)) {
        const auto model = getDimStylesModel();
        model->mergeWith(items);
        items.clear();
        const QModelIndex selectedItemIndex = getSelectedDimStyleIndex();
        const LC_DimStyleItem* itemToRefresh{nullptr};
        if (selectedItemIndex.isValid()) {
            itemToRefresh = model->getItemForIndex(selectedItemIndex);
        }
        else {
            itemToRefresh = model->getStandardItem();
        }
        m_hasImportantModificationsToAskOnCancel = true;
        updateDimStylePreview(itemToRefresh->dimStyle(), model);
    }
}

void QG_DlgOptionsDrawing::updateActiveStyleLabel(const LC_DimStyleTreeModel* model) const {
    const auto activeStyleItem = model->getActiveStyleItem();
    QString styleName = "";
    if (activeStyleItem != nullptr) {
        styleName = activeStyleItem->baseName();
    }
    lblActiveStyle->setText(styleName);
}

void QG_DlgOptionsDrawing::onDimStyleSetDefault([[maybe_unused]] bool checked) {
    const QModelIndex selectedItemIndex = getSelectedDimStyleIndex();
    if (selectedItemIndex.isValid()) {
        const auto model = getDimStylesModel();
        model->setActiveStyleItem(selectedItemIndex);
        expandStylesTree();
        updateActiveStyleLabel(model);
    }
}

void QG_DlgOptionsDrawing::updateActionButtons(const LC_DimStyleItem* item) const {
    const auto model = getDimStylesModel();
    const int itemsCount = model->itemsCount();
    tbDimDefault->setEnabled(!item->isActive() && item->isBaseStyle());
    const bool notUsed = item->isNotUsedInDrawing();
    tbDimRemove->setEnabled(itemsCount > 1 && notUsed);
    // fixme - sand - dims - should we allow renaming if there are usages?
    tbDimRename->setEnabled(item->isBaseStyle() && notUsed);
}

void QG_DlgOptionsDrawing::onDimCurrentChanged(const QModelIndex& current, [[maybe_unused]] const QModelIndex& previous) {
    if (current.isValid()) {
        const auto model = getDimStylesModel();
        const LC_DimStyleItem* item = model->getItemForIndex(current);
        updateActionButtons(item);
        updateDimStylePreview(item->dimStyle(), model);
    }
}

void QG_DlgOptionsDrawing::updateDimStylePreview(LC_DimStyle* dimStyle, LC_DimStyleTreeModel* model) const {
    m_previewView->setDimStyle(dimStyle);
    QList<LC_DimStyleItem*> itemsMatchedStyle;
    model->collectAllItemsForStyle(dimStyle, &itemsMatchedStyle);
    const QString dimStyleName = dimStyle->getName();
    for (const auto dsi : std::as_const(itemsMatchedStyle)) {
        const auto styleToAdd = dsi->dimStyle();
        if (styleToAdd->getName() != dimStyleName) {
            m_previewView->addDimStyle(styleToAdd);
        }
    }
    m_previewView->updateDims();
    m_previewView->refresh();
}

void QG_DlgOptionsDrawing::setupPointsTab() const {
    // Points drawing style:
    const int pdmode = m_graphic->getVariableInt("$PDMODE", LC_DEFAULTS_PDMode);
    const double pdsize = m_graphic->getVariableDouble("$PDSIZE", LC_DEFAULTS_PDSize);

    // Set button checked for the currently selected point style
    switch (pdmode) {
        case DXF_FORMAT_PDMode_CentreDot: default:
            bDot->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_CentreBlank:
            bBlank->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_CentrePlus:
            bPlus->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_CentreCross:
            bCross->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_CentreTick:
            bTick->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentreDot):
            bDotCircle->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentreBlank):
            bBlankCircle->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentrePlus):
            bPlusCircle->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentreCross):
            bCrossCircle->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentreTick):
            bTickCircle->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentreDot):
            bDotSquare->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentreBlank):
            bBlankSquare->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentrePlus):
            bPlusSquare->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentreCross):
            bCrossSquare->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentreTick):
            bTickSquare->setChecked(true);
            break;

        case DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentreDot):
            bDotCircleSquare->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentreBlank):
            bBlankCircleSquare->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentrePlus):
            bPlusCircleSquare->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentreCross):
            bCrossCircleSquare->setChecked(true);
            break;
        case DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentreTick):
            bTickCircleSquare->setChecked(true);
            break;
    }

    // Fill points display size value string, and set button checked for screen-size
    // relative vs. absolute drawing units radio buttons. Negative pdsize => value
    // gives points size as percent of screen size; positive pdsize => value gives
    // points size in absolute drawing units; pdsize == 0 implies points size to be
    // 5% relative to screen size.
    if (pdsize <= 0.0) {
        rbRelSize->setChecked(true);
    }
    else {
        rbAbsSize->setChecked(true);
    }
    lePointSize->setText(QString::number(pdsize >= 0.0 ? pdsize : -pdsize));

    // Set the appropriate text for the display size value label
    updateLPtSzUnits();
}

void QG_DlgOptionsDrawing::setupSplinesTab() const {
    // spline line segments per patch:
    const int splinesegs = m_graphic->getVariableInt("$SPLINESEGS", 8);
    //RLZ    cbSplineSegs->setCurrentText(QString("%1").arg(splinesegs));
    cbSplineSegs->setEditText(QString("%1").arg(splinesegs));

    RS_DEBUG->print("QG_DlgOptionsDrawing::setGraphic: splinesegs is: %d", splinesegs);
    const int lineCaps = m_graphic->getGraphicVariableInt("$ENDCAPS", 1);
    cbLineCap->setCurrentIndex(lineCaps);

    const int joinStyle = m_graphic->getGraphicVariableInt("$JOINSTYLE", 1);
    cbLineJoin->setCurrentIndex(joinStyle);
}

void QG_DlgOptionsDrawing::setupGridTab() const {
    // Grid:
    cbGridOn->setChecked(m_graphic->isGridOn());
    const bool isometricGrid = m_graphic->isIsometricGrid();
    if (isometricGrid) {
        rbOrthogonalGrid->setChecked(false);
        const RS2::IsoGridViewType chType = m_graphic->getIsoView();
        switch (chType) {
            case RS2::IsoLeft:
                rbIsoLeft->setChecked(true);
                break;
            case RS2::IsoTop:
                rbIsoTop->setChecked(true);
                break;
            case RS2::IsoRight:
                rbIsoRight->setChecked(true);
                break;
            default:
                break;
        }
    }
    else {
        rbOrthogonalGrid->setChecked(true);
    }

    *m_spacing = m_graphic->getUserGridSpacing();

    cbXSpacing->setEditText(QString("%1").arg(m_spacing->x));
    cbYSpacing->setEditText(QString("%1").arg(m_spacing->y));

    if (cbXSpacing->currentText() == "0") {
        cbXSpacing->setEditText(tr("auto"));
    }
    if (cbYSpacing->currentText() == "0") {
        cbYSpacing->setEditText(tr("auto"));
    }
    LC_GROUP("Appearance");
    {
        bool state = LC_GET_BOOL("ScaleGrid");
        lGridStateScaling->setText(state ? tr("ON") : tr("OFF"));

        state = LC_GET_BOOL("UnitlessGrid");
        lGridStateUnitless->setText(state ? tr("ON") : tr("OFF"));

        state = LC_GET_BOOL("GridDraw");
        lGridStateDrawGrid->setText(state ? tr("ON") : tr("OFF"));

        state = LC_GET_BOOL("metaGridDraw");
        lGridStateDrawMetaGrid->setText(state ? tr("ON") : tr("OFF"));
    }

    cbXSpacing->setEnabled(cbGridOn->isChecked() && rbOrthogonalGrid->isChecked());
    cbYSpacing->setEnabled(cbGridOn->isChecked());
}

void QG_DlgOptionsDrawing::setupPaperTab() {
    // paper format:
    bool landscape = false;
    const LC_PlotSettings* ps = m_graphic->getPlotSettings();
    const RS2::PaperFormat format = ps->getPaperFormat(&landscape);
    RS_DEBUG->print("QG_DlgOptionsDrawing::setGraphic: paper format is: %d", format);
    cbPaperFormat->setCurrentIndex(format);

    // paper orientation:
    rbLandscape->blockSignals(true);
    if (landscape) {
        rbLandscape->setChecked(true);
    }
    else {
        rbPortrait->setChecked(true);
    }
    rbLandscape->blockSignals(false);
    if (format == RS2::Custom) {
        const RS_Vector s = ps->getPaperSize();
        const auto widthStr = QString("%1").setNum(s.x, 'g', 5);
        const auto heightStr = QString("%1").setNum(s.y, 'g', 5);

        lePaperWidth->blockSignals(true);
        lePaperHeight->blockSignals(true);
        lePaperWidth->setText(widthStr);
        lePaperHeight->setText(heightStr);
        lePaperWidth->blockSignals(false);
        lePaperHeight->blockSignals(false);

        lePaperWidth->setEnabled(true);
        lePaperHeight->setEnabled(true);
    }
    else {
        lePaperWidth->setEnabled(false);
        lePaperHeight->setEnabled(false);
    }

    // Paper margins
    bool block = true;
    leMarginLeft->blockSignals(block);
    leMarginRight->blockSignals(block);
    leMarginTop->blockSignals(block);
    leMarginBottom->blockSignals(block);

    // PR 11 — pull margins from the active LayoutRecord when one is set
    // (DWG with paper-space layouts), otherwise fall back to the document
    // singleton via activeLayoutMargins() so DXF imports stay byte-identical.
    const auto activeMargins = m_graphic->activeLayoutMargins();
    const RS2::Unit graphicUnit = m_graphic->getUnit();
    leMarginLeft->setText(QString::number(
        RS_Units::convert(activeMargins[0], RS2::Millimeter, graphicUnit)));
    leMarginTop->setText(QString::number(
        RS_Units::convert(activeMargins[1], RS2::Millimeter, graphicUnit)));
    leMarginRight->setText(QString::number(
        RS_Units::convert(activeMargins[2], RS2::Millimeter, graphicUnit)));
    leMarginBottom->setText(QString::number(
        RS_Units::convert(activeMargins[3], RS2::Millimeter, graphicUnit)));

    block = false;
    leMarginLeft->blockSignals(block);
    leMarginRight->blockSignals(block);
    leMarginTop->blockSignals(block);
    leMarginBottom->blockSignals(block);

    updatePaperSize();
    updateUnitLabels();
    updatePaperPreview();

    // Number of pages
    sbPagesNumH->setValue(ps->getPagesNumHoriz());
    sbPagesNumV->setValue(ps->getPagesNumVert());
}

void QG_DlgOptionsDrawing::_toRemoveSetupLegacyDimsTab(RS2::LinearFormat& linearFormat, const int lunits, const int luprec,
                                                       const int aunits, const int auprec) const {
    // dimension text height:
    const auto unit = static_cast<RS2::Unit>(cbUnit->currentIndex());

    // dimension general factor:
    const double dimfactor = m_graphic->getVariableDouble("$DIMLFAC", 1.0);
    cbDimFactor->setEditText(QString("%1").arg(dimfactor));

    // dimension general scale:
    const double dimscale = m_graphic->getVariableDouble("$DIMSCALE", 1.0);
    cbDimScale->setEditText(QString("%1").arg(dimscale));

    const double dimtxt = m_graphic->getVariableDouble("$DIMTXT", TO_MM(2.5));
    cbDimTextHeight->setEditText(QString("%1").arg(dimtxt));

    // dimension extension line extension:
    const double dimexe = m_graphic->getVariableDouble("$DIMEXE", TO_MM(1.25));
    cbDimExe->setEditText(QString("%1").arg(dimexe));

    // dimension extension line offset:
    const double dimexo = m_graphic->getVariableDouble("$DIMEXO", TO_MM(0.625));
    cbDimExo->setEditText(QString("%1").arg(dimexo));

    // dimension line gap:
    const double dimgap = m_graphic->getVariableDouble("$DIMGAP", TO_MM(0.625));
    cbDimGap->setEditText(QString("%1").arg(dimgap));

    // dimension arrow size:
    const double dimasz = m_graphic->getVariableDouble("$DIMASZ", TO_MM(2.5));
    cbDimAsz->setEditText(QString("%1").arg(dimasz));

    // dimension tick size:
    const double dimtsz = m_graphic->getVariableDouble("$DIMTSZ", 0.);
    cbDimTsz->setEditText(QString("%1").arg(dimtsz));
    // dimension alignment:
    const int dimtih = m_graphic->getVariableInt("$DIMTIH", 0);
    cbDimTih->setCurrentIndex(dimtih);
    //RLZ todo add more options for dimensions
    cbDimClrT->init(true, false);
    cbDimClrE->init(true, false);
    cbDimClrD->init(true, false);
    cbDimLwD->init(true, false);
    cbDimLwE->init(true, false);
    // fixed extension length:
    const double dimfxl = m_graphic->getVariableDouble("$DIMFXL",TO_MM(1.0));
    cbDimFxL->setValue(dimfxl);
    const int dimfxlon = m_graphic->getVariableInt("$DIMFXLON", 0);
    if (dimfxlon > 0) {
        cbDimFxL->setEnabled(true);
        cbDimFxLon->setChecked(true);
    }
    else {
        cbDimFxL->setEnabled(false);
        cbDimFxLon->setChecked(false);
    }
    const int dimlwd = m_graphic->getVariableInt("$DIMLWD", -2); //default ByBlock
    //    LC_ERR<<__func__<<"() line "<<__LINE__<<": DIMLWD="<<dimlwd;
    const RS2::LineWidth lineWidth = RS2::intToLineWidth(dimlwd);
    cbDimLwD->setWidth(lineWidth);
    const int dimlwe = m_graphic->getVariableInt("$DIMLWE", -2); //default ByBlock
    cbDimLwE->setWidth(RS2::intToLineWidth(dimlwe));
    //    LC_ERR<<__func__<<"() line "<<__LINE__<<": DIMLwe="<<dimlwe;

    // Dimensions / length format:
    const int dimlunit = m_graphic->getVariableInt("$DIMLUNIT", lunits);
    cbDimLUnit->setCurrentIndex(dimlunit - 1);

    // Dimensions length precision:
    const int dimdec = m_graphic->getVariableInt("$DIMDEC", luprec);

    linearFormat = linearFormatFromUI(cbDimLUnit->currentIndex());
    updateLengthPrecisionCombobox(linearFormat, cbDimDec);
    cbDimDec->setCurrentIndex(dimdec);
    // Dimensions length zeros:
    const int dimzin = m_graphic->getVariableInt("$DIMZIN", 1);
    cbDimZin->setLinear();
    cbDimZin->setData(dimzin);

    // Dimensions / angle format:
    const int dimaunit = m_graphic->getVariableInt("$DIMAUNIT", aunits);
    cbDimAUnit->setCurrentIndex(dimaunit);

    // Dimensions angle precision:
    const int dimadec = m_graphic->getVariableInt("$DIMADEC", auprec);
    updateAnglePrecisionCombobox(angleFormatFromUI(dimaunit), cbDimADec);
    cbDimADec->setCurrentIndex(dimadec);
    // Dimensions angle zeros:
    const int dimazin = m_graphic->getVariableInt("$DIMAZIN", 0);
    //    cbDimAZin->setCurrentIndex(dimazin);
    cbDimAZin->setData(dimazin);

    const int dimclrd = m_graphic->getVariableInt("$DIMCLRD", 0);
    const int dimclre = m_graphic->getVariableInt("$DIMCLRE", 0);
    const int dimclrt = m_graphic->getVariableInt("$DIMCLRT", 0);
    cbDimClrD->setColor(LC_ColorNumbers::numberToColor(dimclrd));
    cbDimClrE->setColor(LC_ColorNumbers::numberToColor(dimclre));
    cbDimClrT->setColor(LC_ColorNumbers::numberToColor(dimclrt));

    const QString dimtxsty = m_graphic->getVariableString("$DIMTXSTY", "standard");
    cbDimTxSty->setFont(dimtxsty);
    const int dimdsep = m_graphic->getVariableInt("$DIMDSEP", 0);
    (dimdsep == 44) ? cbDimDSep->setCurrentIndex(1) : cbDimDSep->setCurrentIndex(0);
}

/**
 * Sets the graphic and updates the GUI to match the drawing.
 */
void QG_DlgOptionsDrawing::setGraphic(RS_Graphic* g) {
    if (m_graphic != g) {
        m_pendingLineTypes.clear();
        m_pendingRemovals.clear();
        m_pendingRenames.clear();
        m_pendingNewKeys.clear();
    }
    m_graphic = g;
    tbNew->setEnabled(m_graphic != nullptr);
    tbLoad->setEnabled(m_graphic != nullptr);

    m_usedKeys.clear();
    if (m_graphic == nullptr) {
        twLineTypes->clear();
        updateExportEnabled();
        RS_DEBUG->print(" QG_DlgOptionsDrawing::setGraphic(nullptr)\n");
        return;
    }
    for (const QString& name : m_graphic->referencedLineTypeNames()) {
        m_usedKeys.insert(LC_LineTypeNames::foldName(name.trimmed()));
    }

    // main drawing unit:
    m_paperUnit = m_graphic->getUnit();
    const int insunits = m_graphic->getVariableInt("$INSUNITS", 0);
    cbUnit->setCurrentIndex(cbUnit->findText(RS_Units::unitToString(RS_FilterDXFRW::numberToUnit(insunits))));

    // units / length format:
    const int lunits = m_graphic->getVariableInt("$LUNITS", 2);
    cbLengthFormat->setCurrentIndex(lunits - 1);

    // units length precision:
    const int luprec = m_graphic->getVariableInt("$LUPREC", 4);

    RS2::LinearFormat linearFormat = linearFormatFromUI(cbLengthFormat->currentIndex());
    updateLengthPrecisionCombobox(linearFormat, cbLengthPrecision);
    cbLengthPrecision->setCurrentIndex(luprec);

    // units / angle format:
    const int aunits = m_graphic->getAngleFormat();
    cbAngleFormat->setCurrentIndex(aunits);

    // units angle precision:
    const int auprec = m_graphic->getVariableInt("$AUPREC", 2);
    updateAnglePrecisionCombobox(angleFormatFromUI(aunits), cbAnglePrecision);
    cbAnglePrecision->setCurrentIndex(auprec);

    // angles system setup
    const double baseAngle = m_graphic->getAnglesBase();
    leAngleBaseZero->setText(QString("%1").arg(RS_Math::rad2deg(baseAngle)));

    const bool anglesAreCounterClockwise = m_graphic->areAnglesCounterClockWise();
    rbAngleBasePositive->setChecked(anglesAreCounterClockwise);
    rbAngleBaseNegative->setChecked(!anglesAreCounterClockwise);

    setupGridTab();

#ifdef ENABLE_LEGACY_DIMENSIONS_TAB
    _toRemoveSetupLegacyDimsTab(linearFormat, lunits, luprec, aunits, auprec);
#endif

    // encoding:
    /*
    QString encoding = graphic->getVariableString("$DWGCODEPAGE",
                                                  "ANSI_1252");
    encoding=RS_System::getEncoding(encoding);
    cbEncoding->setEditText(encoding);
    */

    setupPaperTab();
    setupPointsTab();
    setupSplinesTab();
    setupDimStylesTab();
    setupMetaTab();
    setupUserTab();
    setupVariablesTab();
    setupLineTypesTab();
}

void QG_DlgOptionsDrawing::setupLineTypesTab() const {
    twLineTypes->clear();
    if (m_graphic == nullptr) {
        return;
    }
    twLineTypes->setIconSize(QG_LineTypeBox::sampleIconSize());
    const auto addGroup = [this](const QString& title) {
        auto* group = new QTreeWidgetItem(twLineTypes, {title});
        group->setFlags(Qt::ItemIsEnabled);
        group->setFirstColumnSpanned(true);
        QFont font = group->font(0);
        font.setBold(true);
        group->setFont(0, font);
        return group;
    };
    auto* drawingGroup = addGroup(tr("This drawing"));
    auto* builtInGroup = addGroup(tr("Built-in"));

    const auto iconSize = twLineTypes->iconSize();
    const RS2::Unit unit = selectedDrawingUnit();
    const double pixelsPerUnit = QG_LineTypeBox::samplePixelsPerUnit(unit);
    const auto addEntry = [this, iconSize, pixelsPerUnit](QTreeWidgetItem* group, const LC_LineType& entry) {
        auto* item = new QTreeWidgetItem(group, {entry.name, QString(), entry.description});
        item->setIcon(1, QG_LineTypeBox::patternIcon(entry.pattern, pixelsPerUnit, iconSize,
                                                    tabLineTypes->devicePixelRatioF(), tabLineTypes->palette()));
        item->setData(0, Qt::UserRole, entry.name);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        return item;
    };

    const LC_LineTypeList& list = m_graphic->getLineTypeList();
    for (unsigned i = 0; i < list.count(); ++i) {
        const LC_LineType* entry = list.at(i);
        if (entry == nullptr || QG_LineTypeBox::isDrawingEntry(*entry)) {
            continue;
        }
        const auto type = LC_LineTypeNames::nameToLineType(entry->name);
        if (type != RS2::LineByLayer && type != RS2::LineByBlock) {
            addEntry(builtInGroup, *entry);
        }
    }
    for (const LC_LineType& entry : drawingLineTypes()) {
        QTreeWidgetItem* item = addEntry(drawingGroup, entry);
        const QString tableKey = tableKeyForDisplayed(entry.name);
        if (!tableKey.isEmpty() && m_usedKeys.contains(tableKey)) {
            item->setToolTip(0, tr("In use in the drawing, so it cannot be renamed or removed."));
        }
    }

    twLineTypes->expandAll();
    twLineTypes->resizeColumnToContents(0);
    twLineTypes->resizeColumnToContents(1);
    updateEditEnabled();
    updateExportEnabled();
}

bool QG_DlgOptionsDrawing::isEditableItem(const QTreeWidgetItem* item) const {
    if (item == nullptr || item->parent() != twLineTypes->topLevelItem(0)) {
        return false;
    }
    const QString name = item->data(0, Qt::UserRole).toString().trimmed();
    return !name.isEmpty() && !LC_LineTypeList::isBuiltInName(name);
}

bool QG_DlgOptionsDrawing::isUnusedDrawingItem(const QTreeWidgetItem* item) const {
    if (!isEditableItem(item)) {
        return false;
    }
    const QString tableKey = tableKeyForDisplayed(item->data(0, Qt::UserRole).toString());
    return tableKey.isEmpty() || !m_usedKeys.contains(tableKey);
}

void QG_DlgOptionsDrawing::updateRowActions() const {
    const bool enabled = isUnusedDrawingItem(twLineTypes->currentItem());
    tbRemove->setEnabled(enabled);
    tbRename->setEnabled(enabled);
}

void QG_DlgOptionsDrawing::updateEditEnabled() const {
    tbEdit->setEnabled(isEditableItem(twLineTypes->currentItem()));
    updateRowActions();
}

void QG_DlgOptionsDrawing::updateExportEnabled() const {
    const QTreeWidgetItem* drawingGroup = twLineTypes->topLevelItem(0);
    tbExport->setEnabled(drawingGroup != nullptr && drawingGroup->childCount() > 0);
}

QString QG_DlgOptionsDrawing::tableKeyForDisplayed(const QString& name) const {
    if (m_graphic == nullptr) {
        return QString();
    }
    const QString key = LC_LineTypeNames::foldName(name.trimmed());
    const LC_LineTypeList& list = m_graphic->getLineTypeList();
    for (unsigned i = 0; i < list.count(); ++i) {
        const LC_LineType* entry = list.at(i);
        if (entry == nullptr || !QG_LineTypeBox::isDrawingEntry(*entry)) {
            continue;
        }
        const QString tableKey = entry->key();
        if (m_pendingRemovals.contains(tableKey)) {
            continue;
        }
        QString shown = entry->name;
        const auto rename = m_pendingRenames.constFind(tableKey);
        if (rename != m_pendingRenames.constEnd()) {
            shown = rename.value();
        }
        if (LC_LineTypeNames::foldName(shown.trimmed()) == key) {
            return tableKey;
        }
    }
    return QString();
}

std::vector<LC_LineType> QG_DlgOptionsDrawing::drawingLineTypes() const {
    std::vector<LC_LineType> rows;
    if (m_graphic == nullptr) {
        return rows;
    }
    const LC_LineTypeList& list = m_graphic->getLineTypeList();
    for (unsigned i = 0; i < list.count(); ++i) {
        const LC_LineType* entry = list.at(i);
        if (entry == nullptr || !QG_LineTypeBox::isDrawingEntry(*entry)) {
            continue;
        }
        const QString tableKey = entry->key();
        if (m_pendingRemovals.contains(tableKey)) {
            continue;
        }
        LC_LineType row = *entry;
        const auto rename = m_pendingRenames.constFind(tableKey);
        if (rename != m_pendingRenames.constEnd()) {
            row.name = rename.value();
        }
        rows.push_back(row);
    }
    const auto pending = pendingLineTypesInUnit(selectedDrawingUnit());
    for (const LC_LineType& entry : pending) {
        auto existing = std::find_if(rows.begin(), rows.end(),
                                     [&entry](const LC_LineType& row) {
                                         return row.key() == entry.key();
                                     });
        if (existing != rows.end()) {
            // The row keeps the spelling the drawing gives the name.
            const QString name = existing->name;
            *existing = entry;
            existing->name = name;
        } else {
            rows.push_back(entry);
        }
    }
    // The combo lists the drawing's own line types in this order too.
    std::sort(rows.begin(), rows.end(),
              [](const LC_LineType& left, const LC_LineType& right) {
                  return left.key() < right.key();
              });
    return rows;
}

bool QG_DlgOptionsDrawing::drawingLineTypeHasComplexElements(const LC_LineType& entry) const {
    if (m_graphic == nullptr) {
        return false;
    }
    const int index = pendingIndex(entry.name);
    if (index >= 0 && !m_pendingLineTypes[static_cast<std::size_t>(index)].descriptionOnly) {
        return false;
    }
    // A renamed row still carries the segments archived under its table name.
    const QString tableKey = tableKeyForDisplayed(entry.name);
    const LC_LineType* current =
        tableKey.isEmpty() ? nullptr : m_graphic->getLineTypeList().find(tableKey);
    if (current == nullptr || !current->hasImportedRecord || current->definitionReplaced) {
        return false;
    }
    const auto* source = m_graphic->dwgAdvancedMetadata().findLineTypeTableEntryByName(
        current->name.toStdString());
    if (source == nullptr || source->path != current->pattern) {
        return false;
    }
    return std::any_of(source->segments.begin(), source->segments.end(),
                       [](const DRW_LTypeSegment& segment) { return segment.shapeFlags != 0; });
}

QString QG_DlgOptionsDrawing::nameError(const QString& name, const QString& oldKey) const {
    switch (LC_LineType::checkName(name)) {
        case LC_LineType::NameCheck::Ok:
            break;
        case LC_LineType::NameCheck::Empty:
            return tr("Enter a name.");
        case LC_LineType::NameCheck::TooLong:
            return tr("A name has at most 255 characters.");
        case LC_LineType::NameCheck::ControlCharacter:
            return tr("A name cannot hold control characters.");
        case LC_LineType::NameCheck::ReservedCharacter:
            return tr("A name cannot hold any of these characters: %1")
                .arg(QStringLiteral("<>/\\\":;?*|,=`"));
    }
    if (LC_LineTypeList::isBuiltInName(name)) {
        return tr("LibreCAD has a built-in line type of that name.");
    }
    const QString key = LC_LineTypeNames::foldName(name.trimmed());
    if (key == oldKey) {
        return tr("The drawing already has a line type of that name.");
    }
    for (const LC_LineType& row : drawingLineTypes()) {
        if (row.key() != oldKey && row.key() == key) {
            return tr("The drawing already has a line type of that name.");
        }
    }
    return QString();
}

bool QG_DlgOptionsDrawing::removeLineType(const QString& name) {
    const QString key = LC_LineTypeNames::foldName(name.trimmed());
    if (m_pendingNewKeys.contains(key)) {
        const int index = pendingIndex(name);
        if (index < 0) {
            return false;
        }
        m_pendingLineTypes.erase(m_pendingLineTypes.begin() + index);
        m_pendingNewKeys.remove(key);
        setupLineTypesTab();
        return true;
    }
    const QString tableKey = tableKeyForDisplayed(name);
    if (tableKey.isEmpty() || m_graphic == nullptr) {
        return false;
    }
    const LC_LineType* entry = m_graphic->getLineTypeList().find(tableKey);
    if (entry == nullptr || LC_LineTypeList::isBuiltInName(entry->name) ||
        m_usedKeys.contains(tableKey)) {
        return false;
    }
    m_pendingRemovals.insert(tableKey);
    m_pendingRenames.remove(tableKey);
    const int index = pendingIndex(name);
    if (index >= 0) {
        m_pendingNewKeys.remove(m_pendingLineTypes[static_cast<std::size_t>(index)].entry.key());
        m_pendingLineTypes.erase(m_pendingLineTypes.begin() + index);
    }
    setupLineTypesTab();
    return true;
}

bool QG_DlgOptionsDrawing::renameLineType(const QString& oldName, const QString& newName,
                                          QString* error) {
    const QString trimmed = newName.trimmed();
    const QString oldKey = LC_LineTypeNames::foldName(oldName.trimmed());
    const int newIndex = m_pendingNewKeys.contains(oldKey) ? pendingIndex(oldName) : -1;
    QString tableKey;
    if (newIndex < 0) {
        tableKey = tableKeyForDisplayed(oldName);
        if (tableKey.isEmpty() || m_graphic == nullptr) {
            return false;
        }
        const LC_LineType* entry = m_graphic->getLineTypeList().find(tableKey);
        if (entry == nullptr || LC_LineTypeList::isBuiltInName(entry->name) ||
            m_usedKeys.contains(tableKey)) {
            return false;
        }
    }
    const QString message = nameError(trimmed, oldKey);
    if (!message.isEmpty()) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    }
    if (newIndex >= 0) {
        m_pendingLineTypes[static_cast<std::size_t>(newIndex)].entry.name = trimmed;
        m_pendingNewKeys.remove(oldKey);
        m_pendingNewKeys.insert(LC_LineTypeNames::foldName(trimmed));
    } else {
        m_pendingRenames.insert(tableKey, trimmed);
        const int index = pendingIndex(oldName);
        if (index >= 0) {
            m_pendingLineTypes[static_cast<std::size_t>(index)].entry.name = trimmed;
        }
    }
    setupLineTypesTab();
    const QString newKey = LC_LineTypeNames::foldName(trimmed);
    QTreeWidgetItem* drawingGroup = twLineTypes->topLevelItem(0);
    if (drawingGroup != nullptr) {
        for (int i = 0; i < drawingGroup->childCount(); ++i) {
            QTreeWidgetItem* item = drawingGroup->child(i);
            const QString shown = item->data(0, Qt::UserRole).toString();
            if (LC_LineTypeNames::foldName(shown.trimmed()) == newKey) {
                twLineTypes->setCurrentItem(item);
                twLineTypes->scrollToItem(item);
                break;
            }
        }
    }
    return true;
}

void QG_DlgOptionsDrawing::removeCurrentLineType() {
    const QTreeWidgetItem* item = twLineTypes->currentItem();
    if (!isUnusedDrawingItem(item)) {
        return;
    }
    removeLineType(item->data(0, Qt::UserRole).toString());
}

void QG_DlgOptionsDrawing::renameCurrentLineType() {
    const QTreeWidgetItem* item = twLineTypes->currentItem();
    if (!isUnusedDrawingItem(item)) {
        return;
    }
    const QString currentName = item->data(0, Qt::UserRole).toString();
    bool ok = false;
    QString value = currentName;
    QString error;
    for (;;) {
        const QString candidate = LC_InputTextDialog::getText(
            this, tr("Rename Line Type"), tr("New name:"), {}, true, value, &ok);
        if (!ok) {
            return;
        }
        if (renameLineType(currentName, candidate, &error)) {
            return;
        }
        if (error.isEmpty()) {
            return;
        }
        value = candidate.trimmed();
        QMessageBox::warning(this, tr("Rename Line Type"), error);
    }
}

void QG_DlgOptionsDrawing::newLineType() {
    if (m_graphic == nullptr) {
        return;
    }
    const auto rows = drawingLineTypes();
    LC_DlgLineTypeEditor editor(this, nullptr, rows, selectedDrawingUnit());
    if (editor.exec() == QDialog::Accepted) {
        loadLineTypeEntries({editor.result()});
    }
}

void QG_DlgOptionsDrawing::editLineType(const QTreeWidgetItem* item) {
    if (!isEditableItem(item) || m_graphic == nullptr) {
        return;
    }
    const QString name = item->data(0, Qt::UserRole).toString();
    const QString key = LC_LineTypeNames::foldName(name.trimmed());
    const auto rows = drawingLineTypes();
    const LC_LineType* entry = nullptr;
    for (const LC_LineType& candidate : rows) {
        if (candidate.key() == key) {
            entry = &candidate;
            break;
        }
    }
    if (entry == nullptr) {
        return;
    }
    LC_DlgLineTypeEditor editor(this, nullptr, rows, selectedDrawingUnit(), entry);
    if (editor.exec() == QDialog::Accepted) {
        const auto updated = editor.result();
        const bool samePattern = updated.pattern == entry->pattern;
        if (!samePattern || updated.description != entry->description) {
            loadLineTypeEntries({updated}, samePattern);
        }
    }
}

bool QG_DlgOptionsDrawing::readLineTypeFile(const QString& path, QByteArray& data) {
    QFile file(path);
    if (!file.open(QFile::ReadOnly)) {
        return false;
    }
    QByteArray contents = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        return false;
    }
    data = std::move(contents);
    return true;
}

bool QG_DlgOptionsDrawing::writeLineTypeFile(const QString& path,
                                             const std::vector<LC_LineType>& entries,
                                             std::vector<LC_LinFile::Issue>* issues) {
    // The file carries the drawing's values in its own unit; the reader asks
    // the unit when the file is loaded again.
    const QByteArray data = LC_LinFile::write(entries, issues);
    if (data.isEmpty()) {
        return true;
    }
    QSaveFile file(path);
    if (!file.open(QFile::WriteOnly)) {
        return false;
    }
    return file.write(data) == data.size() && file.commit();
}

int QG_DlgOptionsDrawing::pendingIndex(const QString& name) const {
    const QString key = LC_LineTypeNames::foldName(name.trimmed());
    for (std::size_t i = 0; i < m_pendingLineTypes.size(); ++i) {
        if (m_pendingLineTypes[i].entry.key() == key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void QG_DlgOptionsDrawing::loadLineTypeEntries(const std::vector<LC_LineType>& entries,
                                                bool descriptionOnly) {
    if (m_graphic == nullptr) {
        return;
    }
    const RS2::Unit unit = selectedDrawingUnit();
    QString firstLoadedKey;
    for (const LC_LineType& entry : entries) {
        const bool replaces = !tableKeyForDisplayed(entry.name).isEmpty() ||
                              m_graphic->findLineType(entry.name) != nullptr;
        const int index = pendingIndex(entry.name);
        if (index >= 0) {
            PendingLineType& pending = m_pendingLineTypes[static_cast<std::size_t>(index)];
            if (descriptionOnly) {
                pending.entry.description = entry.description;
            } else {
                pending = {entry, unit, replaces || pending.replaces};
            }
        } else {
            m_pendingLineTypes.push_back({entry, unit, replaces, descriptionOnly && replaces});
            if (tableKeyForDisplayed(entry.name).isEmpty()) {
                m_pendingNewKeys.insert(entry.key());
            }
        }
        if (firstLoadedKey.isEmpty()) {
            firstLoadedKey = entry.key();
        }
    }
    if (firstLoadedKey.isEmpty()) {
        return;
    }
    setupLineTypesTab();
    QTreeWidgetItem* drawingGroup = twLineTypes->topLevelItem(0);
    if (drawingGroup != nullptr) {
        for (int i = 0; i < drawingGroup->childCount(); ++i) {
            QTreeWidgetItem* item = drawingGroup->child(i);
            const QString name = item->data(0, Qt::UserRole).toString();
            if (LC_LineTypeNames::foldName(name.trimmed()) == firstLoadedKey) {
                twLineTypes->setCurrentItem(item);
                twLineTypes->scrollToItem(item);
                break;
            }
        }
    }
}

bool QG_DlgOptionsDrawing::hasPendingLineTypes() const {
    return !m_pendingLineTypes.empty() || !m_pendingRemovals.empty() ||
           !m_pendingRenames.empty();
}

RS2::Unit QG_DlgOptionsDrawing::selectedDrawingUnit() const {
    return static_cast<RS2::Unit>(cbUnit->currentIndex());
}

std::vector<LC_LineType> QG_DlgOptionsDrawing::pendingLineTypesInUnit(const RS2::Unit unit) const {
    std::vector<LC_LineType> entries;
    entries.reserve(m_pendingLineTypes.size());
    for (const PendingLineType& pending : m_pendingLineTypes) {
        entries.push_back(pending.entry);
        if (pending.unit == unit || pending.descriptionOnly) {
            continue;
        }
        // Always convert from the unit used by the chooser, even after repeated changes.
        const double factor = RS_Units::convert(1.0, pending.unit, unit);
        auto& pattern = entries.back().pattern;
        for (double& element : pattern) {
            element *= factor;
        }
        if (LC_LineTypeNames::canonicalDashes(pattern).empty()) {
            pattern.clear();
        }
    }
    return entries;
}

void QG_DlgOptionsDrawing::loadLineTypesFromFile() {
    if (m_graphic == nullptr) {
        return;
    }
    QString fileName;
    if (!LC_FileNameSelectionService::doObtainFileName(
            this, fileName, true, "lin", QStringLiteral("line_types"), tr("Load Line Types"),
            tr("Load Line Types"), tr("Line type file (*.%1)"))) {
        return;
    }
    QByteArray data;
    if (!readLineTypeFile(fileName, data)) {
        QMessageBox message(QMessageBox::Critical, tr("Load Line Types"),
                            tr("Cannot open %1.").arg(QDir::toNativeSeparators(fileName)),
                            QMessageBox::Ok, this);
        message.setTextFormat(Qt::PlainText);
        message.exec();
        return;
    }
    QSet<QString> pendingKeys;
    for (const LC_LineType& row : drawingLineTypes()) {
        pendingKeys.insert(row.key());
    }
    LC_DlgLoadLineTypes dialog(this, fileName, data, nullptr, pendingKeys,
                               selectedDrawingUnit());
    if (dialog.isEmpty()) {
        QMessageBox::information(this, tr("Load Line Types"), tr("The file holds no line types."));
        return;
    }
    if (dialog.exec() == QDialog::Accepted) {
        loadLineTypeEntries(dialog.chosenEntries());
    }
}

void QG_DlgOptionsDrawing::exportLineTypes() {
    const std::vector<LC_LineType> rows = drawingLineTypes();
    LC_DlgExportLineTypes dialog(this, rows, selectedDrawingUnit());
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const std::vector<LC_LineType> chosen = dialog.chosenEntries();
    QString fileName;
    if (!LC_FileNameSelectionService::doObtainFileName(
            this, fileName, false, "lin", QStringLiteral("line_types"),
            tr("Export Line Types"), tr("Export Line Types"), tr("Line type file (*.%1)"))) {
        return;
    }
    std::vector<LC_LinFile::Issue> issues;
    if (!writeLineTypeFile(fileName, chosen, &issues)) {
        QMessageBox::critical(this, tr("Export Line Types"),
                              tr("Cannot write %1.").arg(QDir::toNativeSeparators(fileName)));
        return;
    }
    const int written = static_cast<int>(chosen.size()) - static_cast<int>(issues.size());
    QString message = tr("Line types exported: %1.").arg(written);
    if (written == 0) {
        message += QStringLiteral("\n") + tr("No file was written.");
    }
    QSet<int> skipped;
    for (const LC_LinFile::Issue& issue : issues) {
        skipped.insert(issue.line);
    }
    QStringList builtInNames;
    QStringList complexNames;
    int builtInCount = 0;
    int complexCount = 0;
    for (std::size_t i = 0; i < chosen.size(); ++i) {
        if (skipped.contains(static_cast<int>(i) + 1)) {
            continue;
        }
        if (LC_LineTypeList::isBuiltInName(chosen[i].name.trimmed())) {
            ++builtInCount;
            if (builtInNames.size() < 20) {
                builtInNames << chosen[i].name;
            }
        }
        if (drawingLineTypeHasComplexElements(chosen[i])) {
            ++complexCount;
            if (complexNames.size() < 20) {
                complexNames << chosen[i].name;
            }
        }
    }
    if (builtInCount > 20) {
        builtInNames << QStringLiteral("...");
    }
    if (!builtInNames.isEmpty()) {
        message += QStringLiteral("\n\n") +
                   tr("LibreCAD cannot load these exported line types because their names are built in:") +
                   QStringLiteral("\n") + builtInNames.join(QStringLiteral("\n"));
    }
    if (complexCount > 20) {
        complexNames << QStringLiteral("...");
    }
    if (!complexNames.isEmpty()) {
        message += QStringLiteral("\n\n") +
                   tr("Text or shapes were omitted from these exported line types:") +
                   QStringLiteral("\n") + complexNames.join(QStringLiteral("\n"));
    }
    if (!issues.empty()) {
        QStringList lines;
        const int shown = std::min(20, static_cast<int>(issues.size()));
        for (int i = 0; i < shown; ++i) {
            const LC_LinFile::Issue& issue = issues[static_cast<std::size_t>(i)];
            lines << issue.name + QStringLiteral(": ") + LC_DlgLoadLineTypes::reasonFor(issue.kind);
        }
        if (static_cast<int>(issues.size()) > shown) {
            lines << QStringLiteral("...");
        }
        message += QStringLiteral("\n\n") + tr("Left out:") + QStringLiteral("\n") +
                   lines.join(QStringLiteral("\n"));
    }
    QMessageBox result(QMessageBox::Information, tr("Export Line Types"), message,
                       QMessageBox::Ok, this);
    result.setTextFormat(Qt::PlainText);
    result.exec();
}

void QG_DlgOptionsDrawing::setupVariablesTab() const {
    QHash<QString, RS_Variable> vars = m_graphic->getVariableDict();
    tabVariables->setRowCount(vars.count());
    QHash<QString, RS_Variable>::iterator it = vars.begin();
    int row = 0;
    while (it != vars.end()) {
        QString name = it.key();
        if (name.startsWith("$")) {
            name = name.mid(1);
        }
        auto* nameItem = new QTableWidgetItem(name);
        tabVariables->setItem(row, 0, nameItem);

        auto* codeItem = new QTableWidgetItem(QString("%1").arg(it.value().getCode()));
        tabVariables->setItem(row, 1, codeItem);

        QString str = "";
        switch (it.value().getType()) {
            case RS2::VariableVoid:
                tabVariables->setItem(row, 2, new QTableWidgetItem(tr("VOID")));
                break;
            case RS2::VariableInt:
                tabVariables->setItem(row, 2, new QTableWidgetItem(tr("INT")));
                str = QString("%1").arg(it.value().getInt());
                break;
            case RS2::VariableDouble:
                tabVariables->setItem(row, 2, new QTableWidgetItem(tr("DOUBLE")));
                str = QString("%1").arg(it.value().getDouble());
                break;
            case RS2::VariableString:
                tabVariables->setItem(row, 2, new QTableWidgetItem(tr("STRING")));
                str = QString("%1").arg(it.value().getString());
                break;
            case RS2::VariableVector:
                tabVariables->setItem(row, 2, new QTableWidgetItem(tr("VECTOR")));
                const auto rsVector = it.value().getVector();
                str = QString("%1/%2").arg(rsVector.x).arg(rsVector.y);
                if (!RS_FilterDXFRW::isVariableTwoDimensional(it.key())) {
                    str += QString("/%1").arg(rsVector.z);
                }
                break;
        }
        auto* valueItem = new QTableWidgetItem(str);
        tabVariables->setItem(row, 3, valueItem);
        row++;
        ++it;
    }
    tabVariables->sortByColumn(0, Qt::SortOrder::AscendingOrder);
    tabVariables->setSortingEnabled(true);
}

void QG_DlgOptionsDrawing::_toRemove_validateDimsOld() const {
    // dim:
    bool ok1 = true;
    double oldValue = m_graphic->getVariableDouble("$DIMTXT", 1.);
    double newValue = RS_Math::eval(cbDimTextHeight->currentText(), &ok1);
    //only update text height if a valid new position is specified, bug#3470605
    if (ok1 && (std::abs(oldValue - newValue) > RS_TOLERANCE)) {
        m_graphic->addVariable("$DIMTXT", newValue, 40);
    }
    m_graphic->addVariable("$DIMEXE", RS_Math::eval(cbDimExe->currentText()), 40);
    m_graphic->addVariable("$DIMEXO", RS_Math::eval(cbDimExo->currentText()), 40);
    bool ok2 = true;
    oldValue = m_graphic->getVariableDouble("$DIMGAP", 1);
    newValue = RS_Math::eval(cbDimGap->currentText(), &ok2);
    //only update text position if a valid new position is specified, bug#3470605
    ok2 &= std::abs(oldValue - newValue) > RS_TOLERANCE;
    if (ok2) {
        m_graphic->addVariable("$DIMGAP", newValue, 40);
    }
    ok1 = ok1 || ok2;
    oldValue = m_graphic->getVariableDouble("$DIMLFAC", 1);
    newValue = RS_Math::eval(cbDimFactor->currentText(), &ok2);
    ok2 &= std::abs(oldValue - newValue) > RS_TOLERANCE;
    ok1 = ok1 || ok2;
    oldValue = m_graphic->getVariableDouble("$DIMSCALE", 1);
    newValue = RS_Math::eval(cbDimScale->currentText(), &ok2);
    ok2 &= std::abs(oldValue - newValue) > RS_TOLERANCE;
    ok1 = ok1 || ok2;

    m_graphic->addVariable("$DIMASZ", RS_Math::eval(cbDimAsz->currentText()), 40);
    //dimension tick size, 0 for no tick
    m_graphic->addVariable("$DIMTSZ", RS_Math::eval(cbDimTsz->currentText()), 40);
    //DIMTIH, dimension text, horizontal or aligned
    const int iOldIndex = m_graphic->getVariableInt("$DIMTIH", 0);
    const int iNewIndex = cbDimTih->currentIndex();
    if (iOldIndex != iNewIndex) {
        ok1 = true;
        m_graphic->addVariable("$DIMTIH", iNewIndex, 70);
    }
    //DIMLFAC, general factor for linear dimensions
    double dimFactor = RS_Math::eval(cbDimFactor->currentText());
    if (RS_TOLERANCE > std::abs(dimFactor)) {
        dimFactor = 1.0;
    }
    m_graphic->addVariable("$DIMLFAC", dimFactor, 40);
    //DIMSCALE, general scale for dimensions
    double dimScale = RS_Math::eval(cbDimScale->currentText());
    if (dimScale <= DBL_EPSILON) {
        dimScale = 1.0;
    }
    m_graphic->addVariable("$DIMSCALE", dimScale, 40);

    const RS2::LineWidth dimLwDLineWidth = cbDimLwD->getWidth();
    const int lineWidthDValue = RS2::lineWidthToInt(dimLwDLineWidth);
    m_graphic->addVariable("$DIMLWD", lineWidthDValue, 70);
    //    LC_ERR<<__func__<<"() line "<<__LINE__<<": DIMLWD="<<lineWidthDValue;

    const RS2::LineWidth dimLwELineWidth = cbDimLwE->getWidth();
    const int lineWidthEValue = RS2::lineWidthToInt(dimLwELineWidth);
    m_graphic->addVariable("$DIMLWE", lineWidthEValue, 70);
    //    LC_ERR<<__func__<<"() line "<<__LINE__<<": DIMLWE="<<lineWidthEValue;

    m_graphic->addVariable("$DIMFXL", cbDimFxL->value(), 40);
    m_graphic->addVariable("$DIMFXLON", cbDimFxLon->isChecked() ? 1 : 0, 70);
    m_graphic->addVariable("$DIMLUNIT", cbDimLUnit->currentIndex() + 1, 70);
    m_graphic->addVariable("$DIMDEC", cbDimDec->currentIndex(), 70);
    m_graphic->addVariable("$DIMZIN", cbDimZin->getData(), 70);
    m_graphic->addVariable("$DIMAUNIT", cbDimAUnit->currentIndex(), 70);
    m_graphic->addVariable("$DIMADEC", cbDimADec->currentIndex(), 70);
    //        graphic->addVariable("$DIMAZIN", cbDimAZin->currentIndex(), 70);
    m_graphic->addVariable("$DIMAZIN", cbDimAZin->getData(), 70);
    int colRGB = 0;
    int colNum = LC_ColorNumbers::colorToNumber(cbDimClrD->getColor(), &colRGB);
    m_graphic->addVariable("$DIMCLRD", colNum, 70);
    colNum = LC_ColorNumbers::colorToNumber(cbDimClrE->getColor(), &colRGB);
    m_graphic->addVariable("$DIMCLRE", colNum, 70);
    colNum = LC_ColorNumbers::colorToNumber(cbDimClrT->getColor(), &colRGB);
    m_graphic->addVariable("$DIMCLRT", colNum, 70);
    if (cbDimTxSty->getFont() != nullptr) {
        m_graphic->addVariable("$DIMTXSTY", cbDimTxSty->getFont()->getFileName(), 2);
    }
    m_graphic->addVariable("$DIMDSEP", (cbDimDSep->currentIndex() == 1) ? 44 : 0, 70);
    m_graphic->updateDimensions(ok1);
}

bool QG_DlgOptionsDrawing::validateDimensionsTab() const {
    LC_DimStyleTreeModel* model = getDimStylesModel();
    QList<LC_DimStyleItem*> items;
    model->collectAllStyleItems(items);

    QList<LC_DimStyle*> newDimStyles;
    QString currentDimStyleName;
    for (const LC_DimStyleItem* item : std::as_const(items)) {
        const auto editedStyle = item->dimStyle();
        newDimStyles.push_back(editedStyle->getCopy());
        if (item->isActive()) {
            currentDimStyleName = editedStyle->getName();
            m_graphic->updateFallbackDimStyle(editedStyle);
        }
    }

    m_graphic->replaceDimStylesList(currentDimStyleName, newDimStyles);

    // dimstyles will be set to graphic, so don't delete them
    model->cleanup(false);
    m_graphic->updateDimensions(false);
    return true;
}

bool QG_DlgOptionsDrawing::validatePointsTab() const {
    // Points drawing style:
    // Get currently selected point style from which button is checked
    int pdmode = LC_DEFAULTS_PDMode;

    if (bDot->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_CentreDot;
    }
    else if (bBlank->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_CentreBlank;
    }
    else if (bPlus->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_CentrePlus;
    }
    else if (bCross->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_CentreCross;
    }
    else if (bTick->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_CentreTick;
    }
    else if (bDotCircle->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentreDot);
    }
    else if (bBlankCircle->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentreBlank);
    }
    else if (bPlusCircle->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentrePlus);
    }
    else if (bCrossCircle->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentreCross);
    }
    else if (bTickCircle->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircle(DXF_FORMAT_PDMode_CentreTick);
    }
    else if (bDotSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentreDot);
    }
    else if (bBlankSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentreBlank);
    }
    else if (bPlusSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentrePlus);
    }
    else if (bCrossSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentreCross);
    }
    else if (bTickSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseSquare(DXF_FORMAT_PDMode_CentreTick);
    }
    else if (bDotCircleSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentreDot);
    }
    else if (bBlankCircleSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentreBlank);
    }
    else if (bPlusCircleSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentrePlus);
    }
    else if (bCrossCircleSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentreCross);
    }
    else if (bTickCircleSquare->isChecked()) {
        pdmode = DXF_FORMAT_PDMode_EncloseCircleSquare(DXF_FORMAT_PDMode_CentreTick);
    }

    m_graphic->addVariable("$PDMODE", pdmode, DXF_FORMAT_GC_PDMode);

    bool ok{false};
    double pdsize = RS_Math::eval(lePointSize->text(), &ok);
    if (!ok) {
        pdsize = LC_DEFAULTS_PDSize;
    }

    if (pdsize > 0.0 && rbRelSize->isChecked()) {
        pdsize = -pdsize;
    }

    m_graphic->addVariable("$PDSIZE", pdsize, DXF_FORMAT_GC_PDSize);
    return true;
}

void QG_DlgOptionsDrawing::validateSplinesTab() const {
    // splines:
    m_graphic->addVariable("$SPLINESEGS", static_cast<int>(RS_Math::eval(cbSplineSegs->currentText())), 70);

    RS_DEBUG->print("QG_DlgOptionsDrawing::validate: splinesegs is: %s", cbSplineSegs->currentText().toLatin1().data());

    m_graphic->addVariable("$JOINSTYLE", cbLineJoin->currentIndex(), DXF_FORMAT_GC_JoinStyle);
    m_graphic->addVariable("$ENDCAPS", cbLineCap->currentIndex(), DXF_FORMAT_GC_Endcaps);
    // update all spline entities in the graphic to match the new settings:
    m_graphic->updateSplines();
}

void QG_DlgOptionsDrawing::validateGridTab() const {
    // grid:
    //graphic->addVariable("$GRIDMODE", (int)cbGridOn->isChecked() , 70);

    emit QC_ApplicationWindow::getAppWindow()->gridChanged(cbGridOn->isChecked());

    *m_spacing = RS_Vector{0.0, 0.0, 0.0};
    m_graphic->setGridOn(cbGridOn->isChecked());
    *m_spacing = RS_Vector{0.0, 0.0};
    if (cbXSpacing->currentText() == tr("auto")) {
        m_spacing->x = 0.0;
    }
    else {
        m_spacing->x = cbXSpacing->currentText().toDouble();
    }
    if (cbYSpacing->currentText() == tr("auto")) {
        m_spacing->y = 0.0;
    }
    else {
        m_spacing->y = cbYSpacing->currentText().toDouble();
    }
    m_graphic->setUserGridSpacing(*m_spacing);

    const bool isometricGrid = !rbOrthogonalGrid->isChecked();

    m_graphic->setIsometricGrid(isometricGrid);

    RS2::IsoGridViewType isoView = RS2::IsoGridViewType::IsoTop;
    if (isometricGrid) {
        if (rbIsoLeft->isChecked()) {
            isoView = RS2::IsoGridViewType::IsoLeft;
        }
        else if (rbIsoTop->isChecked()) {
            isoView = RS2::IsoGridViewType::IsoTop;
        }
        else if (rbIsoRight->isChecked()) {
            isoView = RS2::IsoGridViewType::IsoRight;
        }
        m_graphic->setIsoView(isoView);
    }
}

void QG_DlgOptionsDrawing::validatePaperTab() const {
    const auto currentFormat{static_cast<RS2::PaperFormat>(cbPaperFormat->currentIndex())};
    // paper:
    LC_PlotSettings* ps = m_graphic->getPlotSettings();
    ps->setPaperFormat(currentFormat, rbLandscape->isChecked());
    // custom paper size:
    if (RS2::Custom == currentFormat) {
        ps->setPaperSize(RS_Vector(RS_Math::eval(lePaperWidth->text()), RS_Math::eval(lePaperHeight->text())));
        bool landscape = false;
        ps->getPaperFormat(&landscape);
        rbLandscape->setChecked(landscape);
    }

    // Pager margins — PR 11: route to the active LayoutRecord when one is
    // set, fall back to the document singleton otherwise.  Convert the
    // user-entered values from graphic units to millimeters here so the
    // RS_Graphic API stays unit-agnostic (matches setMarginsInUnits).
    {
        const RS2::Unit graphicUnit = m_graphic->getUnit();
        const double leftMm  = RS_Units::convert(
            RS_Math::eval(leMarginLeft->text()), graphicUnit, RS2::Millimeter);
        const double topMm   = RS_Units::convert(
            RS_Math::eval(leMarginTop->text()), graphicUnit, RS2::Millimeter);
        const double rightMm = RS_Units::convert(
            RS_Math::eval(leMarginRight->text()), graphicUnit, RS2::Millimeter);
        const double bottomMm = RS_Units::convert(
            RS_Math::eval(leMarginBottom->text()), graphicUnit, RS2::Millimeter);
        m_graphic->setActiveLayoutMargins(leftMm, topMm, rightMm, bottomMm);
    }
    // Number of pages:
    ps->setPagesNum(sbPagesNumH->value(), sbPagesNumV->value());
}

void QG_DlgOptionsDrawing::validateMetaTab() const {
    m_graphic->addVariable("$TITLE", leMetaTitle->text(), 1);
    m_graphic->addVariable("$SUBJECT", leMetaSubject->text(), 1);
    m_graphic->addVariable("$AUTHOR", leMetaAuthor->text(), 1);
    m_graphic->addVariable("$KEYWORDS", leMetaKeywords->text(), 1);
    m_graphic->addVariable("$COMMENTS", leMetaComments->toPlainText(), 1);
}

void QG_DlgOptionsDrawing::validateUserTab() const {
    m_graphic->addVariable("$USERI1", sbUserI1->value(), 70);
    m_graphic->addVariable("$USERI2", sbUserI2->value(), 70);
    m_graphic->addVariable("$USERI3", sbUserI3->value(), 70);
    m_graphic->addVariable("$USERI4", sbUserI4->value(), 70);
    m_graphic->addVariable("$USERI5", sbUserI5->value(), 70);

    m_graphic->addVariable("$USERR1", RS_Math::eval(leUserR1->text(), 0.0), 40);
    m_graphic->addVariable("$USERR2", RS_Math::eval(leUserR2->text(), 0.0), 40);
    m_graphic->addVariable("$USERR3", RS_Math::eval(leUserR3->text(), 0.0), 40);
    m_graphic->addVariable("$USERR4", RS_Math::eval(leUserR4->text(), 0.0), 40);
    m_graphic->addVariable("$USERR5", RS_Math::eval(leUserR5->text(), 0.0), 40);

    const int row_count = twCustomVars->rowCount();

    QHash<QString, QString> newCustomVars;
    for (int i = 0; i < row_count; i++) {
        QString name = twCustomVars->item(i, 0)->text();
        QString value = twCustomVars->item(i, 1)->text();
        newCustomVars.insert(name, value);
    }
    m_graphic->replaceCustomVars(newCustomVars);
}

void QG_DlgOptionsDrawing::validateUnitsTab() const {
    // units:
    const RS2::Unit unit = selectedDrawingUnit();
    m_graphic->setUnit(unit);

    RS_Units::setCurrentDrawingUnits(unit);

    m_graphic->addVariable("$LUNITS", cbLengthFormat->currentIndex() + 1, 70);
    m_graphic->addVariable("$LUPREC", cbLengthPrecision->currentIndex(), 70);
    m_graphic->addVariable("$AUNITS", cbAngleFormat->currentIndex(), 70);
    m_graphic->addVariable("$AUPREC", cbAnglePrecision->currentIndex(), 70);

    // angles system
    bool ok{false};
    const double baseAngle = RS_Math::eval(leAngleBaseZero->text(), &ok);
    if (ok) {
        const double baseAngleRad = RS_Math::deg2rad(baseAngle);
        m_graphic->setAnglesBase(baseAngleRad);
    }
    const bool anglesCounterClockwise = rbAngleBasePositive->isChecked();
    m_graphic->setAnglesCounterClockwise(anglesCounterClockwise);
}

/**
 * Called when OK is clicked.
 */
void QG_DlgOptionsDrawing::validate() {
    const auto f = static_cast<RS2::LinearFormat>(cbLengthFormat->currentIndex());
    if (f == RS2::Engineering || f == RS2::Architectural) {
        if (static_cast<RS2::Unit>(cbUnit->currentIndex()) != RS2::Inch) {
            QMessageBox::warning(this, tr("Options"),
                                 tr("For the length formats 'Engineering' and 'Architectural', the " "unit must be set to Inch."));
            return;
        }
    }
    if (f == RS2::ArchitecturalMetric) {
        if (static_cast<RS2::Unit>(cbUnit->currentIndex()) != RS2::Meter) {
            QMessageBox::warning(this, tr("Options"),
                                 tr("For the length format 'Architectural (metric)', the " "unit must be set to Meter."));
            return;
        }
    }

    if (m_graphic != nullptr) {
        const auto lineTypes = pendingLineTypesInUnit(selectedDrawingUnit());
        for (std::size_t i = 0; i < lineTypes.size(); ++i) {
            const LC_LineType& entry = lineTypes[i];
            if (entry.pattern.empty() && !m_pendingLineTypes[i].descriptionOnly) {
                QMessageBox::warning(this, tr("Options"),
                                     tr("Line type '%1' is out of range in the selected drawing unit.")
                                         .arg(entry.name));
                return;
            }
        }
        // the Paper tab shows sizes in the new unit
        validateUnitsTab();
        validatePaperTab();
        validateGridTab();
        validateSplinesTab();

        // update all dimension and spline entities in the graphic to match the new settings:
        // update text position when text height or text gap changed
#ifdef ENABLE_LEGACY_DIMENSIONS_TAB
        _toRemove_validateDimsOld();
#endif
        validateDimensionsTab();
        for (const QString& name : m_pendingRemovals) {
            m_graphic->removeLineType(name);
        }
        // Renames go through temporary names, so one may take a name another
        // frees (B to C, then A to B) whatever order the hash gives them in.
        std::vector<std::pair<QString, QString>> stagedRenames;
        int counter = 0;
        for (auto it = m_pendingRenames.constBegin(); it != m_pendingRenames.constEnd(); ++it) {
            QString temporary;
            do {
                temporary = QStringLiteral("LC_RENAMING_%1").arg(++counter);
            } while (m_graphic->findLineType(temporary) != nullptr);
            if (m_graphic->renameLineType(it.key(), temporary)) {
                stagedRenames.emplace_back(temporary, it.value());
            }
        }
        for (const auto& step : stagedRenames) {
            m_graphic->renameLineType(step.first, step.second);
        }
        for (std::size_t i = 0; i < lineTypes.size(); ++i) {
            const LC_LineType& entry = lineTypes[i];
            const auto& pending = m_pendingLineTypes[i];
            if (pending.descriptionOnly) {
                m_graphic->redefineLineType(entry.name, entry.pattern, entry.description, false);
            } else if (m_graphic->findLineType(entry.name) == nullptr) {
                m_graphic->addLineType(new LC_LineType(entry));
            } else if (pending.replaces) {
                // The writer saves the table's definition over the record the
                // drawing's file had, so the new definition survives a save.
                m_graphic->redefineLineType(entry.name, entry.pattern, entry.description);
            }
        }
        m_pendingLineTypes.clear();
        m_pendingRemovals.clear();
        m_pendingRenames.clear();
        m_pendingNewKeys.clear();
        validatePointsTab();
        validateMetaTab();
        validateUserTab();

        // indicate graphic is modified and requires save
        m_graphic->setModified(true);
    }
    accept();
}

/**
 * Updates the length precision combobox
 */
void QG_DlgOptionsDrawing::updateLengthPrecision() const {
    const RS2::LinearFormat linearFormat = linearFormatFromUI(cbLengthFormat->currentIndex());
    updateLengthPrecisionCombobox(linearFormat, cbLengthPrecision);

    switch (linearFormat) {
        case RS2::Engineering:
        case RS2::Architectural: {
            cbUnit->setCurrentIndex(RS2::Inch);
            break;
        }
        case RS2::ArchitecturalMetric: {
            cbUnit->setCurrentIndex(RS2::Meter);
            break;
        }
        case RS2::Decimal: {
            const auto unit = static_cast<RS2::Unit>(cbUnit->currentIndex());
            if (unit == RS2::Foot || unit == RS2::Inch || unit == RS2::Microinch || unit == RS2::Mil || unit == RS2::Mile || unit ==
                RS2::Yard) {
                cbUnit->setCurrentIndex(RS2::Millimeter);
            }
            break;
        }
        default:
            break;
    }
}

/**
 * Updates the Dimension length precision combobox
 */
void QG_DlgOptionsDrawing::updateDimLengthPrecision() const {
    const RS2::LinearFormat linearFormat = linearFormatFromUI(cbDimLUnit->currentIndex());
    updateLengthPrecisionCombobox(linearFormat, cbDimDec);
}

void QG_DlgOptionsDrawing::updateLengthPrecisionCombobox(const RS2::LinearFormat unit, QComboBox* p) {
    p->clear();

    switch (unit) {
        // scientific
        case RS2::Scientific: {
            p->addItem("0E+01");
            p->addItem("0.0E+01");
            p->addItem("0.00E+01");
            p->addItem("0.000E+01");
            p->addItem("0.0000E+01");
            p->addItem("0.00000E+01");
            p->addItem("0.000000E+01");
            p->addItem("0.0000000E+01");
            p->addItem("0.00000000E+01");

            // fixme - which precision is default for which unit type? Is it related to drawing precision?
            p->setCurrentIndex(2);
            break;
        }
        case RS2::Decimal: {
            //   (0, 0.1, 0.01, ...)
            // precision list:
            for (int i = 0; i <= 8; i++) {
                p->addItem(QString("%1").arg(0.0, 0, 'f', i));
            }
            p->setCurrentIndex(2); // fixme - which precision is default for which unit type?
            break;
        }
        case RS2::Architectural: {
            p->addItem("0'-0\"");
            p->addItem("0'-0 1/2\"");
            p->addItem("0'-0 1/4\"");
            p->addItem("0'-0 1/8\"");
            p->addItem("0'-0 1/16\"");
            p->addItem("0'-0 1/32\"");
            p->addItem("0'-0 1/64\"");
            p->addItem("0'-0 1/128\"");

            p->setCurrentIndex(2); // fixme - which precision is default for which unit type?
            break;
        }
        case RS2::Engineering: {
            p->addItem("0'-0\"");
            p->addItem("0'-0.0\"");
            p->addItem("0'-0.00\"");
            p->addItem("0'-0.000\"");
            p->addItem("0'-0.0000\"");
            p->addItem("0'-0.00000\"");
            p->addItem("0'-0.000000\"");
            p->addItem("0'-0.0000000\"");
            p->addItem("0'-0.00000000\"");

            p->setCurrentIndex(2); // fixme - which precision is default for which unit type?
            break;
        }
        case RS2::Fractional: {
            p->addItem("0");
            p->addItem("0 1/2");
            p->addItem("0 1/4");
            p->addItem("0 1/8");
            p->addItem("0 1/16");
            p->addItem("0 1/32");
            p->addItem("0 1/64");
            p->addItem("0 1/128");

            p->setCurrentIndex(2); // fixme - which precision is default for which unit type?
            break;
        }
        case RS2::ArchitecturalMetric: {
            for (int i = 0; i <= 8; i++) {
                p->addItem(QString("%1").arg(0.0, 0, 'f', i));
            }

            p->setCurrentIndex(2); // fixme - which precision is default for which unit type?
            break;
        }
        default: LC_ERR << "QG_DlgOptionsDrawing::updateLengthPrecisionCombobox: error";
            break;
    }
}

/**
 * Updates the angle precision combobox
 */
void QG_DlgOptionsDrawing::updateAnglePrecision() const {
    const RS2::AngleFormat angleFormat = angleFormatFromUI(cbAngleFormat->currentIndex());
    updateAnglePrecisionCombobox(angleFormat, cbAnglePrecision);
}

/**
 * Updates the dimension angle precision combobox
 */
void QG_DlgOptionsDrawing::updateDimAnglePrecision() const {
    const RS2::AngleFormat angleFormat = angleFormatFromUI(cbDimAUnit->currentIndex());
    updateAnglePrecisionCombobox(angleFormat, cbDimADec);
}

/**
 * Updates the preview of unit display.
 */
void QG_DlgOptionsDrawing::updateUnitsPreview() const {
    QString prev = RS_Units::formatLinear(14.43112351, static_cast<RS2::Unit>(cbUnit->currentIndex()),
                                          static_cast<RS2::LinearFormat>(cbLengthFormat->currentIndex()),
                                          cbLengthPrecision->currentIndex());
    lLinear->setText(prev);

    prev = RS_Units::formatAngle(0.5327714, static_cast<RS2::AngleFormat>(cbAngleFormat->currentIndex()), cbAnglePrecision->currentIndex());
    lAngular->setText(prev);
}

/**
 * Updates the paper size. Called for initialisation as well as when the
 * paper format changes.
 */
void QG_DlgOptionsDrawing::updatePaperSize() const {
    const auto format = static_cast<RS2::PaperFormat>(cbPaperFormat->currentIndex());

    RS_Vector s; //paper size: width, height
    if (format == RS2::Custom) {
        s.x = RS_Math::eval(lePaperWidth->text());
        s.y = RS_Math::eval(lePaperHeight->text());
    }
    else {
        //display paper size according to current units
        s = RS_Units::convert(RS_Units::paperFormatToSize(format), RS2::Millimeter, static_cast<RS2::Unit>(cbUnit->currentIndex()));
    }

    if (rbLandscape->isChecked() != (s.x > s.y)) {
        std::swap(s.x, s.y);
    }

    lePaperWidth->blockSignals(true);
    lePaperWidth->setText(QString("%1").setNum(s.x, 'g', 5));
    lePaperWidth->blockSignals(false);

    lePaperHeight->blockSignals(true);
    lePaperHeight->setText(QString("%1").setNum(s.y, 'g', 5));
    lePaperHeight->blockSignals(false);

    if (RS2::Custom == cbPaperFormat->currentIndex()) {
        lePaperWidth->setEnabled(true);
        lePaperHeight->setEnabled(true);
    }
    else {
        lePaperWidth->setEnabled(false);
        lePaperHeight->setEnabled(false);
    }
    // the unit the sizes are in
    const QString unit = m_paperUnit == RS2::None ? QString() : QString(" (%1)").arg(RS_Units::unitToString(m_paperUnit));
    formatGroupBox->setTitle(tr("Format") + unit);
    marginsGroupBox->setTitle(tr("Margins") + unit);
    updateUnitsPreview();
    updatePaperPreview();
}

/**
 * Shows the paper size and margins in the unit chosen on the Units tab, the unit
 * OK applies them in. The paper keeps its size, as it does when the drawing's
 * unit changes.
 */
void QG_DlgOptionsDrawing::updatePaperUnit() {
    const auto unit = static_cast<RS2::Unit>(cbUnit->currentIndex());
    if (m_graphic == nullptr || unit == m_paperUnit) {
        return;
    }
    const auto convert = [this, unit](QLineEdit* edit) {
        return RS_Units::convert(RS_Math::eval(edit->text()), m_paperUnit, unit);
    };
    if (cbPaperFormat->currentIndex() == RS2::Custom) {
        lePaperWidth->setText(QString("%1").setNum(convert(lePaperWidth), 'g', 5));
        lePaperHeight->setText(QString("%1").setNum(convert(lePaperHeight), 'g', 5));
    }
    for (QLineEdit* margin : {leMarginLeft, leMarginTop, leMarginRight, leMarginBottom}) {
        margin->setText(QString::number(convert(margin)));
    }
    m_paperUnit = unit;
    updatePaperSize();
}

/**
 * Updates all unit labels that depend on the global unit.
 */
void QG_DlgOptionsDrawing::updateUnitLabels() {
    const auto u = static_cast<RS2::Unit>(cbUnit->currentIndex());
    const QString unitSign = RS_Units::unitToSign(u);
    const auto labels = {lDimUnit1, lDimUnit2, lDimUnit3, lDimUnit4, lDimUnit5, lDimUnit6, lDimUnit7};
    for (QLabel* unitLabel : labels) {
        unitLabel->setText(unitSign);
    }
    //have to update paper size when unit changes
    updatePaperSize();
}

/**
 * Updates paper preview with specified size and margins.
 */
void QG_DlgOptionsDrawing::updatePaperPreview() const {
    const auto paperWidthText = lePaperWidth->text();
    const auto paperHeightText = lePaperHeight->text();

    const double paperW = RS_Math::eval(paperWidthText);
    const double paperH = RS_Math::eval(paperHeightText);

    rbLandscape->blockSignals(true);
    if (paperW > paperH) {
        rbLandscape->setChecked(true);
    }
    else {
        rbPortrait->setChecked(true);
    }
    rbLandscape->blockSignals(false);
    /* Margins of preview are 5 px */
    int previewW = gvPaperPreview->width() - 10;
    int previewH = gvPaperPreview->height() - 10;
    double scale = qMin(previewW / paperW, previewH / paperH);
    // PR 11 — fallback (text parse failed) reads from the active layout
    // via activeLayoutMargins() so the preview reflects the same source
    // the read path above already populated.
    const auto previewMargins = m_graphic->activeLayoutMargins();
    const RS2::Unit previewUnit = m_graphic->getUnit();
    int lMargin = qRound(RS_Math::eval(leMarginLeft->text(), -1) * scale);
    if (lMargin < 0.0)
        lMargin = RS_Units::convert(previewMargins[0], RS2::Millimeter, previewUnit);
    int tMargin = qRound(RS_Math::eval(leMarginTop->text(), -1) * scale);
    if (tMargin < 0.0)
        tMargin = RS_Units::convert(previewMargins[1], RS2::Millimeter, previewUnit);
    int rMargin = qRound(RS_Math::eval(leMarginRight->text(), -1) * scale);
    if (rMargin < 0.0)
        rMargin = RS_Units::convert(previewMargins[2], RS2::Millimeter, previewUnit);
    int bMargin = qRound(RS_Math::eval(leMarginBottom->text(), -1) * scale);
    if (bMargin < 0.0)
        bMargin = RS_Units::convert(previewMargins[3], RS2::Millimeter, previewUnit);
    int printAreaW = qRound(paperW*scale) - lMargin - rMargin;
    int printAreaH = qRound(paperH*scale) - tMargin - bMargin;
    m_paperScene->clear();
    m_paperScene->setSceneRect(0, 0, qRound(paperW * scale), qRound(paperH * scale));
    m_paperScene->addRect(0, 0, qRound(paperW * scale), qRound(paperH * scale), QPen(Qt::black), QBrush(Qt::lightGray));
    m_paperScene->addRect(lMargin + 1, tMargin + 1, printAreaW - 1, printAreaH - 1, QPen(Qt::NoPen), QBrush(Qt::white));
}

void QG_DlgOptionsDrawing::resizeEvent(QResizeEvent* event) {
    if (m_graphic != nullptr) {
        updatePaperPreview();
        m_previewView->zoomAuto();
    }
    LC_Dialog::resizeEvent(event);
}

void QG_DlgOptionsDrawing::showEvent(QShowEvent* event) {
    updatePaperPreview();
    LC_Dialog::showEvent(event);
}

// fixme - sand - review and probably remove after investigating GridSpacingX setting
void QG_DlgOptionsDrawing::on_cbGridOn_toggled(const bool checked) const {
    rbIsoTop->setEnabled(checked);
    rbOrthogonalGrid->setEnabled(checked);
    rbIsoLeft->setEnabled(checked);
    rbIsoRight->setEnabled(checked);
    cbXSpacing->setEnabled(checked && rbOrthogonalGrid->isChecked());
    cbYSpacing->setEnabled(checked);
}

void QG_DlgOptionsDrawing::onLandscapeToggled(bool /*checked*/) {
    updatePaperSize();
}

void QG_DlgOptionsDrawing::disableXSpacing(const bool checked) const {
    if (checked) {
        cbXSpacing->setEnabled(false);
    }
}

void QG_DlgOptionsDrawing::enableXSpacing(const bool checked) const {
    if (checked) {
        cbXSpacing->setEnabled(true);
    }
}

void QG_DlgOptionsDrawing::onDimFxLonToggled(const bool checked) const {
    cbDimFxL->setEnabled(checked);
}

void QG_DlgOptionsDrawing::onRelSizeToggled([[maybe_unused]] bool checked) {
    //	RS_DEBUG->print(RS_Debug::D_ERROR,"QG_DlgOptionsDrawing::on_rbRelSize_toggled, checked = %d",checked);
    updateLPtSzUnits();
}

/*	Updates the text string for the point size units label  */
void QG_DlgOptionsDrawing::updateLPtSzUnits() const {
    //	RS_DEBUG->print(RS_Debug::D_ERROR,"QG_DlgOptionsDrawing::updateLPtSzUnits, rbRelSize->isChecked() = %d",rbRelSize->isChecked());
    if (rbRelSize->isChecked()) {
        lPtSzUnits->setText(QApplication::translate("QG_DlgOptionsDrawing", "Screen %", nullptr));
    }
    else {
        lPtSzUnits->setText(QApplication::translate("QG_DlgOptionsDrawing", "Dwg Units", nullptr));
    }
}

void QG_DlgOptionsDrawing::showInitialTab(const int tabIndex) const {
    if (tabIndex > 0) {
        tabWidget->setCurrentIndex(tabIndex);
    }
}

void QG_DlgOptionsDrawing::fillLinearUnitsCombobox(QComboBox* combobox) {
    QStringList unitList;
    unitList << tr("Scientific") << tr("Decimal") << tr("Engineering") << tr("Architectural") << tr("Fractional") << tr(
        "Architectural (metric)");

    combobox->insertItems(0, unitList);
}

void QG_DlgOptionsDrawing::fillAngleUnitsCombobox(QComboBox* combobox) {
    // init angle units combobox:
    QStringList aunitList;
    aunitList << tr("Decimal Degrees") << tr("Deg/min/sec") << tr("Gradians") << tr("Radians") << tr("Surveyor's units");
    combobox->insertItems(0, aunitList);
}

RS2::AngleFormat QG_DlgOptionsDrawing::angleFormatFromUI(const int currentIndex) {
    switch (currentIndex) {
        case 0:
            return RS2::DegreesDecimal;
        case 1:
            return RS2::DegreesMinutesSeconds;
        case 2:
            return RS2::Gradians;
        case 3:
            return RS2::Radians;
        case 4:
            return RS2::Surveyors;
        default:
            return RS2::DegreesDecimal;
    }
}

RS2::LinearFormat QG_DlgOptionsDrawing::linearFormatFromUI(const int currentIndex) {
    switch (currentIndex) {
        case 0:
            return RS2::Scientific;
        case 1:
            return RS2::Decimal;
        case 3:
            return RS2::Architectural;
        case 2:
            return RS2::Engineering;
        case 4:
            return RS2::Fractional;
        case 5:
            return RS2::ArchitecturalMetric;
        default: LC_ERR << QString("QG_DlgOptionsDrawing::linearFormatFromUI: error. Value: %1").arg(currentIndex);
            return RS2::Decimal;
    }
}

/**
 * Updates the angle precision combobox
 */
void QG_DlgOptionsDrawing::updateAnglePrecisionCombobox(const RS2::AngleFormat format, QComboBox* p) {
    const int index = p->currentIndex();
    p->clear();
    switch (format) {
        case RS2::DegreesDecimal: {
            for (int i = 0; i <= 8; i++) {
                p->addItem(QString("%1").arg(0.0, 0, 'f', i));
            }
            break;
        }
        case RS2::AngleFormat::DegreesMinutesSeconds: {
            p->addItem(QString("0%1").arg(QChar(0xB0)));
            p->addItem(QString("0%100'").arg(QChar(0xB0)));
            p->addItem(QString("0%100'00\"").arg(QChar(0xB0)));
            p->addItem(QString("0%100'00.0\"").arg(QChar(0xB0)));
            p->addItem(QString("0%100'00.00\"").arg(QChar(0xB0)));
            p->addItem(QString("0%100'00.000\"").arg(QChar(0xB0)));
            p->addItem(QString("0%100'00.0000\"").arg(QChar(0xB0)));
            break;
        }
        case RS2::AngleFormat::Gradians: {
            p->addItem("0g");
            p->addItem("0.0g");
            p->addItem("0.00g");
            p->addItem("0.000g");
            p->addItem("0.0000g");
            p->addItem("0.00000g");
            p->addItem("0.000000g");
            p->addItem("0.0000000g");
            p->addItem("0.00000000g");
            break;
        }
        case RS2::AngleFormat::Radians: {
            p->addItem("0r");
            p->addItem("0.0r");
            p->addItem("0.00r");
            p->addItem("0.000r");
            p->addItem("0.0000r");
            p->addItem("0.00000r");
            p->addItem("0.000000r");
            p->addItem("0.0000000r");
            p->addItem("0.00000000r");
            break;
        }
        case RS2::AngleFormat::Surveyors: {
            p->addItem("N 0d E");
            p->addItem("N 0d00' E");
            p->addItem("N 0d00'00\" E");
            p->addItem("N 0d00'00.0\" E");
            p->addItem("N 0d00'00.00\" E");
            p->addItem("N 0d00'00.000\" E");
            p->addItem("N 0d00'00.0000\" E");
            break;
        }
        default:
            break;
    }
    p->setCurrentIndex(index);
}

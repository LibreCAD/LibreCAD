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
#ifndef QG_DLGOPTIONSDRAWING_H
#define QG_DLGOPTIONSDRAWING_H

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>

#include <vector>

#include "lc_dialog.h"
#include "lc_dimstylepreviewgraphicview.h"
#include "lc_linfile.h"
#include "lc_linetype.h"
#include "ui_qg_dlgoptionsdrawing.h"

class LC_DimStyleTreeModel;
class QTreeWidgetItem;
class RS_Graphic;
class RS_Vector;

class QG_DlgOptionsDrawing : public LC_Dialog, public Ui::QG_DlgOptionsDrawing {
    Q_OBJECT
public:
    void connectPointsTab();
    void _to_remove_ConnectLegacyDimsTab();
    /// The index of the Line Types tab once the constructor has removed the legacy
    /// Dimensions tab, for actions that open the dialog on it.
    static constexpr int kLineTypesTabIndex = 4;
    /// The index of the Dimensions tab once the constructor has removed the legacy
    /// Dimensions tab, for actions that open the dialog on it.
    static constexpr int kDimensionsTabIndex = 3;
    explicit QG_DlgOptionsDrawing(QWidget* parent = nullptr);
    ~QG_DlgOptionsDrawing() override;
    void showInitialTab(int tabIndex) const;
    void setGraphic(RS_Graphic* g);
    /// Reads a line type file; false when the file cannot be opened.
    static bool readLineTypeFile(const QString& path, QByteArray& data);
    /// Writes exportable entries; leaves the file untouched if there are none.
    /// Returns false when the file cannot be written.
    static bool writeLineTypeFile(const QString& path,
                                  const std::vector<LC_LineType>& entries,
                                  std::vector<LC_LinFile::Issue>* issues);
    /// The drawing's own line types, with pending removals, renames and definitions applied.
    std::vector<LC_LineType> drawingLineTypes() const;
    /// Whether the definition still contains archived text or shape segments.
    bool drawingLineTypeHasComplexElements(const LC_LineType& entry) const;
    /// Stages new entries and replacements, with patterns expressed in the unit currently
    /// selected; the latest wins.
    void loadLineTypeEntries(const std::vector<LC_LineType>& entries, bool descriptionOnly = false);
    /// Drops a pending new entry or marks a table entry for removal.
    bool removeLineType(const QString& name);
    /// Renames a pending new entry or marks a table entry for renaming.
    bool renameLineType(const QString& oldName, const QString& newName, QString* error);
    /// Whether entries wait for OK to join the drawing.
    bool hasPendingLineTypes() const;
    static void fillLinearUnitsCombobox(QComboBox* combobox);
    static void fillAngleUnitsCombobox(QComboBox* combobox);
    static void updateLengthPrecisionCombobox(RS2::LinearFormat unit, QComboBox* p);
    static void updateAnglePrecisionCombobox(RS2::AngleFormat format, QComboBox* p);
    static RS2::AngleFormat angleFormatFromUI(int currentIndex);
    static RS2::LinearFormat linearFormatFromUI(int currentIndex);
protected
    slots :
    void languageChange();
    void validate();
    void updateLengthPrecision() const;
    void updateAnglePrecision() const;
    void updateUnitsPreview() const;
    void updatePaperSize() const;
    void updatePaperUnit();
    void updateUnitLabels();
    void updateDimLengthPrecision() const;
    void updateDimAnglePrecision() const;
    void updatePaperPreview() const;
    void onTabCurrentChanged(int index) const;
    void on_cbGridOn_toggled(bool checked) const;
    void onLandscapeToggled(bool checked);
    void onDimFxLonToggled(bool checked) const;
    void onRelSizeToggled(bool checked);
    void disableXSpacing(bool checked) const;
    void enableXSpacing(bool checked) const;

    void onDimStyleNew(bool checked);
    void expandStylesTree() const;
    void onDimStyleEdit(bool checked = false);
    void onDimStyleRename(bool checked);
    void onDimStyleRemove(bool checked);
    void onDimStyleExport(bool checked);
    void onDimStyleImport(bool checked);
    void updateActiveStyleLabel(const LC_DimStyleTreeModel* model) const;
    void onDimStyleSetDefault(bool checked);
    void updateActionButtons(const LC_DimStyleItem* item) const;
    void onDimCurrentChanged(const QModelIndex& current, const QModelIndex& previous);

    void onDimStylesListMenuRequested(const QPoint& pos);
    void onDimStyleDoubleClick();

    void onCustomVariableAdd(bool checked);
    void onCustomVariableDelete(bool checked);
    void reject() override;
protected:
    void setupPointsTab() const;
    void setupSplinesTab() const;
    void setupGridTab() const;
    void setupPaperTab();
    void setupMetaTab() const;
    void setupUserREditor(QLineEdit* edit, const QString& key) const;
    void setupUserTab() const;
    void _toRemoveSetupLegacyDimsTab(RS2::LinearFormat& linearFormat, int lunits, int luprec, int aunits, int auprec) const;
    LC_DimStyleTreeModel* getDimStylesModel() const;
    void doCreateDimStyle(const QString& newStyleName, LC_DimStyleTreeModel* model, const LC_DimStyleItem* styleItemBasedOn,
                          RS2::EntityType newDimType);
    void connectPaperTab();
    void connectUnitTab();
    void connectGridTab();
    void connectUserVarsTab();
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void updateLPtSzUnits() const;
    QString askForUniqueDimStyleName(const QString& caption, const QString& prompt, const QString& defaultText);
    void updateDimStylePreview(LC_DimStyle* dimStyle, LC_DimStyleTreeModel* model) const;

private:
    std::unique_ptr<QStringList> m_listPrec1;
    RS_Graphic* m_graphic{nullptr};
    // the unit of the paper size and margins on the Paper tab
    RS2::Unit m_paperUnit{RS2::None};
    QGraphicsScene* m_paperScene{nullptr};
    std::unique_ptr<RS_Vector> m_spacing;
    LC_DimStylePreviewGraphicView* m_previewView{nullptr};
    bool m_hasImportantModificationsToAskOnCancel = false;
    struct PendingLineType {
        LC_LineType entry;
        RS2::Unit unit;
        // Whether the entry was chosen over a definition the drawing had.
        bool replaces;
        bool descriptionOnly = false;
    };
    std::vector<PendingLineType> m_pendingLineTypes;
    QSet<QString> m_usedKeys;
    QSet<QString> m_pendingRemovals;
    QHash<QString, QString> m_pendingRenames;
    QSet<QString> m_pendingNewKeys;

    void init();
    void loadLineTypesFromFile();
    void exportLineTypes();
    void updateExportEnabled() const;
    void removeCurrentLineType();
    void renameCurrentLineType();
    void updateRowActions() const;
    void newLineType();
    void editLineType(const QTreeWidgetItem* item);
    void updateEditEnabled() const;
    bool isEditableItem(const QTreeWidgetItem* item) const;
    bool isUnusedDrawingItem(const QTreeWidgetItem* item) const;
    QString tableKeyForDisplayed(const QString& name) const;
    QString nameError(const QString& name, const QString& oldKey) const;
    int pendingIndex(const QString& name) const;
    RS2::Unit selectedDrawingUnit() const;
    std::vector<LC_LineType> pendingLineTypesInUnit(RS2::Unit unit) const;
    void prepareDimStyleItems(QList<LC_DimStyleItem*>& items) const;
    void collectStylesUsage(QMap<QString, int>& map) const;
    void setupDimStylesTab();
    void setupLineTypesTab() const;
    void setupVariablesTab() const;
    void _toRemove_validateDimsOld() const;
    bool validateDimensionsTab() const;
    bool validatePointsTab() const;
    void validateSplinesTab() const;
    void validateGridTab() const;
    void validatePaperTab() const;
    void validateMetaTab() const;
    void validateUserTab() const;
    void validateUnitsTab() const;
    QModelIndex getSelectedDimStyleIndex() const;
};

#endif

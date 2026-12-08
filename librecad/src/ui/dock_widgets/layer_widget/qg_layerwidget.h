/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2015 A. Stebich (librecad@mail.lordofbikes.de)
** Copyright (C) 2011 Rallaz (rallazz@gmail.com)
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
**
**
** This file is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 2 of the License, or
** (at your option) any later version.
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

#ifndef QG_LAYERWIDGET_H
#define QG_LAYERWIDGET_H

#include <QAbstractTableModel>
#include <QIcon>
#include <QList>

#include "lc_flexlayout.h"
#include "lc_graphicviewawarewidget.h"
#include "rs.h"
#include "rs_layerlistlistener.h"

class QListView;
class QTreeView;
class LC_MouseTrackingTableView;
class RS_Graphic;
class QItemSelection;
class RS_LayerList;
class RS_Layer;
class QG_ActionHandler;
class QLineEdit;
class RS_Document;
class RS_GraphicView;
class LC_ActionGroupManager;

/**
 * Implementation of a model to use in QG_LayerWidget
 */
class QG_LayerModel : public QAbstractItemModel {
public:
    enum Columns {
        COLUMN_VISIBLE,
        COLUMN_LOCKED,
        COLUMN_PRINT,
        COLUMN_CONSTRUCTION,
        COLUMN_COLOR_SAMPLE,
        COLUMN_NAME,
        COLUMN_LAST
    };

    // the default icon size
    constexpr static int ICONWIDTH = 21;

    explicit QG_LayerModel(QObject* parent = nullptr);
    ~QG_LayerModel() override = default;

    Qt::ItemFlags flags(const QModelIndex& index) const override {
        if (index.column() == COLUMN_NAME) {
            return Qt::ItemIsSelectable | Qt::ItemIsEnabled;
        }
        if (index.column() == COLUMN_LOCKED && !isLockAvailable(getLayer(index.row()))) {
            // the lock icon of a layer that cannot be locked is shown disabled, and takes no click
            return Qt::NoItemFlags;
        }
        return Qt::ItemIsEnabled;
    }

    int columnCount(const QModelIndex&/*parent*/) const override {
        return COLUMN_LAST;
    }

    int rowCount(const QModelIndex& parent) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QModelIndex parent(const QModelIndex& index) const override;
    QModelIndex index(int row, int column, const QModelIndex& parent = QModelIndex()) const override;
    void setLayerList(const RS_LayerList* ll);
    RS_Layer* getLayer(int row) const;
    QModelIndex getIndex(RS_Layer* lay) const;
    bool isLockAvailable(const RS_Layer* layer) const;

    RS_Layer* getActiveLayer() const {
        return m_activeLayer;
    }

    void setActiveLayer(RS_Layer* l) {
        m_activeLayer = l;
    }


private:
    QList<RS_Layer*> m_listLayer;
    /// the list the layers are of, to ask whether a layer can be locked; null if there is none
    const RS_LayerList* m_layers{nullptr};
    QIcon m_iconLayerVisible;
    QIcon m_iconLayerHidden;
    QIcon m_iconLayerDefreeze;
    QIcon m_iconLayerFreeze;
    QIcon m_iconLayerPrint;
    QIcon m_iconLayerNoPrint;
    QIcon m_iconLayerConstruction;
    QIcon m_iconLayerNoConstruction;
    RS_Layer* m_activeLayer{nullptr};
};

/**
 * This is the Qt implementation of a widget which can view a
 * layer list and provides a user interface for basic layer actions.
 */
class QG_LayerWidget : public LC_GraphicViewAwareWidget, public RS_LayerListListener {
    Q_OBJECT
public:
    QG_LayerWidget(LC_ActionGroupManager* actionGroupManager, const QG_ActionHandler* ah, QWidget* parent, const char* name = nullptr,
                   Qt::WindowFlags f = {});
    ~QG_LayerWidget() override = default;

    void updateWidget();
    void activateLayer(RS_Layer* layer, bool updateScroll = true) const;

    void layerActivated(RS_Layer* layer) override {
        activateLayer(layer);
    }
    /// another layer became current, as the current one was locked
    void activeLayerReplaced(RS_Layer* layer) override {
        activateLayer(layer);
    }

    void layerAdded(RS_Layer* layer) override;
    void layerEdited(RS_Layer*) override;
    void layerRemoved(RS_Layer*) override;
    /// the layers are about to be freed: drop the model's rows for them
    void layerListCleared() override {
        updateWidget();
    }
    /// the list is being destroyed: forget it and its drawing
    void layerListDestroyed() override;

    void layerToggled(RS_Layer*) override {
        updateWidget();
    }

    void layerToggledLock(RS_Layer*) override {
        updateWidget();
    }

    void layerToggledPrint(RS_Layer*) override {
        updateWidget();
    }

    void layerToggledConstruction(RS_Layer*) override {
        updateWidget();
    }

    QLineEdit* getMatchLayerName() const {
        return m_matchLayerName;
    }

    /**
     * @brief getActiveName
     * @return the name of the active layer
     */
    QString getActiveName() const;
    void setGraphicView(RS_GraphicView* gview) override;
    signals :
    void escape();

public
    slots :
    void slotActivated(const QModelIndex& layerIdx) const;
    void slotSelectionChanged(const QItemSelection& selected, const QItemSelection& deselected) const;
    void slotUpdateLayerList();
    void activateLayer(int row) const;
    /// Puts Lock all layers and Toggle layer lock in step with what the layer list would allow.
    void updateLockActions() const;

protected:
    void contextMenuEvent(QContextMenuEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void setLayerList(RS_LayerList* layerList, bool showByBlock);
    void updateFiltering();
    void addToolbarButton(LC_FlexLayout* layButtons, RS2::ActionType actionType);
    void addMenuItem(QMenu* contextMenu, RS2::ActionType actionType) const;
    void addEditMenuItem(QMenu* contextMenu, RS_Layer* layer) const;
    RS_Layer* layerOfContextMenu(const QContextMenuEvent* e) const;
    QLayout* getTopLevelLayout() const override;
private:
    RS_Graphic* m_graphic{nullptr};
    RS_LayerList* m_layerList = nullptr;
    bool m_showByBlock = false;
    QLineEdit* m_matchLayerName = nullptr;
    LC_MouseTrackingTableView* m_layerView = nullptr;
    QG_LayerModel* m_layerModel = nullptr;
    RS_Layer* m_lastLayer = nullptr;
    const QG_ActionHandler* m_actionHandler = nullptr;
    LC_ActionGroupManager* m_actionGroupManager{nullptr};
    void restoreSelections() const;
};

#endif

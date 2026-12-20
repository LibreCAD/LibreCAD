/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2015 A. Stebich (librecad@mail.lordofbikes.de)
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

#ifndef RS_LAYERLIST_H
#define RS_LAYERLIST_H

#include <QHash>
#include <QList>
#include <QSet>

#include "lc_trackedlistener.h"

class RS_Graphic;
class RS_Layer;
class RS_LayerListListener;

/**
 * A list of layers.
 *
 * @author Andrew Mustun
 */
class RS_LayerList {
public:
    /**
     * What a request to lock layers did to the current layer: a locked layer is not current, so
     * locking the current layer makes another layer current, or, when no other layer is unlocked,
     * is not done.
     */
    struct CurrentLayerLock {
        //! the current layer, when the request asked to lock it; else nullptr
        RS_Layer* m_asked{nullptr};
        //! the layer made current in its place; nullptr when it stayed current, and unlocked
        RS_Layer* m_replacement{nullptr};

        bool wasReplaced() const {return m_replacement != nullptr;}
    };

    explicit RS_LayerList(RS_Graphic* graphic = nullptr);
    virtual ~RS_LayerList();
    RS_LayerList(const RS_LayerList&) = delete;
    RS_LayerList& operator=(const RS_LayerList&) = delete;
    /**
     * @return Number of layers in the list.
     */
    unsigned int count() const {
        return m_layers.count();
    }

    /**
     * @return Layer at given position or NULL if i is out of range.
     */
    RS_Layer* at(const unsigned int i) const {
        return m_layers.at(i);
    }

    QList<RS_Layer*>::iterator begin();
    QList<RS_Layer*>::iterator end();
    QList<RS_Layer*>::const_iterator begin() const;
    QList<RS_Layer*>::const_iterator end() const;

    //! @return The active layer of NULL if no layer is activated.
    RS_Layer* getActive() const {
        return m_activeLayer;
    }

    void add(RS_Layer* layerToAdd);
    void edit(RS_Layer* layer, const RS_Layer& source);
    // Applies a simultaneous rename. Reject the entire batch on a duplicate
    // destination or foreign layer, before changing any names or references.
    bool renameLayers(const QHash<RS_Layer*, QString>& names);
    RS_Layer* find(const QString& name);
    int getIndex(const QString& name);
    int getIndex(RS_Layer* layer) const;
    //! O(1) membership test -- use this instead of getIndex(layer) >= 0 when
    //! only "is this pointer still in the list" is needed (the common case:
    //! validating a possibly-dangling RS_Layer* before dereferencing it).
    bool contains(RS_Layer* layer) const {
        return m_layerSet.contains(layer);
    }

    // whether the lock controls (icons, check box, Lock all) can lock: see RS_LayerList::canLock()
    bool canLock(const RS_Layer* layer) const;
    bool canToggleLock(const RS_Layer* layer) const;
    bool canLockAny(const QList<RS_Layer*>& layers) const;
    bool canLockAll() const;
    bool canToggleLockOfSelection() const;
    static QString lockUnavailableText();
    bool canRemove(const RS_Layer* layer) const;
    bool canRemoveChosen(const RS_Layer* layer) const;
    static QString removalRefusedText(const QString& layerName);
    static QString removalNoTakeoverText(const QString& layerName);

    void addListener(RS_LayerListListener* listener);
    void removeListener(RS_LayerListListener* listener);
    /// how many listeners are registered (a widget that is destroyed while attached must have unregistered)
    int listenerCount() const {return static_cast<int>(m_layerListListeners.size());}
    /**
     * Sets the layer lists modified status to 'm'.
     */
    void setModified(bool m);
    /**
     * @retval true The layer list has been modified.
     * @retval false The layer list has not been modified.
     */
    virtual bool isModified() const {
        return m_modified;
    }

    /**
     * @brief sort by layer names
     */
    void sort();
    void slotUpdateLayerList();
    friend std::ostream& operator <<(std::ostream& os, const RS_LayerList& l);
    void fireLayerToggled();
    void fireLayerEdited(RS_Layer* layer);

protected:
    void fireLayerAdded(RS_Layer* layer) const;
    void fireLayerActivated();
    void fireLayerRemoved(RS_Layer* layer) const;
    virtual void remove(RS_Layer* layerToRemove);

    void clear();

    bool activate(const QString& name, bool notify = false);
    bool activate(RS_Layer* layer, bool notify = false);
    bool canActivate(RS_Layer* layer) const;
    void setActive(RS_Layer* layer, bool notify = false);
    void restoreActive(RS_Layer* layer);
    void settleActiveLayer();
    RS_Layer* handOverCurrentLayer();
    void toggle(const QString& name);
    void toggle(RS_Layer* layer);
    CurrentLayerLock toggleLock(RS_Layer* layer);
    void togglePrint(RS_Layer* layer);
    void toggleConstruction(RS_Layer* layer);
    void freezeAll(bool freeze);
    CurrentLayerLock lockAll(bool lock);
    CurrentLayerLock toggleLockMulti(const QList<RS_Layer*>& layers);
    void togglePrintMulti(const QList<RS_Layer*>& layers);
    void toggleConstructionMulti(const QList<RS_Layer*>& layers);
    void toggleFreezeMulti(const QList<RS_Layer*>& layers);
    void setFreezeMulti(const QList<RS_Layer*>& layersEnable, const QList<RS_Layer*>& layersDisable);
    CurrentLayerLock setLockMulti(const QList<RS_Layer*>& layersToUnlock, const QList<RS_Layer*>& layersToLock);
    void setPrintMulti(const QList<RS_Layer*>& layersNoPrint, const QList<RS_Layer*>& layersPrint);
    void setConstructionMulti(const QList<RS_Layer*>& layersNoConstruction, const QList<RS_Layer*>& layersConstruction);

    friend class RS_Graphic;

private:
    void ensureActiveLayer();
    RS_Layer* bestLayerToActivate(const RS_Layer* except, bool allowLocked) const;
    CurrentLayerLock keepCurrentLayerUnlocked(bool wasLocked);
    CurrentLayerLock finishLockRequest(bool currentWasLocked);
    void fireActiveLayerReplaced();

    RS_Graphic* const m_graphic; // null for standalone lists
    //! layers in the graphic
    QList<RS_Layer*> m_layers;
    //! mirror of m_layers for O(1) contains(); kept in sync at every
    //! mutation point (add/remove/clear) -- sort() never changes membership.
    QSet<RS_Layer*> m_layerSet;
    //! m_layers by NFC-normalized name, for find(): exact while it has every
    //! layer and RS_Layer::nameChanges() is still m_indexedAt.
    QHash<QString, RS_Layer*> m_byName;
    unsigned m_indexedAt = 0;
    //! RS_Layer::nameChanges() when m_layers was last sorted: while it is the
    //! same, add() keeps the list sorted.
    unsigned m_sortedAt = 0;
    //! List of registered LayerListListeners
    LC_ListenerList<RS_LayerListListener, RS_LayerList> m_layerListListeners{this};
    RS_Layer* m_activeLayer = nullptr;
    /** Flag set if the layer list was modified and not yet saved. */
    bool m_modified = false;
};

#endif

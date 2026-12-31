/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2025 Dongxu Li (github.com/dxli)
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

#include "rs_entitycontainer.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <optional>
#include <map>
#include <limits>
#include <memory>
#include <stdexcept>
#include <unordered_set>
#include <vector>

#include "lc_containertraverser.h"
#include "lc_looputils.h"
#include "qg_dialogfactory.h"
#include "rs_block.h"
#include "rs_blocklist.h"
#include "rs_constructionline.h"
#include "rs_debug.h"
#include "rs_dialogfactory.h"
#include "rs_dimension.h"
#include "rs_document.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_information.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_layerlist.h"
#include "rs_line.h"
#include "rs_painter.h"
#include "rs_solid.h"
#include "rs_vector.h"
#include "lc_selectedset.h"

class RS_Dimension;

namespace {
    // the tolerance used to check topology of contours in hatching
    constexpr double CONTOUR_TOLERANCE = 1e-8;  // fixme - sand - to options?

    // For validate hatch contours, whether an entity in the contour is a closed
    // loop itself
    bool isClosedLoop(RS_Entity& entity) {
        switch (entity.rtti()) {
            case RS2::EntityCircle:
            // Sub containers are always closed
            case RS2::EntityContainer:
                return true;
            case RS2::EntityEllipse:
                return !static_cast<RS_Ellipse*>(&entity)->isArc();
            default:
                return false;
        }
    }

    // Find the nearest distance between the endpoints of an entity to a given point
    double endPointDistance(const RS_Vector& point, const RS_Entity& entity) {
        double distance = RS_MAXDOUBLE;
        entity.getNearestEndpoint(point, nullptr, &distance);
        return distance;
    }

    void clearSelectionBeforeDeletion(RS_Entity* entity) {
        if (entity == nullptr || !entity->getFlag(RS2::FlagSelected))
            return;
        if (RS_Document* document = entity->getDocument()) {
            document->unselect(entity);
        } else {
            entity->setSelectionFlag(false);
        }
    }
}

/**
 * Default constructor.
 *
 * @param parent
 * @param owner True if we own and also delete the entities.
 */
RS_EntityContainer::RS_EntityContainer(RS_EntityContainer* parent, const bool owner) : RS_Entity(parent) {
    m_autoDelete = owner;
    //    RS_DEBUG->print("RS_EntityContainer::RS_EntityContainer: "
    //                    "owner: %d", (int)owner);
    m_subContainer = nullptr;
    //autoUpdateBorders = true;
    m_entIdx = -1;
}

void RS_EntityContainer::OwnedReplacement::notify() {
    // Consume both lists before any reentrant callback. Retired documents
    // notify their own destruction now, after caller fields are published.
    auto retired=std::move(m_retired);
    auto changed=std::move(m_changed);
    retired.clear();
    for (const auto &entry:changed)
        if (!entry.documentLifetime.expired()) entry.selection->fireSelectionChanged();
}

RS_EntityContainer::OwnedReplacement RS_EntityContainer::replaceOwnedEntities(
        std::vector<std::unique_ptr<RS_Entity>> &&incoming, const RetiredDocumentPolicy policy) {
    return replaceOwnedEntities(std::move(incoming), policy, RetiredEntityPolicy::DestroyImmediately);
}

RS_EntityContainer::OwnedReplacement RS_EntityContainer::replaceOwnedEntities(
        std::vector<std::unique_ptr<RS_Entity>> &&incoming, const RetiredDocumentPolicy policy,
        const RetiredEntityPolicy entityPolicy) {
    const bool deferRetirement = policy == RetiredDocumentPolicy::Retire ||
                                 entityPolicy == RetiredEntityPolicy::Defer;
    if (!m_autoDelete) throw std::invalid_argument("Atomic owned replacement requires an owning container");
    if (incoming.size()>static_cast<std::size_t>(std::numeric_limits<qsizetype>::max()))
        throw std::length_error("Atomic owned replacement exceeds native list capacity");
    QList<RS_Entity*> prepared;
    prepared.reserve(static_cast<qsizetype>(incoming.size()));
    RS_Vector minimum(false), maximum(false);
    for (const auto &entity:incoming) {
        if (!entity||entity.get()==this||entity->getParent()!=nullptr)
            throw std::invalid_argument("Atomic owned replacement requires fresh unparented children");
        prepared.push_back(entity.get());
        if (entity->hasValidBorders()) {
            minimum=minimum.valid?RS_Vector::minimum(minimum,entity->getMin()):entity->getMin();
            maximum=maximum.valid?RS_Vector::maximum(maximum,entity->getMax()):entity->getMax();
        }
    }
    // Traverse exactly the owned retired subtree. A non-owning container is
    // itself retired, but its borrowed children survive its destruction.
    // Per-document sets also remove stale selection-list entries whose flags
    // were cleared elsewhere, before their pointed-to storage is destroyed.
    std::vector<RS_Entity*> oldNodes;
    for (auto *entity:std::as_const(m_entities)) if (entity) oldNodes.push_back(entity);
    // Qt's QHash insertion allocates inside noexcept on supported Qt builds.
    // Use the standard container here so a precommit allocation failure can
    // propagate to the caller without terminating the process.
    struct SelectionCandidates {
        RS_Document *document = nullptr;
        std::unordered_set<RS_Entity*> entities;
    };
    std::map<LC_SelectedSet*,SelectionCandidates> candidates;
    std::unordered_set<LC_SelectedSet*> retiredDomains;
    for (std::size_t i=0;i<oldNodes.size();++i) {
        auto *entity=oldNodes[i];
        // Classification must not call an overridable entity method: a callback
        // here could alter or destroy the tree while it is being prepared.
        if (auto *document=dynamic_cast<RS_Document*>(entity)) {
            if (policy == RetiredDocumentPolicy::Reject)
                throw std::invalid_argument("Atomic owned replacement cannot retire a document/selection domain");
            retiredDomains.insert(document->getSelection());
        }
        // A descendant may be selected explicitly in an enclosing document,
        // even across an intervening block/document selection domain. Remove
        // it from every such ancestor selection before its storage is retired.
        for (auto *ancestor=entity; ancestor; ancestor=ancestor->getParent()) {
            if (auto *document=dynamic_cast<RS_Document*>(ancestor)) {
                auto &candidate=candidates[document->getSelection()];
                candidate.document=document;
                candidate.entities.insert(entity);
            }
        }
        if (auto *container=dynamic_cast<RS_EntityContainer*>(entity);container&&container->isOwner())
            for (auto *child:*container) if (child) oldNodes.push_back(child);
    }
    struct SelectionChange {
        LC_SelectedSet *selection;
        std::weak_ptr<void> documentLifetime;
        LC_SelectedSet::PreparedRemoval prepared;
    };
    std::vector<SelectionChange> selections;
    selections.reserve(candidates.size());
    OwnedReplacement notification;notification.m_changed.reserve(candidates.size());
    if (deferRetirement)
        notification.m_retired.reserve(m_entities.size());
    for (const auto &entry:candidates)
        selections.push_back({entry.first,entry.second.document->watchLifetime(),
                              entry.first->prepareRemoval(entry.second.entities)});

    // Publish the prepared state without allocation or virtual callbacks.
    // Destructors run here only when immediate retirement was requested;
    // deferred retirement happens through the returned notification.
    for (auto &entry:selections)
        if (entry.selection->commitRemoval(std::move(entry.prepared)) &&
            retiredDomains.find(entry.selection) == retiredDomains.end())
            notification.m_changed.push_back({entry.selection,std::move(entry.documentLifetime)});
    for (auto *entity:oldNodes) entity->RS_Entity::setSelectionFlag(false);
    m_entities.swap(prepared);markEntityListChanged();m_entIdx=-1;m_subContainer=nullptr;
    for (auto &entity:incoming) { entity->setParent(this);entity.release(); }
    m_minV=minimum;m_maxV=maximum;
    for (auto *entity:std::as_const(prepared)) {
        if (deferRetirement && entity) {
            entity->setParent(nullptr);
            notification.m_retired.emplace_back(entity);
        } else {
            delete entity;
        }
    }
    return notification;
}

/**
 * Copy constructor: a deep copy.
 */
RS_EntityContainer::RS_EntityContainer(const RS_EntityContainer& other) : RS_EntityContainer(other, true) {
}

/**
 * Copies the container and, with copyChildren, its children: an owner clones
 * each child for the copy to own, a non-owner shares them.
 */
RS_EntityContainer::RS_EntityContainer(const RS_EntityContainer& other, const bool copyChildren)
    : RS_Entity{other}, m_autoUpdateBorders{other.m_autoUpdateBorders}, m_entIdx{-1}, m_autoDelete{other.m_autoDelete} {
    if (!copyChildren) {
        return;
    }
    // The destructor of this container is not called if a child clone or an
    // append throws during construction. Keep each new child owned until the
    // entire list has been copied, including the currently appended child.
    std::vector<std::unique_ptr<RS_Entity>> copies;
    if (m_autoDelete) copies.reserve(other.m_entities.size());
    m_entities.reserve(other.m_entities.size());
    for (RS_Entity* entity : std::as_const(other.m_entities)) {
        if (entity != nullptr && m_autoDelete) {
            auto copy = std::unique_ptr<RS_Entity>(entity->clone());
            copy->setParent(this);
            m_entities.append(copy.get());
            copies.push_back(std::move(copy));
        } else {
            m_entities.append(entity); // same positions as the original's
        }
    }
    for (auto& copy : copies) copy.release();
}

/**
 * Destructor.
 */
RS_EntityContainer::~RS_EntityContainer() {
    if (m_autoDelete) {
        while (!m_entities.isEmpty()) {
            delete m_entities.takeFirst();
        }
    }
    else {
        m_entities.clear();
    }
}

RS_Entity* RS_EntityContainer::clone() const {
    return new RS_EntityContainer(*this);
}

RS_Entity* RS_EntityContainer::cloneProxy() const {
    auto* ec = new RS_EntityContainer(*this, false);
    for (RS_Entity* entity : std::as_const(m_entities)) {
        if (entity != nullptr && m_autoDelete) {
            entity = entity->cloneProxy();
            entity->setParent(ec);
        }
        ec->m_entities.append(entity);
    }
    return ec;
}

void RS_EntityContainer::reparent(RS_EntityContainer* newParent) {
    RS_Entity::reparent(newParent);
    // Owned children stay children of this container, wherever it goes.
    if (m_autoDelete) {
        for (RS_Entity* e : std::as_const(m_entities)) {
            if (e != nullptr) {
                e->setParent(this);
            }
        }
    }
}

void RS_EntityContainer::clearDwgProvenance(const unsigned what) {
    RS_Entity::clearDwgProvenance(what);
    if (m_autoDelete) {
        for (RS_Entity* e : std::as_const(m_entities)) {
            if (e != nullptr) {
                e->clearDwgProvenance(what);
            }
        }
    }
}

void RS_EntityContainer::setVisible(const bool v) {
    RS_Entity::setVisible(v);

    // All sub-entities:
    for (const auto e : std::as_const(m_entities)) {
        if (e == nullptr) {
            continue;
        }
        e->setVisible(v);
    }
}

/**
 * @return Total length of all m_entities in this container.
 */
double RS_EntityContainer::getLength() const {
    double ret = 0.0;

    for (const RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        if (e->isVisible()) {
            const double length = e->getLength();
            if (std::signbit(length)) {
                ret = -1.0;
                break;
            }
            ret += length;
        }
    }

    return ret;
}

/**
 * Selects this entity.
 */
bool RS_EntityContainer::setSelected(const bool select) {
    // layer is locked:
    if (select && isLocked()) {
        return false;
    }
    RS_Entity::setSelectionFlag(select);
    const auto doc = getDocument();
    addToSelectionSet(select, doc);

    // All sub-entity's select:
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        if (e->isVisible()) {
            e->setSelectionFlag(select);
        }
    }
    return true;
}

bool RS_EntityContainer::doSelectInDocument(const bool select, RS_Document* doc) {
    if (select && isLocked()) {
        return false;
    }
    RS_Entity::setSelectionFlag(select);
    addToSelectionSet(select, doc);

    // All sub-entity's select:
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        if (e->isVisible()) {
            e->setSelectionFlag(select);
        }
    }
    return true;
}

void RS_EntityContainer::setSelectionFlag(const bool select) {
    // layer is locked:
    if (select && isLocked()) {
        return;
    }
    RS_Entity::setSelectionFlag(select);
    // All sub-entity's select:
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        if (e->isVisible()) {
            e->setSelectionFlag(select);
        }
    }
}

void RS_EntityContainer::setHighlighted(const bool on) {
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        e->setHighlighted(on);
    }
    RS_Entity::setHighlighted(on);
}

/**
 * Adds a entity to this container and updates the borders of this
 * entity-container if autoUpdateBorders is true.
 */
void RS_EntityContainer::addEntity(const RS_Entity* entity) {
    if (entity == nullptr) {
        return;
    }
    debugEntityAlreadyPresentExists(entity);
    const auto ent = const_cast<RS_Entity*>(entity);
    if (entity->rtti() == RS2::EntityImage || entity->rtti() == RS2::EntityHatch) {
        m_entities.prepend(ent);
    }
    else {
        m_entities.append(ent);
    }
    markEntityListChanged();
    adjustBordersIfNeeded(entity);
}

/**
 * Insert a entity at the end of entities list and updates the
 * borders of this entity-container if autoUpdateBorders is true.
 */
void RS_EntityContainer::appendEntity(RS_Entity* entity) {
    if (entity == nullptr) {
        return;
    }
    debugEntityAlreadyPresentExists(entity);
    m_entities.append(entity);
    markEntityListChanged();
    adjustBordersIfNeeded(entity);
}

/**
 * Insert a entity at the start of entities list and updates the
 * borders of this entity-container if autoUpdateBorders is true.
 */
void RS_EntityContainer::prependEntity(RS_Entity* entity) {
    if (entity == nullptr) {
        return;
    }
    debugEntityAlreadyPresentExists(entity);
    m_entities.prepend(entity);
    markEntityListChanged();
    adjustBordersIfNeeded(entity);
}

/**
 * Move a entity list in this container at the given position,
 * the borders of this entity-container if autoUpdateBorders is true.
 */
void RS_EntityContainer::moveEntity(const int index, QList<RS_Entity*>& entList) {
    if (entList.isEmpty()) {
        return;
    }
    int ci = 0; //current index for insert without invert order
    bool into = false;
    RS_Entity* mid = nullptr;
    if (index < 1) {
        ci = 0;
    }
    else if (index >= m_entities.size()) {
        ci = m_entities.size() - entList.size();
    }
    else {
        into = true;
        mid = m_entities.at(index);
    }

    for (int i = 0; i < entList.size(); ++i) {
        RS_Entity* e = entList.at(i);
        const bool ret = m_entities.removeOne(e);
        //if e not exist in entities list remove from entList
        if (!ret) {
            entList.removeAt(i);
        }
    }
    if (into) {
        ci = m_entities.indexOf(mid);
    }

    for (const auto e : entList) {
        m_entities.insert(ci++, e);
    }
    if (!entList.isEmpty()) markEntityListChanged();
}

void RS_EntityContainer::adjustBordersIfNeeded(const RS_Entity* entity) {
    if (m_autoUpdateBorders) {
        adjustBorders(entity);
    }
}

/**
 * Inserts a entity to this container at the given position and updates
 * the borders of this entity-container if autoUpdateBorders is true.
 */
void RS_EntityContainer::insertEntity(const int index, RS_Entity* entity) {
    if (entity == nullptr) {
        return;
    }
    debugEntityAlreadyPresentExists(entity);
    m_entities.insert(index, entity);
    markEntityListChanged();
    adjustBordersIfNeeded(entity);
}

/**
 * Removes an entity from this container and updates the borders of
 * this entity-container if autoUpdateBorders is true.
 */
bool RS_EntityContainer::removeEntity(RS_Entity* entity) {
    if (entity != nullptr) {
        const bool ret = m_entities.removeOne(entity);
        if (ret) {
            markEntityListChanged();
            // actually was contained in container
            const bool mayAffectBorders = entity->isVisible();
            // A selected child may be owned by a transient container such as
            // an expanded INSERT. Remove it from the document selection before
            // its storage is released, so selection never retains a dangling
            // entity pointer.
            clearSelectionBeforeDeletion(entity);
            if (m_autoDelete) {
                delete entity;
            }
            if (mayAffectBorders) {
                calculateBordersIfNeeded();
            }
        }
        return ret;
    }
    return false;
}

/**
 * Erases all entities in this container and resets the borders..
 */
void RS_EntityContainer::clear() {
    if (m_autoDelete) {
        while (!m_entities.isEmpty()) {
            RS_Entity* en = m_entities.takeFirst();
            markEntityListChanged(); // Selection listeners can observe each removal.
            clearSelectionBeforeDeletion(en);
            delete en;
        }
    }
    else if (!m_entities.isEmpty()) {
        m_entities.clear();
        markEntityListChanged();
    }
    resetBorders();
}

std::vector<std::unique_ptr<RS_Entity>> RS_EntityContainer::takeEntities() {
    std::vector<std::unique_ptr<RS_Entity>> taken;
    if (!m_entities.isEmpty()) markEntityListChanged();
    taken.reserve(static_cast<std::size_t>(m_entities.size()));
    for (RS_Entity* entity : std::as_const(m_entities)) {
        if (entity != nullptr) {
            entity->setParent(nullptr);
            taken.emplace_back(entity);
        }
    }
    m_entities.clear();
    resetBorders();
    return taken;
}

unsigned int RS_EntityContainer::count() const {
    return m_entities.size();
}

/**
 * Counts all entities (leaves of the tree).
 */
unsigned int RS_EntityContainer::countDeep() const {
    unsigned int c = 0;
    for (const auto t : *this) {
        if (t == nullptr) {
            continue;
        }
        c += t->countDeep();
    }
    return c;
}

/**
 * Adjusts the borders of this graphic (max/min values)
 */
void RS_EntityContainer::adjustBorders(const RS_Entity* entity) {
    //RS_DEBUG->print("RS_EntityContainer::adjustBorders");
    //resetBorders();

    if (entity != nullptr) {
        // make sure a container is not empty (otherwise the border
        //   would get extended to 0/0):
        if (!entity->isContainer() || entity->count() > 0) {
            const RS_Vector emin = entity->getMin();
            const RS_Vector emax = entity->getMax();
            if (!emin.valid || !emax.valid)
                return;
            m_minV = RS_Vector::minimum(emin, m_minV);
            m_maxV = RS_Vector::maximum(emax, m_maxV);
        }

        // Notify parents. The border for the parent might
        // also change TODO: Check for efficiency
        //if(parent) {
        //parent->adjustBorders(this);
        //}
    }
}

/**
 * Recalculates the borders of this entity container.
 */
void RS_EntityContainer::calculateBorders() {
    // fixme - sand verify that there are no not needed borders calculations!!!
    RS_DEBUG->print("RS_EntityContainer::calculateBorders");

    resetBorders();
    for (RS_Entity* e : *this) {
        if (e != nullptr && e->isVisible()) {
            e->calculateBorders();
            adjustBorders(e);
        }
    }

    RS_DEBUG->print("RS_EntityContainer::calculateBorders: size 1: %f,%f", getSize().x, getSize().y);

    if (!m_minV.valid || !m_maxV.valid || m_minV.x > m_maxV.x
            || m_minV.y > m_maxV.y || !std::isfinite(m_minV.x)
            || !std::isfinite(m_minV.y) || !std::isfinite(m_maxV.x)
            || !std::isfinite(m_maxV.y)) {
        m_minV = RS_Vector(false);
        m_maxV = RS_Vector(false);
    }

    RS_DEBUG->print("RS_EntityContainer::calculateBorders: size: %f,%f", getSize().x, getSize().y);
}

/**
 * Recalculates the borders of this entity container including
 * invisible entities.
 */
void RS_EntityContainer::forcedCalculateBorders() {
    resetBorders();
    for (RS_Entity* e : *this) {
        if (e == nullptr)
            continue;
        // INSERT overrides calculateBorders (origin-pin / empty expand). Prefer
        // that path over a blind recursive force that collapses empty children
        // back to (0,0) and inflates MDI resize scroll ranges.
        if (e->rtti() == RS2::EntityInsert) {
            e->calculateBorders();
        } else if (e->isContainer()) {
            const auto container = static_cast<RS_EntityContainer*>(e);
            container->forcedCalculateBorders();
        } else {
            e->calculateBorders();
        }
        adjustBorders(e);
    }

    if (!m_minV.valid || !m_maxV.valid || m_minV.x > m_maxV.x
            || m_minV.y > m_maxV.y || !std::isfinite(m_minV.x)
            || !std::isfinite(m_minV.y) || !std::isfinite(m_maxV.x)
            || !std::isfinite(m_maxV.y)) {
        m_minV = RS_Vector(false);
        m_maxV = RS_Vector(false);
    }
}

/**
 * Updates all Dimension entities in this container and / or
 * reposition their labels.
 *
 * @param autoText Automatically reposition the text label bool autoText=true
 */
int RS_EntityContainer::updateDimensions(const bool autoText) {
    RS_DEBUG->print("RS_EntityContainer::updateDimensions()");
    int updatedDimsCount = 0;

    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        if (e->isDeleted()) {
            continue;
        }
        if (e->rtti() == RS2::EntityDimLeader) {
            // updateDim() clears leaders; only their own update() rebuilds them.
            updatedDimsCount++;
            e->update();
        }
        else if (RS_Information::isDimension(e->rtti())) {
            const auto dimension = static_cast<RS_Dimension*>(e);
            // update and reposition label: honor the caller's autoText request
            // (update() alone leaves the dimension's own cached autoText flag,
            // from whenever it was last resolved, untouched).
            dimension->updateDim(autoText);
            updatedDimsCount++;
        }
        else if (e->isContainer()) {
            const auto container = static_cast<RS_EntityContainer*>(e);
            updatedDimsCount += container->updateDimensions(autoText);
        }
    }

    RS_DEBUG->print("RS_EntityContainer::updateDimensions() OK");
    return updatedDimsCount;
}

int RS_EntityContainer::updateVisibleDimensions(const bool autoText) {
    RS_DEBUG->print("RS_EntityContainer::updateVisibleDimensions()");
    int updatedDimsCount = 0;
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        if (e->isVisible()) {
            if (e->rtti() == RS2::EntityDimLeader) {
                e->update();
                updatedDimsCount++;
            }
            else if (RS_Information::isDimension(e->rtti())) {
                const auto dimension = static_cast<RS_Dimension*>(e);
                // update and reposition label:
                dimension->updateDim(autoText);
                updatedDimsCount++;
            }
            else if (e->isContainer()) {
                const auto container = static_cast<RS_EntityContainer*>(e);
                updatedDimsCount += container->updateVisibleDimensions(autoText);
            }
        }
    }

    RS_DEBUG->print("RS_EntityContainer::updateVisibleDimensions() OK");
    return updatedDimsCount;
}

/**
 * Updates all Insert entities in this container.
 */
void RS_EntityContainer::updateInserts() {
    const std::string idTypeId = std::to_string(getId()) + "/" + std::to_string(rtti());
    RS_DEBUG->print("RS_EntityContainer::updateInserts() ID/type: %s", idTypeId.c_str());

    for (RS_Entity* e : std::as_const(*this)) {
        //// Only update our own inserts and not inserts of inserts
        if (e != nullptr) {
            if (e->getId() != 0 && e->rtti() == RS2::EntityInsert /*&& e->getParent()==this*/) {
                static_cast<RS_Insert*>(e)->update();

                RS_DEBUG->print("RS_EntityContainer::updateInserts: updated ID/type: %s", idTypeId.c_str());
            }
            else if (e->isContainer()) {
                if (e->rtti() == RS2::EntityHatch) {
                    RS_DEBUG->print(RS_Debug::D_DEBUGGING, "RS_EntityContainer::updateInserts: skip hatch ID/type: %s", idTypeId.c_str());
                }
                else {
                    RS_DEBUG->print("RS_EntityContainer::updateInserts: update container ID/type: %s", idTypeId.c_str());

                    static_cast<RS_EntityContainer*>(e)->updateInserts();
                }
            }
            else {
                RS_DEBUG->print(RS_Debug::D_DEBUGGING, "RS_EntityContainer::updateInserts: skip entity ID/type: %s", idTypeId.c_str());
            }
        }
        RS_DEBUG->print("RS_EntityContainer::updateInserts() ID/type: %s", idTypeId.c_str());
    }
}

/**
 * Renames all inserts with name 'oldName' to 'newName'. This is
 *   called after a block was rename to update the inserts.
 */
void RS_EntityContainer::renameInserts(const QString& oldName, const QString& newName) {
    RS_DEBUG->print("RS_EntityContainer::renameInserts()");
    for (RS_Entity* e : std::as_const(m_entities)) {
        if (e == nullptr) {
            continue;
        }
        if (e->rtti() == RS2::EntityInsert) {
            auto* i = static_cast<RS_Insert*>(e);
            if (i->getName() == oldName) {
                i->setName(newName);
            }
        }
        if (e->isContainer()) {
            const auto container = static_cast<RS_EntityContainer*>(e);
            container->renameInserts(oldName, newName);
        }
    }
    RS_DEBUG->print("RS_EntityContainer::renameInserts() OK");
}

/**
 * Updates all Spline entities in this container.
 */
void RS_EntityContainer::updateSplines() {
    RS_DEBUG->print("RS_EntityContainer::updateSplines()");
    for (RS_Entity* e : *this) {
        //// Only update our own inserts and not inserts of inserts
        if (e->rtti() == RS2::EntitySpline || e->rtti() == RS2::EntityOffsetCurve) {
            e->update();
        }
        else if (e->isContainer() && e->rtti() != RS2::EntityHatch) {
            static_cast<RS_EntityContainer*>(e)->updateSplines();
        }
    }
    RS_DEBUG->print("RS_EntityContainer::updateSplines() OK");
}

/**
 * Updates the sub entities of this container.
 */
void RS_EntityContainer::update() {
    for (RS_Entity* e : *this) {
        e->update();
    }
}

void RS_EntityContainer::addRectangle(const RS_Vector& v0, const RS_Vector& v1) {
    addEntity(new RS_Line{this, v0, {v1.x, v0.y}});
    addEntity(new RS_Line{this, {v1.x, v0.y}, v1});
    addEntity(new RS_Line{this, v1, {v0.x, v1.y}});
    addEntity(new RS_Line{this, {v0.x, v1.y}, v0});
}

void RS_EntityContainer::addRectangle(const RS_Vector& v0, const RS_Vector& v1, const RS_Vector& v2, const RS_Vector& v3) {
    addEntity(new RS_Line(this, v0, v1));
    addEntity(new RS_Line(this, v1, v2));
    addEntity(new RS_Line(this, v2, v3));
    addEntity(new RS_Line(this, v3, v0));
}

/**
 * Returns the first entity or nullptr if this graphic is empty.
 * @param level
 */
RS_Entity* RS_EntityContainer::firstEntity(const RS2::ResolveLevel level) const {
    RS_Entity* e = nullptr;
    m_entIdx = -1;
    switch (level) {
        case RS2::ResolveNone: {
            if (!m_entities.isEmpty()) {
                m_entIdx = 0;
                return m_entities.first();
            }
            break;
        }
        case RS2::ResolveAllButInserts: {
            m_subContainer = nullptr;
            if (!m_entities.isEmpty()) {
                m_entIdx = 0;
                e = m_entities.first();
            }
            if (e != nullptr && e->isContainer() && e->rtti() != RS2::EntityInsert) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->firstEntity(level);
                // empty container:
                if (e == nullptr) {
                    m_subContainer = nullptr;
                    e = nextEntity(level);
                }
            }
            return e;
        }
        case RS2::ResolveAllButTextImage:
        case RS2::ResolveAllButTexts: {
            m_subContainer = nullptr;
            if (!m_entities.isEmpty()) {
                m_entIdx = 0;
                e = m_entities.first();
            }
            if (e != nullptr && e->isContainer() && e->rtti() != RS2::EntityText && e->rtti() != RS2::EntityMText) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->firstEntity(level);
                // empty container:
                if (e == nullptr) {
                    m_subContainer = nullptr;
                    e = nextEntity(level);
                }
            }
            return e;
        }
        case RS2::ResolveAll: {
            m_subContainer = nullptr;
            if (!m_entities.isEmpty()) {
                m_entIdx = 0;
                e = m_entities.first();
            }
            if (e != nullptr && e->isContainer()) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->firstEntity(level);
                // empty container:
                if (e == nullptr) {
                    m_subContainer = nullptr;
                    e = nextEntity(level);
                }
            }
            return e;
        }
    }
    return nullptr;
}

/**
 * Returns the last entity or \p nullptr if this graphic is empty.
 *
 * @param level \li \p 0 Groups are not resolved
 *              \li \p 1 (default) only Groups are resolved
 *              \li \p 2 all Entity Containers are resolved
 */
RS_Entity* RS_EntityContainer::lastEntity(const RS2::ResolveLevel level) const {
    RS_Entity* e = nullptr;
    if (m_entities.empty()) {
        return nullptr;
    }
    m_entIdx = m_entities.size() - 1;
    switch (level) {
        case RS2::ResolveNone: {
            if (!m_entities.isEmpty()) {
                return m_entities.last();
            }
            break;
        }
        case RS2::ResolveAllButInserts: {
            if (!m_entities.isEmpty()) {
                e = m_entities.last();
            }
            m_subContainer = nullptr;
            if (e != nullptr && e->isContainer() && e->rtti() != RS2::EntityInsert) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->lastEntity(level);
            }
            return e;
        }
        case RS2::ResolveAllButTextImage:
        case RS2::ResolveAllButTexts: {
            if (!m_entities.isEmpty()) {
                e = m_entities.last();
            }
            m_subContainer = nullptr;
            if (e != nullptr && e->isContainer() && e->rtti() != RS2::EntityText && e->rtti() != RS2::EntityMText) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->lastEntity(level);
            }
            return e;
        }
        case RS2::ResolveAll: {
            if (!m_entities.isEmpty()) {
                e = m_entities.last();
            }
            m_subContainer = nullptr;
            if (e != nullptr && e->isContainer()) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->lastEntity(level);
            }
            return e;
        }
    }
    return nullptr;
}

/**
 * Returns the next entity or container or \p nullptr if the last entity
 * returned by \p next() was the last entity in the container.
 */
RS_Entity* RS_EntityContainer::nextEntity(const RS2::ResolveLevel level) const {
    //set entIdx pointing in next entity and check if is out of range
    ++m_entIdx;
    switch (level) {
        case RS2::ResolveNone: {
            if (m_entIdx < m_entities.size()) {
                return m_entities.at(m_entIdx);
            }
            break;
        }
        case RS2::ResolveAllButInserts: {
            RS_Entity* e = nullptr;
            if (m_subContainer != nullptr) {
                e = m_subContainer->nextEntity(level);
                if (e != nullptr) {
                    --m_entIdx; //return a sub-entity, index not advanced
                    return e;
                }
                if (m_entIdx < m_entities.size()) {
                    e = m_entities.at(m_entIdx);
                }
            }
            else {
                if (m_entIdx < m_entities.size()) {
                    e = m_entities.at(m_entIdx);
                }
            }
            if (e != nullptr && e->isContainer() && e->rtti() != RS2::EntityInsert) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->firstEntity(level);
                // empty container:
                if (e == nullptr) {
                    m_subContainer = nullptr;
                    e = nextEntity(level);
                }
            }
            return e;
        }
        case RS2::ResolveAllButTextImage:
        case RS2::ResolveAllButTexts: {
            RS_Entity* e = nullptr;
            if (m_subContainer != nullptr) {
                e = m_subContainer->nextEntity(level);
                if (e != nullptr) {
                    --m_entIdx; //return a sub-entity, index not advanced
                    return e;
                }
                if (m_entIdx < m_entities.size()) {
                    e = m_entities.at(m_entIdx);
                }
            }
            else {
                if (m_entIdx < m_entities.size()) {
                    e = m_entities.at(m_entIdx);
                }
            }
            if (e != nullptr && e->isContainer() && e->rtti() != RS2::EntityText && e->rtti() != RS2::EntityMText) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->firstEntity(level);
                // empty container:
                if (e == nullptr) {
                    m_subContainer = nullptr;
                    e = nextEntity(level);
                }
            }
            return e;
        }
        case RS2::ResolveAll: {
            RS_Entity* e = nullptr;
            if (m_subContainer != nullptr) {
                e = m_subContainer->nextEntity(level);
                if (e != nullptr) {
                    --m_entIdx; //return a sub-entity, index not advanced
                    return e;
                }
                if (m_entIdx < m_entities.size()) {
                    e = m_entities.at(m_entIdx);
                }
            }
            else {
                if (m_entIdx < m_entities.size()) {
                    e = m_entities.at(m_entIdx);
                }
            }
            if (e != nullptr && e->isContainer()) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->firstEntity(level);
                // empty container:
                if (e == nullptr) {
                    m_subContainer = nullptr;
                    e = nextEntity(level);
                }
            }
            return e;
        }
    }
    return nullptr;
}

/**
 * Returns the prev entity or container or \p nullptr if the last entity
 * returned by \p prev() was the first entity in the container.
 */
RS_Entity* RS_EntityContainer::prevEntity(const RS2::ResolveLevel level) const {
    //set entIdx pointing in prev entity and check if is out of range
    --m_entIdx;
    switch (level) {
        case RS2::ResolveNone: {
            if (m_entIdx >= 0) {
                return m_entities.at(m_entIdx);
            }
            break;
        }
        case RS2::ResolveAllButInserts: {
            RS_Entity* e = nullptr;
            if (m_subContainer != nullptr) {
                e = m_subContainer->prevEntity(level);
                if (e != nullptr) {
                    return e;
                }
                if (m_entIdx >= 0) {
                    e = m_entities.at(m_entIdx);
                }
            }
            else {
                if (m_entIdx >= 0) {
                    e = m_entities.at(m_entIdx);
                }
            }
            if (e != nullptr && e->isContainer() && e->rtti() != RS2::EntityInsert) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->lastEntity(level);
                // empty container:
                if (e == nullptr) {
                    m_subContainer = nullptr;
                    e = prevEntity(level);
                }
            }
            return e;
        }
        case RS2::ResolveAllButTextImage:
        case RS2::ResolveAllButTexts: {
            RS_Entity* e = nullptr;
            if (m_subContainer != nullptr) {
                e = m_subContainer->prevEntity(level);
                if (e != nullptr) {
                    return e;
                }
                if (m_entIdx >= 0) {
                    e = m_entities.at(m_entIdx);
                }
            }
            else {
                if (m_entIdx >= 0) {
                    e = m_entities.at(m_entIdx);
                }
            }
            if (e != nullptr && e->isContainer() && e->rtti() != RS2::EntityText && e->rtti() != RS2::EntityMText) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->lastEntity(level);
                // empty container:
                if (e == nullptr) {
                    m_subContainer = nullptr;
                    e = prevEntity(level);
                }
            }
            return e;
        }
        case RS2::ResolveAll: {
            RS_Entity* e = nullptr;
            if (m_subContainer != nullptr) {
                e = m_subContainer->prevEntity(level);
                if (e != nullptr) {
                    ++m_entIdx; //return a sub-entity, index not advanced
                    return e;
                }
                if (m_entIdx >= 0) {
                    e = m_entities.at(m_entIdx);
                }
            }
            else {
                if (m_entIdx >= 0) {
                    e = m_entities.at(m_entIdx);
                }
            }
            if (e != nullptr && e->isContainer()) {
                m_subContainer = static_cast<RS_EntityContainer*>(e);
                e = m_subContainer->lastEntity(level);
                // empty container:
                if (e == nullptr) {
                    m_subContainer = nullptr;
                    e = prevEntity(level);
                }
            }
            return e;
        }
    }
    return nullptr;
}

/**
 * @return Entity at the given index or nullptr if the index is out of range.
 */
RS_Entity* RS_EntityContainer::entityAt(const int index) const {
    if (m_entities.size() > index && index >= 0) {
        return m_entities.at(index);
    }
    return nullptr;
}

void RS_EntityContainer::setEntityAt(const int index, RS_Entity* en) {
    if (m_autoDelete && (m_entities.at(index) != nullptr)) {
        clearSelectionBeforeDeletion(m_entities.at(index));
        delete m_entities.at(index);
    }
    debugEntityAlreadyPresentExists(en);
    m_entities[index] = en;
    markEntityListChanged();
}

/**
 * Finds the given entity and makes it the current entity if found.
 */
int RS_EntityContainer::findEntity(const RS_Entity* const entity) {
    m_entIdx = m_entities.indexOf(const_cast<RS_Entity*>(entity));
    return m_entIdx;
}

int RS_EntityContainer::findEntityIndex(const RS_Entity* const entity) const {
    auto* const key = const_cast<RS_Entity*>(entity);
    // Borrowed lists may repeat pointers. Always return the first occurrence.
    if (!isOwner() || !key) return m_entities.indexOf(key);
    // Owned entities occur once. Resume at the last hit for selections in drawing order.
    int index = m_entities.indexOf(key, m_lookupHint);
    if (index < 0 && m_lookupHint > 0) {
        index = m_entities.indexOf(key);
    }
    if (index >= 0) {
        m_lookupHint = index;
    }
    return index;
}

bool  RS_EntityContainer::areNeighborsEntities(RS_Entity const *const  e1, RS_Entity const *const  e2) const {
   return abs(m_entities.indexOf(const_cast<RS_Entity *>(e1)) - m_entities.indexOf(const_cast<RS_Entity *>(e2))) <= 1;
}

/**
 * @return The point which is closest to 'coord'
 * (one of the vertices)
 */
RS_Vector RS_EntityContainer::doGetNearestEndpoint(const RS_Vector& coord, double* dist, RS_Entity** entity) const {
    double minDist = RS_MAXDOUBLE; // minimum measured distance
    double curDist = 0.; // currently measured distance
    RS_Vector closestPoint(false); // closest found endpoint
    RS_Entity* closestEntity {nullptr};

    // fixme - actually, there could be improvement for snapping - by takind into consideration only entities within visual area
    for (const RS_Entity* en : *this) {
        if (en != nullptr && en->getId() != 0 && en->isVisible()) {
            const auto parent = en->getParent();
            bool checkForEndpoint = true;
            if (parent != nullptr) {
                checkForEndpoint = !parent->ignoredOnModification();
            }
            if (checkForEndpoint) {
                //no end point for Insert, text, Dim
                RS_Entity* closestCandidate = nullptr;
                const RS_Vector point = en->getNearestEndpoint(coord, &closestCandidate, &curDist);
                if (point.valid && curDist < minDist) {
                    closestPoint = point;
                    closestEntity = closestCandidate;
                    minDist = curDist;
                    if (dist != nullptr) {
                        *dist = minDist;
                    }
                }
            }
        }
    }
    if (entity != nullptr) {
        *entity = closestEntity;
    }
    return closestPoint;
}

/**
 * @return The point which is closest to 'coord'
 * (one of the vertices)
 */
RS_Vector RS_EntityContainer::obtainNearestEndpoint(const RS_Vector& coord, double* dist, RS_Entity** pEntity) const {
    double minDist = RS_MAXDOUBLE; // minimum measured distance
    double curDist; // currently measured distance
    RS_Vector closestPoint(false); // closest found endpoint

    for (const auto en : m_entities) {
        if (en == nullptr) {
            continue;
        }
        if (en->getParent() == nullptr || !en->getParent()->ignoredOnModification()) {
            //no end point for Insert, text, Dim
            //            std::cout<<"find nearest for entity "<<i0<<std::endl;
            const RS_Vector point = en->getNearestEndpoint(coord, nullptr, &curDist);
            if (point.valid && curDist < minDist) {
                closestPoint = point;
                minDist = curDist;
                if (dist != nullptr) {
                    *dist = minDist;
                }
                if (pEntity != nullptr) {
                    *pEntity = en;
                }
            }
        }
    }
    return closestPoint;
}

RS_Vector RS_EntityContainer::doGetNearestPointOnEntity(const RS_Vector& coord, const bool onEntity, double* dist, RS_Entity** entity) const {
    RS_Vector point(false);
    if (dist != nullptr) {
        *dist = RS_MAXDOUBLE; // an output only, not the distance to report for images
    }
    const RS_Entity *en = getNearestEntity(coord, dist, RS2::ResolveNone);
    // Issue #2670: A container that overrides getDistanceToPoint() for hit-testing (e.g.
    // RS_Hatch reporting a solid-fill hit) can return itself as the nearest
    // entity. Recursing into such a self-reference loops forever and overflows
    // the stack (crash observed when snapping inside a filled hatch), so only
    // descend into a genuine child entity.
    // Null parent (orphan / mid-import / dummy container): treat as snap-eligible,
    // matching obtainNearestEndpoint's ignoredOnModification guard. Never
    // dereference getParent() without a null check (SIGSEGV on hover/snap).
    if (en && en != this && en->isVisible()
        && (en->getParent() == nullptr || !en->getParent()->ignoredSnap())) {
        point = en->getNearestPointOnEntity(coord, onEntity, dist, entity);
    }
    return point;
}

RS_Vector RS_EntityContainer::doGetNearestCenter(const RS_Vector& coord, double* dist, RS_Entity** centerEntity) const {
    double minDist = RS_MAXDOUBLE; // minimum measured distance
    double curDist = RS_MAXDOUBLE; // currently measured distance
    RS_Vector closestPoint(false); // closest found endpoint
    RS_Entity* closestCenterEntity{nullptr};

    for (const auto en : m_entities) {
        if (en != nullptr && en->getId() != 0 && en->isVisible()
            && (en->getParent() == nullptr || !en->getParent()->ignoredSnap())) {
            //no center point for spline, text, Dim
            RS_Entity* centerEnt;
            const RS_Vector point = en->getNearestCenter(coord, &curDist, &centerEnt);
            if (point.valid && curDist < minDist) {
                closestPoint = point;
                closestCenterEntity = centerEnt;
                minDist = curDist;
            }
        }
    }
    if (dist != nullptr) {
        *dist = minDist;
    }
    if (centerEntity != nullptr) {
        *centerEntity = closestCenterEntity;
    }
    return closestPoint;
}

/** @return the nearest of equidistant middle points of the line. */

RS_Vector RS_EntityContainer::doGetNearestMiddle(const RS_Vector& coord, double* dist, const int middlePoints) const {
    double minDist = RS_MAXDOUBLE; // minimum measured distance
    double curDist = RS_MAXDOUBLE; // currently measured distance
    RS_Vector closestPoint(false); // closest found endpoint

    for (const auto en : m_entities) {
        if (en != nullptr && en->isVisible()
            && (en->getParent() == nullptr || !en->getParent()->ignoredSnap())) {
            //no midle point for spline, text, Dim
            const RS_Vector point = en->getNearestMiddle(coord, &curDist, middlePoints);
            if (point.valid && curDist < minDist) {
                closestPoint = point;
                minDist = curDist;
            }
        }
    }
    if (dist != nullptr) {
        *dist = minDist;
    }
    return closestPoint;
}

RS_Vector RS_EntityContainer::doGetNearestDist(const double distance, const RS_Vector& coord, double* dist) const {
    const RS_Entity* closestEntity = getNearestEntity(coord, nullptr, RS2::ResolveNone);
    return (closestEntity != nullptr) ? closestEntity->getNearestDist(distance, coord, dist) : RS_Vector{false};
}

/**
 * @return The intersection which is closest to 'coord'
 */
RS_Vector RS_EntityContainer::getNearestIntersection(const RS_Vector& coord, double* dist, RS_Entity** entity, RS_Entity** otherEntity) const {
    double minDist = RS_MAXDOUBLE; // minimum measured distance
    RS_Vector closestPoint(false); // closest found endpoint
    const RS_Entity* closestEntity = getNearestEntity(coord, nullptr, RS2::ResolveAllButTextImage);

    if (closestEntity != nullptr) {
        // fixme - sand - why not via traverser?
        for (const RS_Entity* en = firstEntity(RS2::ResolveAllButTextImage); en != nullptr; en = nextEntity(RS2::ResolveAllButTextImage)) {
            const auto parent = en->getParent();
            bool ignoredSnap = false;
            if (parent != nullptr) {
                // may be null in block editing?
                ignoredSnap = parent->ignoredSnap();
            }
            if (!en->isVisible() || ignoredSnap) {
                continue;
            }

            RS_VectorSolutions sol = RS_Information::getIntersection(closestEntity, en, true);
            double curDist = RS_MAXDOUBLE; // currently measured distance
            const RS_Vector point = sol.getClosest(coord, &curDist, nullptr);
            if (sol.getNumber() > 0 && curDist < minDist) {
                closestPoint = point;
                minDist = curDist;
                if (entity != nullptr) {
                    *entity = const_cast<RS_Entity*>(closestEntity);
                }
                if (otherEntity != nullptr) {
                    *otherEntity = const_cast<RS_Entity*>(en);
                }
            }
        }
    }
    if ((dist != nullptr) && closestPoint.valid) {
        *dist = minDist;
    }
    return closestPoint;
}

RS_Vector RS_EntityContainer::getNearestVirtualIntersection(const RS_Vector& coord, const double angle, double* dist) const {
    const RS_Entity* closestEntity = getNearestEntity(coord, nullptr, RS2::ResolveAllButTextImage);
    if (closestEntity != nullptr) {
        const RS_Vector second_coord{angle};
        const RS_ConstructionLineData data(coord, coord + second_coord);
        const auto line = RS_ConstructionLine(nullptr, data);

        const RS_VectorSolutions sol = RS_Information::getIntersection(closestEntity, &line, true);
        if (sol.getVector().empty()) {
            return coord;
        }
        return sol.getClosest(coord, dist, nullptr);
    }
    return coord;
}

RS_Vector RS_EntityContainer::doGetNearestRef(const RS_Vector& coord, double* dist) const {
    double minDist = RS_MAXDOUBLE; // minimum measured distance
    double curDist; // currently measured distance
    RS_Vector closestPoint(false); // closest found endpoint

    for (const RS_Entity* en : *this) {
        if (en == nullptr) {
            continue;
        }
        if (en->isVisible()) {
            const RS_Vector point = en->getNearestRef(coord, &curDist);
            if (point.valid && curDist < minDist) {
                closestPoint = point;
                minDist = curDist;
                if (dist != nullptr) {
                    *dist = minDist;
                }
            }
        }
    }
    return closestPoint;
}

RS_Vector RS_EntityContainer::doGetNearestSelectedRef(const RS_Vector& coord, double* dist) const {
    const RefInfo info = getNearestSelectedRefInfo(coord, dist);
    return info.ref;
}

RS_EntityContainer::RefInfo RS_EntityContainer::getNearestSelectedRefInfo(const RS_Vector& coord, double* dist) const {
    double minDist = RS_MAXDOUBLE; // minimum measured distance
    RS_Vector closestPoint(false); // closest found endpoint
    RS_Entity* closestPointEntity = nullptr;

    for (RS_Entity* en : *this) {
        if (en == nullptr) {
            continue;
        }
        // fixme - sand - iteration of ver all entities
        if (en->isVisible() && en->isSelected() && !en->isParentSelected()) {
            // fixme - SELECTION - selection collection!
            double curDist = 0.; // currently measured distance
            const RS_Vector point = en->getNearestSelectedRef(coord, &curDist);
            if (point.valid && curDist < minDist) {
                closestPoint = point;
                closestPointEntity = en;
                minDist = curDist;
                if (dist != nullptr) {
                    *dist = minDist;
                }
            }
        }
    }
    const RefInfo result{closestPoint, closestPointEntity};
    return result;
}

namespace {
    // ResolveAllButTextImage looks for an entity to intersect: images (bug#426) and text have no
    // intersections. On-entity snapping (ResolveAllButTexts) never lands on text either, and
    // measuring text would walk every glyph.
    bool isSkippedAt(const RS2::EntityType type, const RS2::ResolveLevel level) {
        return (level == RS2::ResolveAllButTextImage && (type == RS2::EntityImage || RS2::isTextEntity(type)))
            || (level == RS2::ResolveAllButTexts && RS2::isTextEntity(type));
    }

    // Whether a construction line lies in the container, other than in the block references it holds.
    bool holdsConstructionLine(const RS_EntityContainer& container) {
        return std::any_of(container.begin(), container.end(), [](const RS_Entity* entity) {
            if (entity == nullptr) {
                return false;
            }
            switch (entity->rtti()) {
                case RS2::EntityConstructionLine:
                    return true;
                // a block reference shows a block definition, and each definition is checked on its own
                case RS2::EntityInsert:
                    return false;
                default:
                    return entity->isContainer() && holdsConstructionLine(static_cast<const RS_EntityContainer&>(*entity));
            }
        });
    }

    /**
     * Tells from cached borders, without measuring any geometry, when an entity of a drawing lies
     * farther from a point than a distance. RS_Entity::getDistanceToPoint() never reports less than
     * the distance to the borders, or to the center of an atomic entity (selection by center point),
     * except for construction lines and lines on a construction layer, which reach past their
     * borders. Containers are searched for those only when the drawing has a construction layer or a
     * block definition holding a construction line.
     */
    class DistanceLowerBound {
    public:
        explicit DistanceLowerBound(const RS_EntityContainer& drawing) : m_graphic{drawing.getGraphic()} {
            const RS_LayerList* layers = m_graphic != nullptr ? m_graphic->getLayerList() : nullptr;
            m_constructionLayers = layers == nullptr || std::any_of(layers->begin(), layers->end(), [](const RS_Layer* layer) {
                return layer != nullptr && layer->isConstruction();
            });
        }

        // whether entity.getDistanceToPoint(coord) is certainly larger than distance
        bool exceeds(const RS_Entity& entity, const RS_Vector& coord, const double distance) const {
            const RS_Vector min = entity.getMin();
            const RS_Vector max = entity.getMax();
            // unknown, reset or non-finite borders bound nothing
            if (!coord.valid || !min.valid || !max.valid || !(min.x <= max.x && min.y <= max.y)
                || !std::isfinite(min.x + min.y + max.x + max.y)) {
                return false;
            }
            // the slack absorbs rounding, so an entity measured exactly as far away is never skipped
            const double limit = distance + RS_TOLERANCE + 1e-12 * (std::abs(coord.x) + std::abs(coord.y) + distance);
            const double dx = std::max({min.x - coord.x, 0., coord.x - max.x});
            const double dy = std::max({min.y - coord.y, 0., coord.y - max.y});
            if (dx * dx + dy * dy <= limit * limit) {
                return false;
            }
            const RS_Vector center = entity.isContainer() ? RS_Vector(false) : entity.getCenter();
            return !(center.valid && center.distanceTo(coord) <= limit) && !reachesPastBorders(entity);
        }

    private:
        bool reachesPastBorders(const RS_Entity& entity) const {
            switch (entity.rtti()) {
                case RS2::EntityConstructionLine:
                case RS2::EntityRefConstructionLine:
                case RS2::EntitySnapConstructionLine:
                    return true;
                case RS2::EntityLine:
                    // drawn and hit-tested as infinite on a construction layer
                    return m_constructionLayers && entity.isConstruction();
                // glyphs have no layer of their own, and a hatch is measured by its filled area
                case RS2::EntityText:
                case RS2::EntityMText:
                case RS2::EntityHatch:
                    return false;
                default:
                    break;
            }
            if (!entity.isContainer() || !containersMayReach()) {
                return false;
            }
            const auto& container = static_cast<const RS_EntityContainer&>(entity);
            return std::any_of(container.begin(), container.end(), [this](const RS_Entity* child) {
                return child != nullptr && reachesPastBorders(*child);
            });
        }

        bool containersMayReach() const {
            if (!m_containersMayReach.has_value()) {
                const RS_BlockList* blocks = m_graphic != nullptr ? m_graphic->getBlockList() : nullptr;
                m_containersMayReach = m_constructionLayers || blocks == nullptr
                    || std::any_of(blocks->begin(), blocks->end(), [](const RS_Block* block) {
                           return block != nullptr && holdsConstructionLine(*block);
                       });
            }
            return *m_containersMayReach;
        }

        RS_Graphic* m_graphic = nullptr;
        bool m_constructionLayers = true;
        mutable std::optional<bool> m_containersMayReach;
    };
}

void RS_EntityContainer::appendNearby(const RS_Vector& coord, const double range, RS_EntityContainer& nearby) const {
    const DistanceLowerBound bound{*this};
    for (RS_Entity* e : *this) {
        // push_back keeps the drawing order that settles ties; addEntity() would move hatches and images to the front
        if (e != nullptr && e->isVisible() && !bound.exceeds(*e, coord, range)) {
            nearby.push_back(e);
        }
    }
}

double RS_EntityContainer::doGetDistanceToPoint(const RS_Vector& coord, RS_Entity** entity, const RS2::ResolveLevel level,
                                              const double solidDist) const {
    RS_DEBUG->print("RS_EntityContainer::getDistanceToPoint");
    double minDist = RS_MAXDOUBLE; // minimum measured distance
    double curDist = 0.; // currently measured distance
    RS_Entity* closestEntity = nullptr; // closest entity found
    RS_Entity* subEntity = nullptr;

    // a drawing skips every entity whose borders lie farther away than the nearest entity found so far
    std::optional<DistanceLowerBound> bound;
    if (isDocument()) {
        bound.emplace(*this);
    }

    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        const auto entityLayer = e->getLayer();
        if (e->isVisible() && (entityLayer == nullptr || !entityLayer->isLocked())) {
            RS_DEBUG->print("entity: getDistanceToPoint");
            RS_DEBUG->print("entity: %d", e->rtti());
            if (isSkippedAt(e->rtti(), level) || (bound.has_value() && bound->exceeds(*e, coord, minDist))) {
                continue;
            }
            curDist = e->getDistanceToPoint(coord, &subEntity, level, solidDist);

            RS_DEBUG->print("entity: getDistanceToPoint: OK");

            /*
             * By using '<=', we will prefer the *last* item in the container if there are multiple
             * entities that are *exactly* the same distance away, which should tend to be the one
             * drawn most recently, and the one most likely to be visible (as it is also the order
             * that the software draws the entities). This makes a difference when one entity is
             * drawn directly over top of another, and it's reasonable to assume that humans will
             * tend to want to reference entities that they see or have recently drawn as opposed
             * to deeper more forgotten and invisible ones...
             */
            if (curDist <= minDist) {
                switch (level) {
                    case RS2::ResolveAll:
                    case RS2::ResolveAllButTextImage:
                    case RS2::ResolveAllButTexts:
                        closestEntity = subEntity;
                        break;
                    default:
                        closestEntity = e;
                        break;
                }
                minDist = curDist;
            }
        }
    }

    if (entity != nullptr) {
        *entity = closestEntity;
    }
    RS_DEBUG->print("RS_EntityContainer::getDistanceToPoint: OK");

    return minDist;
}

RS_Entity* RS_EntityContainer::getNearestEntity(const RS_Vector& coord, double* dist, const RS2::ResolveLevel level) const {
    RS_DEBUG->print("RS_EntityContainer::getNearestEntity");

    RS_Entity* e = nullptr;

    // distance for points inside solids:
    double solidDist = RS_MAXDOUBLE;
    if (dist != nullptr) {
        solidDist = *dist;
    }

    const double d = getDistanceToPoint(coord, &e, level, solidDist);
    if (e != nullptr && e->isVisible() == false) {
        e = nullptr;
    }

    // if d is negative, use the default distance (used for points inside solids)
    if (dist != nullptr) {
        *dist = d;
    }
    RS_DEBUG->print("RS_EntityContainer::getNearestEntity: OK");
    return e;
}

namespace {
    // whether the entity is an image or, as a block reference may, holds one
    bool showsImage(const RS_Entity& entity) {
        if (entity.rtti() == RS2::EntityImage) {
            return true;
        }
        if (!entity.isContainer()) {
            return false;
        }
        const auto& container = static_cast<const RS_EntityContainer&>(entity);
        return std::any_of(container.begin(), container.end(), [](const RS_Entity* child) {
            return child != nullptr && showsImage(*child);
        });
    }
}

/**
 * The entity to pick at a point. Every point inside an image is on the image, so the nearest entity
 * would always be the image: it gives way to any other entity closer to the point than range.
 */
RS_Entity* RS_EntityContainer::getNearestEntityOverImage(const RS_Vector& coord, const double range, double* dist,
                                                         const RS2::ResolveLevel level) const {
    double nearestDist = RS_MAXDOUBLE;
    RS_Entity* nearest = getNearestEntity(coord, &nearestDist, level);
    if (nearest != nullptr && nearestDist <= 0. && showsImage(*nearest)) {
        // measured again with all images at the limit of the range
        double overDist = range;
        RS_Entity* over = getNearestEntity(coord, &overDist, level);
        if (over != nullptr && over != nearest && overDist < range) {
            nearest = over;
            nearestDist = overDist;
        }
    }
    if (dist != nullptr) {
        *dist = nearestDist;
    }
    return nearest;
}

/**
 * Rearranges the atomic entities in this container in a way that connected
 * entities are stored in the right order and direction.
 * Non-recoursive. Only affects atomic entities in this container.
 *
 * @retval true all contours were closed
 * @retval false at least one contour is not closed

 * to do: find closed contour by flood-fill
 */
bool RS_EntityContainer::optimizeContours() {
    //    std::cout<<"RS_EntityContainer::optimizeContours: begin"<<std::endl;
    //    DEBUG_HEADER
    //    std::cout<<"loop with count()="<<count()<<std::endl;
    RS_DEBUG->print("RS_EntityContainer::optimizeContours");

    RS_EntityContainer tmp;
    tmp.setAutoUpdateBorders(false);
    bool closed = true;

    /** accept all full circles **/
    QList<RS_Entity*> enList;
    for (RS_Entity* e1 : *this) {
        if (e1 == nullptr) {
            continue;
        }
        if (!e1->isEdge() || e1->isContainer()) {
            enList << e1;
            continue;
        }

        //detect circles and whole ellipses
        switch (e1->rtti()) {
            case RS2::EntityEllipse: {
                if (static_cast<RS_Ellipse*>(e1)->isEllipticArc()) {
                    continue;
                }
                // fall-through
                [[fallthrough]];
            }
            case RS2::EntityCircle: {
                //directly detect circles, bug#3443277
                tmp.addEntity(e1->clone());
                enList << e1;
                // fall-through
                [[fallthrough]];
            }
            default:
                break;
        }
    }

    /** remove unsupported entities */
    for (RS_Entity* it : std::as_const(enList)) {
        removeEntity(it);
    }

    /** check and form a closed contour **/
    //    std::cout<<"RS_EntityContainer::optimizeContours: 2"<<std::endl;
    /** the first entity **/
    const RS_Entity* current(nullptr);
    if (count() > 0) {
        current = entityAt(0)->clone();
        tmp.addEntity(current);
        removeEntity(entityAt(0));
    }
    else {
        if (tmp.count() == 0) {
            return false;
        }
    }
    //    std::cout<<"RS_EntityContainer::optimizeContours: 3"<<std::endl;
    RS_Vector vpStart;
    RS_Vector vpEnd;
    if (current != nullptr) {
        vpStart = current->getStartpoint();
        vpEnd = current->getEndpoint();
    }
    RS_Entity* next = nullptr;
    //    std::cout<<"RS_EntityContainer::optimizeContours: 4"<<std::endl;
    /** connect entities **/
    const auto errMsg = QObject::tr("Hatch failed due to a gap=%1 between (%2, %3) and (%4, %5)");

    while (count() > 0) {
        double dist = 0.;
        const RS_Vector vpTmp = obtainNearestEndpoint(vpEnd, &dist, &next);
        if (dist > CONTOUR_TOLERANCE) {
            if (vpEnd.squaredTo(vpStart) < CONTOUR_TOLERANCE) {
                RS_Entity* e2 = entityAt(0);
                tmp.addEntity(e2->clone());
                vpStart = e2->getStartpoint();
                vpEnd = e2->getEndpoint();
                removeEntity(e2);
                continue;
            }
            // fixme - sand - isn't it a really bad dependency? check later and remove
            QG_DIALOGFACTORY->commandMessage(errMsg.arg(dist).arg(vpTmp.x).arg(vpTmp.y).arg(vpEnd.x).arg(vpEnd.y));
            RS_DEBUG->print(RS_Debug::D_ERROR, "RS_EntityContainer::optimizeContours: hatch failed due to a gap");
            closed = false;
            break;
        }
        if (next == nullptr) {
            //workaround if next is nullptr
            //      	    std::cout<<"RS_EntityContainer::optimizeContours: next is nullptr" <<std::endl;
            RS_DEBUG->print("RS_EntityContainer::optimizeContours: next is nullptr");
            //			closed=false;	//workaround if next is nullptr
            break; //workaround if next is nullptr
        } // workaround if next is nullptr
        if (closed) {
            next->setProcessed(true);
            RS_Entity* eTmp = next->clone();
            if (vpEnd.squaredTo(eTmp->getStartpoint()) > vpEnd.squaredTo(eTmp->getEndpoint())) {
                eTmp->revertDirection();
            }
            vpEnd = eTmp->getEndpoint();
            tmp.addEntity(eTmp);
            removeEntity(next);
        }
    }
    //    DEBUG_HEADER
    //    if(vpEnd.valid && vpEnd.squaredTo(vpStart) > 1e-8) {
    //		QG_DIALOGFACTORY->commandMessage(errMsg.arg(vpEnd.distanceTo(vpStart))
    //											 .arg(vpStart.x).arg(vpStart.y).arg(vpEnd.x).arg(vpEnd.y));
    //        RS_DEBUG->print("RS_EntityContainer::optimizeContours: hatch failed due to a gap");
    //        closed=false;
    //    }
    //    std::cout<<"RS_EntityContainer::optimizeContours: 5"<<std::endl;

    // add new sorted entities:
    for (RS_Entity* en : tmp) {
        en->setProcessed(false);
        addEntity(en->clone());
        en->reparent(this);
    }
    //    std::cout<<"RS_EntityContainer::optimizeContours: 6"<<std::endl;

    if (closed) {
        RS_DEBUG->print("RS_EntityContainer::optimizeContours: OK");
    }
    else {
        RS_DEBUG->print("RS_EntityContainer::optimizeContours: bad");
    }
    //    std::cout<<"RS_EntityContainer::optimizeContours: end: count()="<<count()<<std::endl;
    //    std::cout<<"RS_EntityContainer::optimizeContours: closed="<<closed<<std::endl;
    return closed;
}

bool RS_EntityContainer::hasEndpointsWithinWindow(const RS_Vector& v1, const RS_Vector& v2) const {
    return std::any_of(cbegin(), cend(), [&v1, &v2](const RS_Entity* entity) {
        return entity != nullptr && entity->hasEndpointsWithinWindow(v1, v2);
    });
}

void RS_EntityContainer::move(const RS_Vector& offset) {
    moveBorders(offset);
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        e->move(offset);
        adjustBorders(e);
    }
    calculateBordersIfNeeded();
}

void RS_EntityContainer::rotate(const RS_Vector& center, const double angle) {
    RS_EntityContainer::rotate(center, RS_Vector{angle});
}

void RS_EntityContainer::rotate(const RS_Vector& center, const RS_Vector& angleVector) {
    resetBorders();
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        e->rotate(center, angleVector);
        adjustBorders(e);
    }
    calculateBordersIfNeeded();
}

void RS_EntityContainer::scale(const RS_Vector& center, const RS_Vector& factor) {
    if (std::abs(factor.x) > RS_TOLERANCE && std::abs(factor.y) > RS_TOLERANCE) {
        scaleBorders(center, factor);
        for (RS_Entity* e : *this) {
            if (e == nullptr) {
                continue;
            }
            e->scale(center, factor);
            adjustBorders(e);
        }
        calculateBordersIfNeeded();
    }
}

void RS_EntityContainer::mirror(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
    if (axisPoint1.distanceTo(axisPoint2) > RS_TOLERANCE) {
        resetBorders();
        for (RS_Entity* e : *this) {
            if (e == nullptr) {
                continue;
            }
            e->mirror(axisPoint1, axisPoint2);
            adjustBorders(e);
        }
    }
}

RS_Entity& RS_EntityContainer::shear(const double k) {
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        e->shear(k);
    }
    calculateBorders();
    return *this;
}

void RS_EntityContainer::stretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner, const RS_Vector& offset) {
    if (getMin().isInWindow(firstCorner, secondCorner) && getMax().isInWindow(firstCorner, secondCorner)) {
        move(offset);
    }
    else {
        for (RS_Entity* e : *this) {
            if (e == nullptr) {
                continue;
            }
            e->stretch(firstCorner, secondCorner, offset);
        }
    }
    // some entitiycontainers might need an update (e.g. RS_Leader):
    update();
    // children stretched in place leave the borders of the container behind
    calculateBorders();
}

void RS_EntityContainer::calculateBordersIfNeeded() {
    if (m_autoUpdateBorders) {
        calculateBorders();
    }
}

void RS_EntityContainer::moveRef(const RS_Vector& ref, const RS_Vector& offset) {
    resetBorders();
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        e->moveRef(ref, offset);
        adjustBorders(e);
    }
    calculateBordersIfNeeded();
}

void RS_EntityContainer::moveSelectedRef(const RS_Vector& ref, const RS_Vector& offset) {
    resetBorders();
    for (RS_Entity* e : *this) {
        if (e == nullptr) {
            continue;
        }
        e->moveSelectedRef(ref, offset);
        adjustBorders(e);
    }
    calculateBordersIfNeeded();
}

void RS_EntityContainer::revertDirection() {
    // revert entity order in the container
    if (m_entities.size() > 1) markEntityListChanged();
    for (int k = 0; k < m_entities.size() / 2; ++k) {
#if (QT_VERSION >= QT_VERSION_CHECK(5, 13, 0))
        m_entities.swapItemsAt(k, m_entities.size() - 1 - k);
#else
        entities.swap(k, entities.size() - 1 - k);
#endif
    }

    // revert each entity itself
    for (RS_Entity* entity : std::as_const(m_entities)) {
        if (entity == nullptr) {
            continue;
        }
        entity->revertDirection();
    }
}

/**
 * @brief draw m_entities in order
 * @param painter
 */
void RS_EntityContainer::draw(RS_Painter* painter) {
    for (RS_Entity* e : *this) {
        if (e != nullptr && e->getId() != 0) {
            painter->drawEntity(e);
        }
    }
}

void RS_EntityContainer::drawAsChild(RS_Painter* painter) {
    for (RS_Entity* e : *this) {
        if (e != nullptr && e->getId() != 0) {
            painter->drawAsChild(e);
        }
    }
}

/**
 * @brief areaLineIntegral, line integral for contour area calculation by Green's Theorem
 * Contour Area =\oint x dy
 * @return line integral \oint x dy along the entity
 *
 * The sign logic (open-edge contour direction decision, closed atomics,
 * sub-container subtraction, abs-value fold) is mirrored in
 * momentLineIntegrals(origin); keep the two in step.
 */
double RS_EntityContainer::areaLineIntegral() const {
    //TODO make sure all contour integral is by counter-clockwise
    double contourArea = 0.;
    //closed area is always positive
    double closedArea = 0.;
    double subArea = 0.;

    // edges:
    RS_Vector previousPoint(false);
    for (unsigned i = 0; i < count(); ++i) {
        RS_Entity* e = m_entities.at(i);
        if (isClosedLoop(*e)) {
            if (e->isContainer()) {
                subArea += e->areaLineIntegral();
            }
            else {
                closedArea += e->areaLineIntegral();
            }
            continue;
        }
        e->setLayer(getLayer());
        const double lineIntegral = e->areaLineIntegral();
        RS_Vector startPoint = e->getStartpoint();
        RS_Vector endPoint = e->getEndpoint();
        //        LC_ERR << e->getId() << ": int = " << lineIntegral << ": " << startPoint.x << " - " << endPoint.x;

        // the line integral is always by the direction: from the start point to the end point
        if (previousPoint.valid) {
            const double distance = endPointDistance(previousPoint, *e);
            if (distance > CONTOUR_TOLERANCE) {
                RS_DEBUG->print(RS_Debug::D_ERROR, "%s(): contour area calculation maybe incorrect: gap of %lg found at (%lg, %lg)",
                                __func__, distance, previousPoint.x, previousPoint.y);
            }
        }
        // assume the contour is a simple connected loop
        if (previousPoint.valid && endPoint.squaredTo(previousPoint) <= RS_TOLERANCE15) {
            contourArea -= lineIntegral;
            previousPoint = startPoint;
        }
        else {
            bool useEndPoint = true;
            if (!previousPoint.valid && i + 1 < count()) {
                const auto currEntity = m_entities.at(i + 1);
                useEndPoint = endPointDistance(endPoint, *currEntity) < endPointDistance(startPoint, *currEntity);
            }
            contourArea += useEndPoint ? lineIntegral : -lineIntegral;
            previousPoint = useEndPoint ? endPoint : startPoint;
        }
    }
    return std::abs(contourArea) + closedArea - subArea;
}

LC_AreaMoments RS_EntityContainer::momentLineIntegrals(const RS_Vector& origin) const {
    // Sign logic mirrored in areaLineIntegral; keep the two in step: open-edge
    // run with contour-direction decision, closed atomics summed directly, sub-
    // containers subtracted. The accumulator carries area + first + second so
    // one traversal replaces the former two.
    LC_AreaMoments contourMoment;
    LC_AreaMoments closedMoment;
    LC_AreaMoments subMoment;

    RS_Vector previousPoint(false);
    for (unsigned i = 0; i < count(); ++i) {
        RS_Entity* e = m_entities.at(i);
        if (isClosedLoop(*e)) {
            if (e->isContainer()) {
                subMoment += e->momentLineIntegrals(origin);
            } else {
                closedMoment += e->momentLineIntegrals(origin);
            }
            continue;
        }
        e->setLayer(getLayer());
        LC_AreaMoments m = e->momentLineIntegrals(origin);
        RS_Vector startPt = e->getStartpoint();
        RS_Vector endPt = e->getEndpoint();

        if (previousPoint.valid && endPt.squaredTo(previousPoint) <= RS_TOLERANCE15) {
            contourMoment -= m;
            previousPoint = startPt;
        } else {
            bool useEndPoint = true;
            if (!previousPoint.valid && i + 1 < count()) {
                auto currEntity = m_entities.at(i + 1);
                useEndPoint = endPointDistance(endPt, *currEntity) < endPointDistance(startPt, *currEntity);
            }
            if (useEndPoint) {
                contourMoment += m;
                previousPoint = endPt;
            } else {
                contourMoment -= m;
                previousPoint = startPt;
            }
        }
    }
    // Match the abs-value convention of areaLineIntegral(): if the signed
    // area accumulated during the open-edge walk was negative, the whole
    // contour contribution was traversed CW and must flip sign.
    if (contourMoment.area < 0.0) {
        contourMoment = -contourMoment;
    }

    return contourMoment + closedMoment - subMoment;
}

bool RS_EntityContainer::ignoredOnModification() const {
    const RS2::EntityType ownType = rtti();
    if (RS2::isDimensionalEntity(ownType) || RS2::isTextEntity(ownType) || ownType == RS2::EntityHatch) {
        return true;
    }
    return isParentIgnoredOnModifications();
}

bool RS_EntityContainer::ignoredSnap() const {
    // issue #652 , disable snap for hatch
    // TODO, should snapping on hatch be a feature enabled by settings?
    if ((getParent() != nullptr) && getParent()->rtti() == RS2::EntityHatch) {
        return true;
    }
    return ignoredOnModification();
}

// A container owns each entity once; adding one twice means a double delete later.
void RS_EntityContainer::debugEntityAlreadyPresentExists([[maybe_unused]] const RS_Entity* entity) const {
#ifndef QT_NO_DEBUG
    Q_ASSERT(!m_entities.contains(entity));
#endif
}

QList<RS_Entity*>::const_iterator RS_EntityContainer::begin() const {
    return m_entities.begin();
}

QList<RS_Entity*>::const_iterator RS_EntityContainer::end() const {
    return m_entities.end();
}

QList<RS_Entity*>::const_iterator RS_EntityContainer::cbegin() const {
    return m_entities.cbegin();
}

QList<RS_Entity*>::const_iterator RS_EntityContainer::cend() const {
    return m_entities.cend();
}

/**
 * Dumps the entities to stdout.
 */
std::ostream& operator<<(std::ostream& os, RS_EntityContainer& ec) {
    static int indent = 0;
    const std::string tab(indent * 2, ' ');
    ++indent;
    const unsigned long int id = ec.getId();
    os << tab << "EntityContainer[" << id << "]: \n";
    os << tab << "Borders[" << id << "]: " << ec.m_minV << " - " << ec.m_maxV << "\n";
    if (ec.getLayer() != nullptr) {
        os << tab << "Layer[" << id << "]: " << ec.getLayer()->getName().toLatin1().data() << "\n";
    }
    else {
        os << tab << "Layer[" << id << "]: <nullptr>\n";
    }
    //os << ec.layerList << "\n";

    os << tab << " Flags[" << id << "]: " << (ec.getFlag(RS2::FlagVisible) ? "RS2::FlagVisible" : "");
    os << (ec.getFlag(RS2::FlagDeleted) ? " RS2::FlagUndone" : "");
    os << (ec.getFlag(RS2::FlagSelected) ? " RS2::FlagSelected" : "");
    os << "\n";

    os << tab << "Entities[" << id << "]: \n";
    for (const auto t : ec) {
        switch (t->rtti()) {
            case RS2::EntityInsert:
                os << tab << *static_cast<RS_Insert*>(t);
                os << tab << *t;
                os << tab << *static_cast<RS_EntityContainer*>(t);
                break;
            default:
                if (t->isContainer()) {
                    os << tab << *static_cast<RS_EntityContainer*>(t);
                }
                else {
                    os << tab << *t;
                }
                break;
        }
    }
    os << tab << "\n\n";
    --indent;
    return os;
}

RS_Entity* RS_EntityContainer::first() const {
    return m_entities.first();
}

RS_Entity* RS_EntityContainer::last() const {
    return m_entities.last();
}

const QList<RS_Entity*>& RS_EntityContainer::getEntityList() const {
    return m_entities;
}

std::vector<std::unique_ptr<RS_EntityContainer>> RS_EntityContainer::getLoops() const {
    if (m_entities.empty()) {
        return {};
    }
    std::vector<std::unique_ptr<RS_EntityContainer>> loops;
    RS_EntityContainer edges(nullptr, false);
    for(RS_Entity* en: *this){
        if (en != nullptr && en->isContainer()){
            if (en->isContainer()){
                auto subLoops = static_cast<RS_EntityContainer*>(en)->getLoops();
                for (auto& subLoop: subLoops) {
                    loops.push_back(std::move(subLoop));
                }
            }
            continue;
        }

        if (en == nullptr || !en->isEdge()) {
            continue;
        }

        //detect circles and whole ellipses
        switch (en->rtti()) {
            case RS2::EntityEllipse:
                if (static_cast<RS_Ellipse*>(en)->isEllipticArc()) {
                    edges.addEntity(en);
                    break;
                }
                [[fallthrough]];
            case RS2::EntityCircle: {
                auto ec = std::make_unique<RS_EntityContainer>(nullptr, false);
                ec->addEntity(en);
                loops.push_back(std::move(ec));
                break;
            }
            default:
                edges.addEntity(en);
        }
    }
    //find loops
    while (!edges.isEmpty()) {
        LC_LoopUtils::LoopExtractor extractor{edges};
        auto subLoops = extractor.extract();
        for (auto& loop : subLoops) {
            loops.push_back(std::move(loop));
        }
    }
    return loops;
}

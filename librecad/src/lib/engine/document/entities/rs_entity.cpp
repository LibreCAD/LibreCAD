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

#include "rs_entity.h"

#include <QString>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <memory>
#include <typeinfo>
#include <utility>

#include <QPolygon>
#include <QString>

#include "drw_base.h"
#include "lc_drw_sidecar.h"
#include "lc_hyperbola.h"
#include "lc_quadratic.h"
#include "rs_arc.h"
#include "rs_block.h"
#include "rs_circle.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_information.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_layerlist.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_mtext.h"
#include "rs_pen.h"
#include "rs_point.h"
#include "rs_polyline.h"
#include "rs_text.h"
#include "rs_vector.h"

struct RS_Entity::Impl {
    //! pen (attributes) for this entity
    RS_Pen pen;
    std::map<QString, QString> varList;
    /// Raw XDATA / EED from libdxfrw, preserved verbatim across an
    /// import → save cycle. Each shared_ptr<DRW_Variant> is a single
    /// group-code/value pair (see DRW_Entity::extData for the exact
    /// schema). Empty for the common case of entities without XDATA.
    /// Copies of an entity share the items: nothing modifies them once an
    /// entity holds them (the DWG reader edits them before the entity
    /// exists), so replace the whole list with setDrwExtData() instead.
    std::vector<std::shared_ptr<DRW_Variant>> drwExtData;
    bool drwExtDataNeedsReview = false;
    // ELLIPSE WCS elevation is owned state, never application XDATA.
    bool hasEllipsePlane = false;
    bool ellipsePlaneNeedsReview = false;
    double ellipsePlaneZ = 0.0;

    // Passive metadata sidecars (DBCOLOR-style). All defaults map to
    // libdxfrw "ByLayer / no override" sentinels — round-trip skips
    // these on write when unchanged.
    quint32 m_materialHandle = 0;   // DXF 347
    quint32 m_plotStyleHandle = 0;  // DXF 390
    int m_shadowMode = 0;           // DXF 284, DRW::CastAndReceieveShadows
    quint32 m_shadowHandle = 0;     // DWG R2007+ AcDbShadow object
    quint32 m_fullVisualStyleH = 0; // DWG R2010+
    quint32 m_faceVisualStyleH = 0;
    quint32 m_edgeVisualStyleH = 0;
    std::vector<quint32> m_reactorHandles;
    quint32 m_xDictHandle = 0;
    // Source DXF/DWG entity handle (group code 5) captured on import. 0 = not
    // set / minted by LibreCAD. Lets the writer build an old->new handle map
    // for refs that point at model entities (e.g. GROUP code-340 members).
    quint32 m_sourceHandle = 0;
    // What the entity is across its replacing clones, and what it belongs to (see lineage()).
    unsigned long long m_lineage = RS_Entity::newLineage();
    unsigned long long m_ownerLineage = 0;
};

/**
 * @param parent The parent entity of this entity.
 *               E.g. a line might have a graphic entity or
 *               a polyline entity as parent.
 */
RS_Entity::RS_Entity(RS_EntityContainer* parent)
    : m_parent{parent}, m_pImpl{std::make_unique<Impl>()} {
    init(true);
}

// RS_Entity::RS_Entity(RS_EntityContainer *parent, bool setPenToActive)
//     : parent{parent}
// , m_pImpl{std::make_unique<Impl>()}{
//     init(setPenToActive);
// }

RS_Entity::RS_Entity(const RS_Entity& other) : RS_Undoable{other}, m_parent{other.m_parent}, m_minV{other.m_minV}, m_maxV{other.m_maxV},
                                               m_layer{other.m_layer}, m_updateEnabled{other.m_updateEnabled},
                                               m_pImpl{std::make_unique<Impl>(*other.m_pImpl)} {
    delFlag(RS2::FlagsTransient);
    initId();
}

RS_Entity& RS_Entity::operator =(const RS_Entity& other) {
    if (this != &other) {
        m_parent = other.m_parent;
        m_minV = other.m_minV;
        m_maxV = other.m_maxV;
        m_layer = other.m_layer;
        m_updateEnabled = other.m_updateEnabled;
        m_pImpl = std::make_unique<Impl>(*other.m_pImpl);
        setFlags((getFlags() & RS2::FlagsTransient) | (other.getFlags() & ~RS2::FlagsTransient));
        initId();
    }
    return *this;
}

RS_Entity::~RS_Entity() = default;

/**
 * Copy constructor.
 */
/*RS_Entity::RS_Entity(const RS_Entity& e) : RS_Flags(e.getFlags()) {
        cout << "copy constructor called\n";
        init();
        parent = e.parent;
        layer = e.layer;
        //setFlag(e.getFlags());
    minV = e.minV;
    maxV = e.maxV;
    pen = e.pen;
}*/

/**
 * Initialisation. Called from all constructors.
 */
void RS_Entity::init(const bool updatePenAndLayerToActive) {
    if (m_pImpl == nullptr) {
        m_pImpl = std::make_unique<Impl>();
    }
    resetBorders();
    setFlag(RS2::FlagVisible);
    m_updateEnabled = true;
    if (updatePenAndLayerToActive && m_parent != nullptr) {
        setPenAndLayerToActive();
    }
    initId();
}

/**
 * Gives this entity a new unique m_id.
 */
void RS_Entity::initId() {
    static unsigned long long idCounter = 0;
    m_id = ++idCounter;
}

RS_Entity* RS_Entity::cloneProxy() const {
    return clone();
}

/**
 * Resets the borders of this element.
 */
void RS_Entity::resetBorders() {
    // TODO: Check that. windoze XP crashes with MAXDOUBLE
    constexpr double maxd = RS_MAXDOUBLE;
    constexpr double mind = RS_MINDOUBLE;

    m_minV.set(maxd, maxd);
    m_maxV.set(mind, mind);
}

void RS_Entity::moveBorders(const RS_Vector& offset) {
    m_minV.move(offset);
    m_maxV.move(offset);
}

void RS_Entity::scaleBorders(const RS_Vector& center, const RS_Vector& factor) {
    m_minV.scale(center, factor);
    m_maxV.scale(center, factor);
}

void RS_Entity::addToSelectionSet(const bool select, const RS_Document* doc) {
    Q_ASSERT(doc != nullptr);
    const auto selectedSet = doc->getSelection();
    if (select) {
        selectedSet->add(this);
    }
    else {
        selectedSet->remove(this);
    }
}

void RS_Entity::clearSelectionFlag() {
    setSelectionFlag(false);
}

void RS_Entity::setSelectionFlag(const bool select) {
    if (select) {
        setFlag(RS2::FlagSelected);
    }
    else {
        delFlag(RS2::FlagSelected);
    }
}

/**
 * Selects or deselects this entity.
 *
 * @param select True to select, false to deselect.
 */
bool RS_Entity::setSelected(const bool select) {
    if (select != getFlag(RS2::FlagSelected)) {
        // layer is locked:
        if (select && isLocked()) {
            return false;
        }
        setSelectionFlag(select);
        const auto doc = getDocument();
        addToSelectionSet(select, doc);
        return true;
    }
    return false;
}

bool RS_Entity::doSelectInDocument(const bool select, RS_Document* doc) {
    if (select != getFlag(RS2::FlagSelected)) {
        if (select && isLocked()) {
            return false;
        }
        setSelectionFlag(select);
        addToSelectionSet(select, doc);
        return true;
    }
    return false;
}

/**
 * @return True if the entity is selected. Note that an entity might
 * not be selected but one of its parents is selected. In that case
 * this function returns false.
 */
bool RS_Entity::isSelected() const {
    //bug 557, Selected entities in invisible layers are deleted
    return getFlag(RS2::FlagSelected) && isVisible(); // fixme - renderperf - isVisible is costly
}

/**
 * @return true if a parent entity of this entity is selected.
 */
bool RS_Entity::isParentSelected() const {
    auto p = this;
    while (p != nullptr) {
        p = p->getParent();
        if ((p != nullptr) && p->isSelected()) {
            return true;
        }
    }
    return false;
}

/**
 * Sets or resets the processed flag of this entity.
 *
 * @param on True to set, false to reset.
 */
void RS_Entity::setProcessed(const bool on) {
    if (on) {
        setFlag(RS2::FlagProcessed);
    }
    else {
        delFlag(RS2::FlagProcessed);
    }
}

/**
 * @return True if the processed flag is set.
 */
bool RS_Entity::isProcessed() const {
    return getFlag(RS2::FlagProcessed);
}

/**
 * Called when the undo state changed.
 *
 * @param undone true: entity has become invisible.
 *               false: entity has become visible.
 */
void RS_Entity::deletedStateChanged([[maybe_unused]] bool undone) {
    setSelected(false);
    update();
}

/**
 * @return true if this entity or any parent entities are undone.
 */
bool RS_Entity::isDeleted() const {
    if (m_parent == nullptr) {
        return RS_Undoable::isDeleted();
    }
    return RS_Undoable::isDeleted() || m_parent->isDeleted();
}

/**
 * @return True if the entity is in the given range.
 */
//******************************************************************************************************************************
// FIXME!!! - sand - this method works incorrectly for the case where UCS is applied. So stretch etc that relies on it will fail!
//******************************************************************************************************************************
bool RS_Entity::isInWindow(const RS_Vector& v1, const RS_Vector& v2) const {
    return RS_Math::inBetween(getMin().x, v1.x, v2.x) && RS_Math::inBetween(getMax().x, v1.x, v2.x) &&
        RS_Math::inBetween(getMin().y, v1.y, v2.y) && RS_Math::inBetween(getMax().y, v1.y, v2.y);
}

double RS_Entity::areaLineIntegral() const {
    return 0.;
}

LC_FirstMoment RS_Entity::firstMomentLineIntegral() const
{
    return momentLineIntegrals(RS_Vector{0.0, 0.0}).first;
}

LC_SecondMoment RS_Entity::secondMomentLineIntegral() const {
    return momentLineIntegrals(RS_Vector{0.0, 0.0}).second;
}

LC_AreaMoments RS_Entity::momentLineIntegrals(const RS_Vector& /*origin*/) const {
    return {};
}

bool RS_Entity::isArc() const {
    switch (rtti()) {
        case RS2::EntityArc:
        case RS2::EntityCircle:
        //ellipse implements its own test
        case RS2::EntityEllipse:
            return true;
        default:
            return false;
    }
}

bool RS_Entity::isArcCircleLine() const {
    switch (rtti()) {
        case RS2::EntityArc:
        case RS2::EntityCircle:
        case RS2::EntityLine:
        case RS2::EntityPoint:
            return true;
        default:
            return false;
    }
}

/** whether the entity's bounding box intersects with visible portion of graphic view */
/*bool RS_Entity::isVisibleInWindow(RS_GraphicView* view) const{
    RS_Vector vpMin(view->toGraph(0,view->getHeight()));
    RS_Vector vpMax(view->toGraph(view->getWidth(),0));
    if( getStartpoint().isInWindowOrdered(vpMin, vpMax) ) return true;
    if( getEndpoint().isInWindowOrdered(vpMin, vpMax) ) return true;
    QPolygonF visualBox(QRectF(vpMin.x,vpMin.y,vpMax.x-vpMin.x, vpMax.y-vpMin.y));
    std::vector<RS_Vector> vps;
    for(unsigned short i=0;i<4;i++){
        const QPointF& vp(visualBox.at(i));
        vps.emplace_back(vp.x(),vp.y());
    }
    for(unsigned short i=0;i<4;i++){
        RS_Line const line{vps.at(i),vps.at((i+1)%4)};
        if( RS_Information::getIntersection(this, &line, true).size()>0) return true;
    }
    if( minV.isInWindowOrdered(vpMin,vpMax)||maxV.isInWindowOrdered(vpMin,vpMax)) return true;
    return false;
}*/

/**
 * @param coord
 * @param tolerance Tolerance.
 *
 * @retval true if the given point is on this entity.
 * @retval false otherwise
 */
bool RS_Entity::doIsPointOnEntity(const RS_Vector& coord, const double tolerance) const {
    const double dist = getDistanceToPoint(coord, nullptr, RS2::ResolveNone);
    return dist <= std::abs(tolerance);
}

bool RS_Entity::hasValidBorders() const {
    return m_minV.valid && m_maxV.valid && std::isfinite(m_minV.x) && std::isfinite(m_minV.y) && std::isfinite(m_maxV.x)
        && std::isfinite(m_maxV.y) && m_minV.x <= m_maxV.x && m_minV.y <= m_maxV.y;
}

double RS_Entity::doGetDistanceToPoint(const RS_Vector& coord, RS_Entity** entity, [[maybe_unused]]RS2::ResolveLevel level, [[maybe_unused]]double solidDist) const {
    if (entity != nullptr) {
        *entity = const_cast<RS_Entity*>(this);
    }
    double dToEntity = RS_MAXDOUBLE;
    (void)getNearestPointOnEntity(coord, true, &dToEntity, entity);

    // RVT 6 Jan 2011 : Add selection by center point.
    // Only an entity of the drawing itself is picked by its center: the center of an arc inside a
    // polyline, block reference, dimension or text does not pick that container, so a container is
    // never nearer than its borders.
    if (getCenter().valid && (m_parent == nullptr || m_parent->isDocument())) {
        const double dToCenter = getCenter().distanceTo(coord);
        return std::min(dToEntity, dToCenter);
    }
    return dToEntity;
}

/**
 * Is this entity visible?
 *
 * @return true Only if the entity and the layer it is on are visible.
 * The Layer might also be nullptr. In that case the layer visibility
* is ignored.
 */
bool RS_Entity::isVisible() const {
    // FIXME _ ADD _ isInvisible method to avoid negations over the code
    if (!getFlag(RS2::FlagVisible)) {
        return false;
    }

    if (isDeleted()) {
        return false;
    }

    /*// blocks are visible in editing window, issue#253
    if (isDocument() && (rtti() == RS2::EntityBlock || rtti() == RS2::EntityInsert)) {
        return true;
    }*/
    if (m_layer != nullptr) {
        // An expansion child's layer pointer is copied verbatim from the
        // entity it was cloned from (see the RS_Entity copy constructor);
        // RS_Graphic::removeLayer() does not sweep a nested INSERT's own
        // cached children, so this can already be dangling here once the
        // entity belongs to a graphic (select an insert after deleting a
        // layer a block it inserts, in turn, draws on). validatedLayer()
        // only compares the pointer, so it is safe to call even then; the
        // same fallback getLayerResolved() uses below when there is no
        // explicit layer applies when the pointer no longer names one.
        RS_Layer *layer = getGraphic() != nullptr ? validatedLayer(m_layer) : m_layer;
        return layer == nullptr || !layer->isFrozen();
    }
    /*RS_EntityContainer* parent = getParent();
if (parent && parent->isUndone()) {
        return false;
}*/
    const RS_Layer* resolvedLayer = getLayerResolved();
    if (resolvedLayer == nullptr) {
        return true;
    }
    return !resolvedLayer->isFrozen();
}

void RS_Entity::setVisible(const bool v) {
    if (v) {
        setFlag(RS2::FlagVisible);
    }
    else {
        delFlag(RS2::FlagVisible);
    }
}

/**
 * Sets the highlight status of the entity. Highlighted entities
 * usually indicate a feedback to a user action.
 */
void RS_Entity::setHighlighted(const bool on) {
    if (on) {
        setFlag(RS2::FlagHighlighted);
    }
    else {
        delFlag(RS2::FlagHighlighted);
    }
}

bool RS_Entity::isTransparent() const {
    return getFlag(RS2::FlagTransparent);
}

void RS_Entity::setTransparent(const bool on) {
    if (on) {
        setFlag(RS2::FlagTransparent);
    }
    else {
        delFlag(RS2::FlagTransparent);
    }
}

RS_Vector RS_Entity::getStartpoint() const {
    return RS_Vector{false};
}

RS_Vector RS_Entity::getEndpoint() const {
    return {};
}

RS_VectorSolutions RS_Entity::getTangentPoint(const RS_Vector& /*point*/) const {
    return {};
}

RS_Vector RS_Entity::getTangentDirection(const RS_Vector& /*point*/) const {
    return {};
}

/**
 * @return true if the entity is highlighted.
 */
bool RS_Entity::isHighlighted() const {
    return getFlag(RS2::FlagHighlighted);
}

RS_Vector RS_Entity::getSize() const {
    return m_maxV - m_minV;
}

/**
 * @return true if the layer this entity is on is locked.
 */
bool RS_Entity::isLocked() const {
    const auto layer = getLayer(true);
    return layer != nullptr && layer->isLocked();
}

// FIXME - add something like isEditable() for entity
bool RS_Entity::isEditable() const {
    const auto layer = m_layer;
    if (layer == nullptr) {
        if (m_parent != nullptr) {
            return m_parent->isEditable();
        }
        return true;
    }
    return layer->isLocked();
}

RS_Vector RS_Entity::getCenter() const {
    return {};
}

double RS_Entity::getRadius() const {
    return RS_MAXDOUBLE;
}

void RS_Entity::setRadius([[maybe_unused]] double r) {
}

/**
 * @return The parent graphic in which this entity is stored
 * or the parent's parent graphic or nullptr if none of the parents
 * are stored in a graphic.
 */
RS_Graphic* RS_Entity::getGraphic() const {
    if (rtti() == RS2::EntityGraphic) {
        const auto* ret = static_cast<const RS_Graphic*>(this);
        return const_cast<RS_Graphic*>(ret);
    }
    if (m_parent == nullptr) {
        return nullptr;
    }
    return m_parent->getGraphic();
}

/**
 * @return The parent block in which this entity is stored
 * or the parent's parent block or nullptr if none of the parents
 * are stored in a block.
 */
RS_Block* RS_Entity::getBlock() const {
    if (rtti() == RS2::EntityBlock) {
        const auto ret = static_cast<const RS_Block*>(this);
        return const_cast<RS_Block*>(ret);
    }
    if (m_parent == nullptr) {
        return nullptr;
    }
    return m_parent->getBlock();
}

/** return the equation of the entity
for quadratic,

return a vector contains:
m0 x^2 + m1 xy + m2 y^2 + m3 x + m4 y + m5 =0

for linear:
m0 x + m1 y + m2 =0
**/
LC_Quadratic RS_Entity::getQuadratic() const {
    return LC_Quadratic{};
}

/**
 * @return The parent insert in which this entity is stored
 * or the parent's parent block or nullptr if none of the parents
 * are stored in a block.
 */
RS_Insert* RS_Entity::getInsert() const {
    if (rtti() == RS2::EntityInsert) {
        const auto ret = static_cast<const RS_Insert*>(this);
        return const_cast<RS_Insert*>(ret);
    }
    if (m_parent == nullptr) {
        return nullptr;
    }
    return m_parent->getInsert();
}

/**
 * @return The parent block or insert in which this entity is stored
 * or the parent's parent block or insert or nullptr if none of the parents
 * are stored in a block or insert.
 */
RS_Entity* RS_Entity::getBlockOrInsert() const {
    RS_Entity* ret{nullptr};
    switch (rtti()) {
        case RS2::EntityBlock:
        case RS2::EntityInsert:
            ret = const_cast<RS_Entity*>(this);
            break;
        default:
            if (m_parent != nullptr) {
                return m_parent->getBlockOrInsert();
            }
    }
    return ret;
}

/**
 * @return The parent document in which this entity is stored
 * or the parent's parent document or nullptr if none of the parents
 * are stored in a document. Note that a document is usually
 * either a Graphic or a Block.
 */
RS_Document* RS_Entity::getDocument() const {
    if (isDocument()) {
        const auto ret = static_cast<const RS_Document*>(this);
        return const_cast<RS_Document*>(ret);
    }
    if (m_parent == nullptr) {
        return nullptr;
    }
    return m_parent->getDocument();
}

/**
 * Sets a variable value for the parent graphic object.
 *
 * @param key Variable name (e.g. "$DIMASZ")
 * @param val Default value
 * @param code
 */
void RS_Entity::addGraphicVariable(const QString& key, const double val, const int code) const {
    const auto graphic = getGraphic();
    if (graphic != nullptr) {
        graphic->addVariable(key, val, code);
    }
}

/**
 * Sets a variable value for the parent graphic object.
 *
 * @param key Variable name (e.g. "$DIMASZ")
 * @param val Default value
 * @param code
 */
void RS_Entity::addGraphicVariable(const QString& key, const int val, const int code) const {
    RS_Graphic* graphic = getGraphic();
    if (graphic != nullptr) {
        graphic->addVariable(key, val, code);
    }
}

/**
 * Sets a variable value for the parent graphic object.
 *
 * @param key Variable name (e.g. "$DIMASZ")
 * @param val Default value
 * @param code
 */
void RS_Entity::addGraphicVariable(const QString& key, const QString& val, const int code) const {
    RS_Graphic* graphic = getGraphic();
    if (graphic != nullptr) {
        graphic->addVariable(key, val, code);
    }
}

/**
 * A safe member function to return the given variable.
 *
 * @param key Variable name (e.g. "$DIMASZ")
 * @param def Default value
 *
 * @return value of variable or default value if the given variable
 *    doesn't exist.
 */
double RS_Entity::getGraphicVariableDouble(const QString& key, const double def) const {
    const RS_Graphic* graphic = getGraphic();
    double ret = def;
    if (graphic != nullptr) {
        ret = graphic->getVariableDouble(key, def);
    }
    return ret;
}

/**
 * A safe member function to return the given variable.
 *
 * @param key Variable name (e.g. "$DIMASZ")
 * @param def Default value
 *
 * @return value of variable or default value if the given variable
 *    doesn't exist.
 */
int RS_Entity::getGraphicVariableInt(const QString& key, const int def) const {
    const RS_Graphic* graphic = getGraphic();
    int ret = def;
    if (graphic != nullptr) {
        ret = graphic->getVariableInt(key, def);
    }
    return ret;
}

/**
 * A safe member function to return the given variable.
 *
 * @param key Variable name (e.g. "$DIMASZ")
 * @param def Default value
 *
 * @return value of variable or default value if the given variable
 *    doesn't exist.
 */
QString RS_Entity::getGraphicVariableString(const QString& key, const QString& def) const {
    const RS_Graphic* graphic = getGraphic();
    QString ret = def;
    if (graphic != nullptr) {
        ret = graphic->getVariableString(key, def);
    }
    return ret;
}

/**
 * @return The unit the parent graphic works on or None if there's no
 * parent graphic.
 */
RS2::Unit RS_Entity::getGraphicUnit() const {
    const RS_Graphic* graphic = getGraphic();
    RS2::Unit ret = RS2::None;
    if (graphic != nullptr) {
        ret = graphic->getUnit();
    }
    return ret;
}

RS_Layer* RS_Entity::getLayerResolved() const {
    // we have no layer but a parent that might have one.
    // return parent's layer instead:
    RS_Layer *l = nullptr;
    if (m_layer == nullptr /*|| layer->getName()=="ByBlock"*/) {
        if (m_parent != nullptr) {
            return m_parent->getLayerResolved();
        }
        return nullptr;
    }
    l = m_layer;
    // When the entity is in a document, never hand out dangling layer
    // pointers (block expand / hover quick-info crashed on getName()).
    if (getGraphic() != nullptr)
        return validatedLayer(l);
    return l;
}

RS_Layer *RS_Entity::validatedLayer(RS_Layer *layer) const {
    if (layer == nullptr)
        return nullptr;
    RS_Graphic *g = getGraphic();
    if (g == nullptr)
        return nullptr;
    RS_LayerList *list = g->getLayerList();
    // contains() only compares pointers — safe even if layer is dangling.
    if (list == nullptr || !list->contains(layer))
        return nullptr;
    return layer;
}

bool RS_Entity::layerNameEquals(RS_Layer *layer, const QString &name) const {
    RS_Layer *valid = validatedLayer(layer);
    return valid != nullptr && valid->getName() == name;
}

/**
 * Returns a pointer to the layer this entity is on or nullptr.
 *
 * @para resolve true: if the layer is ByBlock, the layer of the
 *               block this entity is in is returned.
 *               false: the layer of the entity is returned.
 *
 * @return pointer to the layer this entity is on. If the layer
 * is set to nullptr the layer of the next parent that is not on
 * layer nullptr is returned. If all parents are on layer nullptr, nullptr
 * is returned. When resolve is true and the entity belongs to a graphic,
 * unregistered (dangling) layer pointers are treated as nullptr.
 */
RS_Layer* RS_Entity::getLayer(const bool resolve) const {
    if (resolve) {
        // we have no layer but a parent that might have one.
        // return parent's layer instead:
        if (m_layer == nullptr /*|| layer->getName()=="ByBlock"*/) {
            if (m_parent != nullptr) {
                return m_parent->getLayer(true);
            }
            return nullptr;
        }
        if (getGraphic() != nullptr)
            return validatedLayer(m_layer);
        return m_layer;
    }

    // return our layer. might still be nullptr (unresolved / raw pointer):
    return m_layer;
}

/**
 * Sets the layer of this entity to the layer with the given name
 */
void RS_Entity::setLayer(const QString& name) {
    RS_Graphic* graphic = getGraphic();
    if (graphic != nullptr) {
        m_layer = graphic->findLayer(name);
    }
    else {
        m_layer = nullptr;
    }
}

/**
 * Sets the layer of this entity to the layer given.
 */
void RS_Entity::setLayer(RS_Layer* l) {
    m_layer = l;
}

/**
 * Sets the layer of this entity to the current layer of
 * the graphic this entity is in. If this entity (and none
 * of its parents) are in a graphic the layer is set to nullptr.
 */
void RS_Entity::setLayerToActive() {
    const RS_Graphic* graphic = getGraphic();
    setLayer(graphic != nullptr ? graphic->getActiveLayer() : nullptr);
}

void RS_Entity::setPenAndLayerToActive() {
    setLayerToActive();
    const auto doc = getDocument();
    if (doc != nullptr) {
        m_pImpl->pen = doc->getActivePen();
    }
}

RS_Pen RS_Entity::getPenResolved() const {
    RS_Pen p = m_pImpl->pen;
    const RS_Entity *owner = this;
    // Invalid container pens mean transparent inheritance, not a default pen.
    // Graphic is a document boundary, never a containing INSERT's block pen.
    while (!p.isValid() && owner->m_parent != nullptr && owner->m_parent->rtti() != RS2::EntityGraphic) {
        owner = owner->m_parent;
        p = owner->getPen(false);
    }
    if (!p.isValid()) return p;
    const RS_Entity *colorOwner=owner, *widthOwner=owner, *typeOwner=owner;
    // Only a ByBlock component looks further up. This function runs for every
    // entity of every repaint, and most pens have no such component.
    if (p.isColorByBlock() || p.isWidthByBlock() || p.isLineTypeByBlock()) {
        for (const RS_Entity *ancestor=owner->m_parent;
             ancestor != nullptr && ancestor->rtti() != RS2::EntityGraphic;
             ancestor=ancestor->m_parent) {
            const RS_Pen inherited=ancestor->getPen(false);
            if (!inherited.isValid()) continue;
            if (p.isColorByBlock()) { p.setColorFromPen(inherited);colorOwner=ancestor; }
            if (p.isWidthByBlock()) { p.setWidthFromPen(inherited);widthOwner=ancestor; }
            if (p.isLineTypeByBlock()) { p.setLineTypeFromPen(inherited);typeOwner=ancestor; }
            if (!p.isColorByBlock()&&!p.isWidthByBlock()&&!p.isLineTypeByBlock()) break;
        }
    }

    // Each ByLayer component belongs to the nearest valid pen that supplied
    // that component. A child's own layer must not replace an INSERT's layer
    // after ByBlock has explicitly inherited the INSERT's ByLayer component.
    const bool colorByLayer = p.isColorByLayer();
    const bool widthByLayer = p.isWidthByLayer();
    const bool lineByLayer = p.isLineTypeByLayer();
    if (colorByLayer || widthByLayer || lineByLayer) {
        // Drop dangling layer pointers left on block members after import
        // (updateInserts crash: getName/getPen on freed RS_Layer).
        // An ancestor that has no layer leaves the layer of this entity in
        // charge, as it was before the components were told apart.
        const auto layerOf = [this](const RS_Entity *supplier) {
            RS_Layer *layer = supplier->validatedLayer(supplier->getLayerResolved());
            if (layer == nullptr && supplier != this)
                layer = validatedLayer(getLayerResolved());
            return layer;
        };
        if (colorOwner == widthOwner && widthOwner == typeOwner) {
            // The rule: one entity supplies all three components. One lookup
            // and one copy of the layer's pen, on every repaint of every entity.
            if (RS_Layer *layer = layerOf(colorOwner)) {
                const RS_Pen layerPen = layer->getPen();
                if (colorByLayer) p.setColorFromPen(layerPen);
                if (widthByLayer) p.setWidthFromPen(layerPen);
                if (lineByLayer) p.setLineTypeFromPen(layerPen);
            }
        } else {
            if (colorByLayer) if (RS_Layer *layer = layerOf(colorOwner)) p.setColorFromPen(layer->getPen());
            if (widthByLayer) if (RS_Layer *layer = layerOf(widthOwner)) p.setWidthFromPen(layer->getPen());
            if (lineByLayer) if (RS_Layer *layer = layerOf(typeOwner)) p.setLineTypeFromPen(layer->getPen());
        }
    }
    return p;
}

/**
 * Gets the pen needed to draw this entity.
 * The attributes can also come from the layer this entity is on
 * if the flags are set accordingly.
 *
 * @param resolve true: Resolve the pen to a drawable pen (e.g. the pen
 *         from the layer or parent..)
 *         false: Don't resolve and return a pen or ByLayer, ByBlock, ...
 *
 * @return Pen for this entity.
 */
RS_Pen RS_Entity::getPen(const bool resolve) const {
    return resolve ? getPenResolved() : m_pImpl->pen;
}

void RS_Entity::setPen(const RS_Pen& pen) const {
    m_pImpl->pen = pen;
}

/**
 * Sets the pen of this entity to the current pen of
 * the graphic this entity is in. If this entity (and none
 * of its parents) are in a graphic the pen is not changed.
 */
void RS_Entity::setPenToActive() const {
    const RS_Document* doc = getDocument();
    if (doc != nullptr) {
        m_pImpl->pen = doc->getActivePen();
    }
    else {
        //RS_DEBUG->print(RS_Debug::D_WARNING, "RS_Entity::setPenToActive(): "
        //                "No document / active pen linked to this entity.");
    }
    //else {
    //   pen = RS_Pen();
    //}
}

/**
 * Implementations must stretch the given range of the entity
 * by the given offset. This default implementation moves the
 * whole entity if it is completely inside the given range.
 */
void RS_Entity::stretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner, const RS_Vector& offset) {
    //e->calculateBorders();
    if (getMin().isInWindow(firstCorner, secondCorner) && getMax().isInWindow(firstCorner, secondCorner)) {
        move(offset);
    }
}

// fixme - sand - it seems  this method is   not used
/**
 * @return Factor for scaling the line styles considering the current
 * paper scaling and the fact that styles are stored in Millimeter.
 */
/*double RS_Entity::getStyleFactor(RS_GraphicView* view) {
    double styleFactor = 1.0;
    if (!view) return styleFactor;


    if (view->isPrinting()==false && view->isDraftMode()) {
        styleFactor = 1.0/view->getFactor().x;
    } else {
//styleFactor = getStyleFactor();
// the factor caused by the unit:
        RS2::Unit unit = RS2::None;
        RS_Graphic* g = getGraphic();
        if (g) {
            unit = g->getUnit();
//double scale = g->getPaperScale();
            styleFactor = RS_Units::convert(1.0, RS2::Millimeter, unit);
// / scale;
        }

// the factor caused by the line width:
        if (((int)getPen(true).getWidth())>0) {
            styleFactor *= ((double)getPen(true).getWidth()/100.0);
        } else if (((int)getPen(true).getWidth())==0) {
            styleFactor *= 0.01;
        }
    }

    if (view->isPrinting() || view->isPrintPreview() || view->isDraftMode()==false) {
        RS_Graphic* graphic = getGraphic();
        if (graphic && graphic->getPaperScale()>1.0e-6) {
            styleFactor /= graphic->getPaperScale();
        }
    }

//RS_DEBUG->print("stylefactor: %f", styleFactor);
//RS_DEBUG->print("viewfactor: %f", view->getFactor().x);

    if (styleFactor*view->getFactor().x<0.2) {
        styleFactor = -1.0;
    }

    return styleFactor;
}
*/

/**
 * @return User defined variable connected to this entity or nullptr if not found.
 */
QString RS_Entity::getUserDefVar(const QString& key) const {
    const auto it = m_pImpl->varList.find(key);
    return (it == m_pImpl->varList.end()) ? QString{} : it->second;
}

/*
 * @coord
 * @normal
 * @bool
 * return a line tangent to entity and orthogonal to the line (*normal)
 */
RS_Vector RS_Entity::getNearestOrthTan(const RS_Vector& /*coord*/, const RS_Line& /*normal*/, bool /*onEntity = false*/) const {
    return RS_Vector(false);
}

/**
 * Add a user defined variable to this entity.
 */
void RS_Entity::setUserDefVar(QString key, QString val) const {
    m_pImpl->varList.emplace(key, val);
}

/**
 * Deletes the given user defined variable.
 */
void RS_Entity::delUserDefVar(const QString& key) const {
    m_pImpl->varList.erase(key);
}

/**
 * @return A list of all keys connected to this entity.
 */
std::vector<QString> RS_Entity::getAllKeys() const {
    std::vector<QString> ret;
    for (const auto& [key, val] : m_pImpl->varList) {
        ret.push_back(key);
    }
    return ret;
}

const std::vector<std::shared_ptr<DRW_Variant>> &
RS_Entity::getDrwExtData() const {
  return m_pImpl->drwExtData;
}

void RS_Entity::setDrwExtData(
    std::vector<std::shared_ptr<DRW_Variant>> extData) {
  m_pImpl->drwExtData = std::move(extData);
  if (m_pImpl->drwExtData.empty())
    m_pImpl->drwExtDataNeedsReview = false;
}

bool RS_Entity::hasDrwExtData() const { return !m_pImpl->drwExtData.empty(); }
bool RS_Entity::drwExtDataNeedsReview() const {
  return m_pImpl->drwExtDataNeedsReview || m_pImpl->ellipsePlaneNeedsReview;
}

void lc::drwsidecar::Access::retainEllipsePlane(RS_Entity& entity, double z,
                                                 bool supported) {
  entity.m_pImpl->hasEllipsePlane = true;
  entity.m_pImpl->ellipsePlaneZ = z;
  entity.m_pImpl->ellipsePlaneNeedsReview = !supported || !std::isfinite(z);
}

lc::drwsidecar::EllipsePlane lc::drwsidecar::Access::ellipsePlane(
    const RS_Entity& entity, double& z) {
  if (!entity.m_pImpl->hasEllipsePlane) return EllipsePlane::Absent;
  z = entity.m_pImpl->ellipsePlaneZ;
  return entity.m_pImpl->ellipsePlaneNeedsReview ? EllipsePlane::Unsafe
                                                  : EllipsePlane::Safe;
}

namespace {
// A fully contained stretch still calls the virtual move, but only its
// in-window XDATA positions should be translated.
thread_local const RS_Entity* stretchMoveEntity = nullptr;

class StretchMoveScope {
public:
  explicit StretchMoveScope(const RS_Entity* entity) : previous(stretchMoveEntity) { stretchMoveEntity = entity; }
  ~StretchMoveScope() { stretchMoveEntity = previous; }
private:
  const RS_Entity* previous;
};

struct SidecarContext {
  lc::drwsidecar::Roles roles = lc::drwsidecar::Roles::XData;
  std::size_t depth = 0;

  bool observe(const std::shared_ptr<DRW_Variant>& item) {
    if (!item) return false;
    if (item->code() == 1002 && item->type() == DRW_Variant::STRING && item->content.s) {
      if (std::strcmp(item->c_str(), "{") == 0)
        ++depth;
      else if (std::strcmp(item->c_str(), "}") == 0 && depth != 0)
        --depth;
    } else if (item->code() == 1001 && depth == 0) {
      roles = item->type() == DRW_Variant::STRING && item->content.s
                  ? lc::drwsidecar::roles(item->c_str())
                  : lc::drwsidecar::Roles::XData;
      return true;
    }
    return false;
  }
};

template <typename Transform>
void transformDrwCoordinates(std::vector<std::shared_ptr<DRW_Variant>>& data,
                             bool& needsReview, bool planeTranslationSafe,
                             bool geometryMayChange, Transform transform, bool planeSafe = false) {
  if (data.empty())
    return;
  auto updated = data;
  bool changed = false;
  bool updatedNeedsReview = needsReview;
  SidecarContext context;
  for (auto& item : updated) {
    if (!item) continue;
    if (context.observe(item)) {
      if (geometryMayChange &&
          (context.roles == lc::drwsidecar::Roles::Unqualified ||
           (context.roles == lc::drwsidecar::Roles::Plane && !planeTranslationSafe && !planeSafe) ||
           (context.roles == lc::drwsidecar::Roles::Snapshot && !planeTranslationSafe)))
        updatedNeedsReview = true;
      continue;
    }
    if (context.roles == lc::drwsidecar::Roles::Plane ||
        context.roles == lc::drwsidecar::Roles::Snapshot ||
        context.roles == lc::drwsidecar::Roles::Unqualified)
      continue;
    int code = item->code();
    if (context.roles == lc::drwsidecar::Roles::Corners) {
      if (code < 1010 || code > 1013) continue;
      if (item->type() != DRW_Variant::COORD || !item->content.v) {
        updatedNeedsReview = true;
        continue;
      }
      code = 1011; // each source corner is a world-space position
    }
    if (item->type() != DRW_Variant::COORD || !item->content.v)
      continue;
    DRW_Coord coord = *item->content.v;
    if (!transform(code, coord))
      continue;
    if (!std::isfinite(coord.x) || !std::isfinite(coord.y) || !std::isfinite(coord.z)) {
      updatedNeedsReview = true;
      continue;
    }
    auto copy = std::make_shared<DRW_Variant>(*item);
    *copy->content.v = coord;
    item = std::move(copy);
    changed = true;
  }
  if (changed)
    data.swap(updated);
  // Some existing transforms also mark review from their callback.
  needsReview = needsReview || updatedNeedsReview;
}
} // namespace

void RS_Entity::translateDrwExtData(const RS_Vector& offset) {
  if (stretchMoveEntity == this)
    return;
  if (offset.x == 0.0 && offset.y == 0.0 && offset.z == 0.0)
    return;
  if (m_pImpl->hasEllipsePlane &&
      (offset.z != 0.0 || !std::isfinite(offset.x) || !std::isfinite(offset.y)))
    m_pImpl->ellipsePlaneNeedsReview = true;
  transformDrwCoordinates(m_pImpl->drwExtData, m_pImpl->drwExtDataNeedsReview,
                          offset.z == 0.0 && std::isfinite(offset.x) && std::isfinite(offset.y),
                          true, [&offset](int code, DRW_Coord& coord) {
    if (code != 1011)
      return false;
    coord.x += offset.x;
    coord.y += offset.y;
    coord.z += offset.z;
    return true;
  });
}

void RS_Entity::rotateDrwExtData(const RS_Vector& center, const RS_Vector& angleVector) {
  rotateDrwExtData(center, angleVector, false);
}

void RS_Entity::rotateDrwExtData(const RS_Vector& center, const RS_Vector& angleVector, bool planeSafe) {
  if (angleVector.x == 1.0 && angleVector.y == 0.0)
    return;
  if (m_pImpl->hasEllipsePlane) m_pImpl->ellipsePlaneNeedsReview = true;
  transformDrwCoordinates(m_pImpl->drwExtData, m_pImpl->drwExtDataNeedsReview, false, true,
                          [&](int code, DRW_Coord& coord) {
    if (code < 1011 || code > 1013)
      return false;
    RS_Vector v{coord.x, coord.y, coord.z};
    if (code == 1011)
      v.rotate(center, angleVector);
    else
      v.rotate(angleVector);
    coord.x = v.x;
    coord.y = v.y;
    coord.z = v.z;
    return true;
  }, planeSafe);
}

void RS_Entity::markDrwScaleUncertain(const RS_Vector& factor) {
  if (factor.x == 1.0 && factor.y == 1.0)
    return;
  if (m_pImpl->hasEllipsePlane) m_pImpl->ellipsePlaneNeedsReview = true;
  for (const auto& item : m_pImpl->drwExtData) {
    if (item && ((item->code() >= 1011 && item->code() <= 1013) ||
                 item->code() == 1041 || item->code() == 1042)) {
      m_pImpl->drwExtDataNeedsReview = true;
      return;
    }
  }
}

void RS_Entity::scaleDrwExtData(const RS_Vector& center, const RS_Vector& factor) {
  scaleDrwExtData(center, factor, false);
}

void RS_Entity::scaleDrwExtData(const RS_Vector& center, const RS_Vector& factor, bool planeSafe) {
  if (factor.x == 1.0 && factor.y == 1.0)
    return;
  if (m_pImpl->hasEllipsePlane) m_pImpl->ellipsePlaneNeedsReview = true;
  const bool uniform = factor.x > 0.0 && factor.x == factor.y && std::isfinite(factor.x);
  SidecarContext context;
  for (const auto& item : m_pImpl->drwExtData) {
    if (!item) continue;
    context.observe(item);
    if (context.roles != lc::drwsidecar::Roles::XData) continue;
    const int code = item->code();
    if ((code == 1011 || code == 1012) &&
        (item->type() != DRW_Variant::COORD || !item->content.v ||
         !std::isfinite(factor.x) || !std::isfinite(factor.y)))
      m_pImpl->drwExtDataNeedsReview = true;
    // Negative factors can include a reflection, whose direction semantics
    // have not yet been established for this scaling operation.
    if (code == 1013 && (factor.x < 0.0 || factor.y < 0.0 ||
                         !std::isfinite(factor.x) || !std::isfinite(factor.y)))
      m_pImpl->drwExtDataNeedsReview = true;
    if (code == 1041 || code == 1042) {
      if (!uniform || item->type() != DRW_Variant::DOUBLE ||
          !std::isfinite(item->d_val()) || item->d_val() < 0.0 ||
          !std::isfinite(item->d_val() * factor.x))
        m_pImpl->drwExtDataNeedsReview = true;
    }
  }
  transformDrwCoordinates(m_pImpl->drwExtData, m_pImpl->drwExtDataNeedsReview, false, true,
                          [&](int code, DRW_Coord& coord) {
    if (code != 1011 && code != 1012)
      return false;
    const double ox = code == 1011 ? center.x : 0.0;
    const double oy = code == 1011 ? center.y : 0.0;
    const double x = ox + (coord.x - ox) * factor.x;
    const double y = oy + (coord.y - oy) * factor.y;
    if (!std::isfinite(x) || !std::isfinite(y)) {
      m_pImpl->drwExtDataNeedsReview = true;
      return false;
    }
    coord.x = x;
    coord.y = y;
    return true;
  }, planeSafe);
  if (uniform) {
    auto updated = m_pImpl->drwExtData;
    bool changed = false;
    SidecarContext scalarContext;
    for (auto& item : updated) {
      if (!item) continue;
      scalarContext.observe(item);
      if (scalarContext.roles != lc::drwsidecar::Roles::XData || item->type() != DRW_Variant::DOUBLE ||
          (item->code() != 1041 && item->code() != 1042) ||
          !std::isfinite(item->d_val()) || item->d_val() < 0.0 ||
          !std::isfinite(item->d_val() * factor.x))
        continue;
      auto copy = std::make_shared<DRW_Variant>(*item);
      copy->content.d *= factor.x;
      item = std::move(copy);
      changed = true;
    }
    if (changed)
      m_pImpl->drwExtData.swap(updated);
  }
}

void RS_Entity::mirrorDrwExtData(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2) {
  mirrorDrwExtData(axisPoint1, axisPoint2, false);
}

void RS_Entity::mirrorDrwExtData(const RS_Vector& axisPoint1, const RS_Vector& axisPoint2, bool planeSafe) {
  const double dx = axisPoint2.x - axisPoint1.x;
  const double dy = axisPoint2.y - axisPoint1.y;
  const double lengthSquared = dx * dx + dy * dy;
  if (lengthSquared < RS_TOLERANCE2)
    return;
  if (m_pImpl->hasEllipsePlane) m_pImpl->ellipsePlaneNeedsReview = true;
  transformDrwCoordinates(m_pImpl->drwExtData, m_pImpl->drwExtDataNeedsReview, false, true,
                          [&](int code, DRW_Coord& coord) {
    if (code < 1011 || code > 1013)
      return false;
    const double ox = code == 1011 ? axisPoint1.x : 0.0;
    const double oy = code == 1011 ? axisPoint1.y : 0.0;
    const double projection = ((coord.x - ox) * dx + (coord.y - oy) * dy) / lengthSquared;
    coord.x = 2.0 * (ox + projection * dx) - coord.x;
    coord.y = 2.0 * (oy + projection * dy) - coord.y;
    return true;
  }, planeSafe);
}


void RS_Entity::swapDrwExtData(RS_Entity& other) noexcept {
  m_pImpl->drwExtData.swap(other.m_pImpl->drwExtData);
  std::swap(m_pImpl->drwExtDataNeedsReview, other.m_pImpl->drwExtDataNeedsReview);
}

void RS_Entity::stretchDrwExtData(const RS_Vector& firstCorner, const RS_Vector& secondCorner,
                                  const RS_Vector& offset) {
  if (offset.x == 0.0 && offset.y == 0.0 && offset.z == 0.0)
    return;
  // RS_Ellipse uses this path only for a fully selected translation.
  if (m_pImpl->hasEllipsePlane &&
      (offset.z != 0.0 || !std::isfinite(offset.x) || !std::isfinite(offset.y)))
    m_pImpl->ellipsePlaneNeedsReview = true;
  const auto minimum = getMin();
  const auto maximum = getMax();
  const double left = std::min(firstCorner.x, secondCorner.x);
  const double right = std::max(firstCorner.x, secondCorner.x);
  const double bottom = std::min(firstCorner.y, secondCorner.y);
  const double top = std::max(firstCorner.y, secondCorner.y);
  const bool boundsUsable = minimum.valid && maximum.valid && firstCorner.valid && secondCorner.valid &&
      std::isfinite(minimum.x) && std::isfinite(minimum.y) &&
      std::isfinite(maximum.x) && std::isfinite(maximum.y) &&
      std::isfinite(firstCorner.x) && std::isfinite(firstCorner.y) &&
      std::isfinite(secondCorner.x) && std::isfinite(secondCorner.y) &&
      minimum.x <= maximum.x && minimum.y <= maximum.y;
  const bool disjoint = boundsUsable &&
      (maximum.x < left || minimum.x > right || maximum.y < bottom || minimum.y > top);
  // A disjoint window proves a no-op only for the ordinary line-only
  // polyline implementation. A subclass or custom segment can override
  // stretch and change geometry even when the window misses its bounds.
  const auto* polyline = dynamic_cast<const RS_Polyline*>(this);
  bool definitelyUnchanged = false;
  if (disjoint && polyline && typeid(*this) == typeid(RS_Polyline)) {
    const auto start = polyline->getStartpoint();
    const auto end = polyline->getEndpoint();
    definitelyUnchanged = start.valid && end.valid &&
        std::isfinite(start.x) && std::isfinite(start.y) &&
        std::isfinite(end.x) && std::isfinite(end.y) &&
        !start.isInWindow(firstCorner, secondCorner) && !end.isInWindow(firstCorner, secondCorner) &&
        std::all_of(polyline->cbegin(), polyline->cend(), [](const RS_Entity* child) {
          return !child || typeid(*child) == typeid(RS_Line);
        });
  }
  transformDrwCoordinates(m_pImpl->drwExtData, m_pImpl->drwExtDataNeedsReview,
                          offset.z == 0.0 && std::isfinite(offset.x) && std::isfinite(offset.y),
                          !definitelyUnchanged, [&](int code, DRW_Coord& coord) {
    if (code != 1011 || !RS_Vector{coord.x, coord.y, coord.z}.isInWindow(firstCorner, secondCorner))
      return false;
    coord.x += offset.x;
    coord.y += offset.y;
    coord.z += offset.z;
    return true;
  });
}

void RS_Entity::moveForStretch(const RS_Vector& firstCorner, const RS_Vector& secondCorner,
                               const RS_Vector& offset) {
  auto previousData = m_pImpl->drwExtData;
  const bool previousNeedsReview = m_pImpl->drwExtDataNeedsReview;
  const bool previousPlaneNeedsReview = m_pImpl->ellipsePlaneNeedsReview;
  try {
    stretchDrwExtData(firstCorner, secondCorner, offset);
    const StretchMoveScope scope(this);
    move(offset);
  } catch (...) {
    // Restore the sidecar; geometry follows the move implementation's
    // own exception guarantees.
    m_pImpl->drwExtData.swap(previousData);
    m_pImpl->drwExtDataNeedsReview = previousNeedsReview;
    m_pImpl->ellipsePlaneNeedsReview = previousPlaneNeedsReview;
    throw;
  }
}

quint32 RS_Entity::materialHandle() const { return m_pImpl->m_materialHandle; }
void RS_Entity::setMaterialHandle(quint32 h) { m_pImpl->m_materialHandle = h; }
quint32 RS_Entity::plotStyleHandle() const {
  return m_pImpl->m_plotStyleHandle;
}
void RS_Entity::setPlotStyleHandle(quint32 h) {
  m_pImpl->m_plotStyleHandle = h;
}
int RS_Entity::shadowMode() const { return m_pImpl->m_shadowMode; }
void RS_Entity::setShadowMode(int mode) { m_pImpl->m_shadowMode = mode; }
quint32 RS_Entity::shadowHandle() const { return m_pImpl->m_shadowHandle; }
void RS_Entity::setShadowHandle(quint32 h) { m_pImpl->m_shadowHandle = h; }
quint32 RS_Entity::fullVisualStyleHandle() const {
  return m_pImpl->m_fullVisualStyleH;
}
quint32 RS_Entity::faceVisualStyleHandle() const {
  return m_pImpl->m_faceVisualStyleH;
}
quint32 RS_Entity::edgeVisualStyleHandle() const {
  return m_pImpl->m_edgeVisualStyleH;
}
void RS_Entity::setVisualStyleHandles(quint32 full, quint32 face,
                                      quint32 edge) {
  m_pImpl->m_fullVisualStyleH = full;
  m_pImpl->m_faceVisualStyleH = face;
  m_pImpl->m_edgeVisualStyleH = edge;
}
const std::vector<quint32>& RS_Entity::reactorHandles() const {
  return m_pImpl->m_reactorHandles;
}
void RS_Entity::setReactorHandles(std::vector<quint32> handles) {
  m_pImpl->m_reactorHandles = std::move(handles);
}
quint32 RS_Entity::xDictHandle() const { return m_pImpl->m_xDictHandle; }
void RS_Entity::setXDictHandle(quint32 h) { m_pImpl->m_xDictHandle = h; }
quint32 RS_Entity::sourceHandle() const { return m_pImpl->m_sourceHandle; }
void RS_Entity::setSourceHandle(quint32 h) { m_pImpl->m_sourceHandle = h; }

unsigned long long RS_Entity::lineage() const { return m_pImpl->m_lineage; }
void RS_Entity::setLineage(const unsigned long long lineage) { m_pImpl->m_lineage = lineage; }
unsigned long long RS_Entity::newLineage() {
    static unsigned long long counter = 0;
    return ++counter;
}
unsigned long long RS_Entity::ownerLineage() const { return m_pImpl->m_ownerLineage; }
void RS_Entity::setOwnerLineage(const unsigned long long lineage) { m_pImpl->m_ownerLineage = lineage; }

void RS_Entity::clearDwgProvenance(const unsigned what) {
    if ((what & Identity) != 0) {
        m_pImpl->m_sourceHandle = 0;
        m_pImpl->m_xDictHandle = 0;
        m_pImpl->m_reactorHandles.clear();
    }
    if ((what & TableRefs) != 0) {
        m_pImpl->m_materialHandle = 0;
        m_pImpl->m_plotStyleHandle = 0;
        m_pImpl->m_shadowHandle = 0;
        m_pImpl->m_fullVisualStyleH = 0;
        m_pImpl->m_faceVisualStyleH = 0;
        m_pImpl->m_edgeVisualStyleH = 0;
    }
}

//! constructionLayer contains entities of infinite length, constructionLayer doesn't show up in print
bool RS_Entity::isConstruction(const bool typeCheck) const {
    if (typeCheck && (getParent() != nullptr) && rtti() != RS2::EntityLine) {
        // do not expand entities on construction layers, except lines
        return false;
    }

    // Issue #1773, hatch filling curves are not shown as infinite on construction layers
    if (getFlag(RS2::FlagHatchChild)) {
        return false;
    }
    /*if (isHatchMember(this))
        return false;*/

    // A polyline's segments and the lines a spline is drawn with carry no
    // layer of their own, so that they follow their owner's; they are its own
    // geometry and are drawn and caught as construction lines with it. The
    // parts a dimension, a leader or a glyph is built from carry none either,
    // and are not drawn as construction lines, so only a polyline and a
    // spline are looked through. The layer is walked to rather than resolved
    // with getLayer(): this is called for every entity of a frame, and no
    // name is read from the layer.
    const RS_Entity* entity = this;
    while (entity->m_layer == nullptr && entity->m_parent != nullptr &&
           (entity->m_parent->rtti() == RS2::EntityPolyline ||
            entity->m_parent->rtti() == RS2::EntitySpline)) {
        entity = entity->m_parent;
    }
    return (entity->m_layer != nullptr) && entity->m_layer->isConstruction();
}

//! whether printing is enabled or disabled for the entity's layer
bool RS_Entity::isPrint() const {
    return nullptr == m_layer || m_layer->isPrint();
}

bool RS_Entity::trimmable() const {
    switch (rtti()) {
        case RS2::EntityArc:
        case RS2::EntityCircle: // fixme - check whether prepareTrim() is supported there?
        case RS2::EntityEllipse:
        case RS2::EntityHyperbola:
        case RS2::EntityLine:
        case RS2::EntityParabola:
        case RS2::EntitySplinePoints: // fixme - check whether prepareTrim() is supported there?
            return true;
        default:
            return false;
    }
}

RS_VectorSolutions RS_Entity::getRefPoints() const {
    return RS_VectorSolutions();
}

RS_Vector RS_Entity::doGetNearestRef(const RS_Vector& coord, double* dist) const {
    const RS_VectorSolutions&& s = getRefPoints();
    return s.getClosest(coord, dist);
}

RS_Vector RS_Entity::doGetNearestSelectedRef(const RS_Vector& coord, double* dist) const {
    if (isSelected()) {
        return getNearestRef(coord, dist);
    }
    return RS_Vector(false);
}

// fixme - sand - is it proper location of the operator? It adds references to child entities
/**
 * Dumps the elements data to stdout.
 */
std::ostream& operator <<(std::ostream& os, RS_Entity& e) {
    //os << "Warning: Virtual entity!\n";
    //return os;

    os << " {Entity id: " << e.m_id;
    if (e.m_parent != nullptr) {
        os << " | parent id: " << e.m_parent->getId() << "\n";
    }
    else {
        os << " | no parent\n";
    }

    os << " flags: " << (e.getFlag(RS2::FlagVisible) ? "RS2::FlagVisible" : "");
    os << (e.getFlag(RS2::FlagDeleted) ? " RS2::FlagUndone" : "");
    os << (e.getFlag(RS2::FlagSelected) ? " RS2::FlagSelected" : "");
    os << "\n";

    if (e.m_layer == nullptr) {
        os << " layer: nullptr ";
    }
    else {
        os << " layer: " << e.m_layer->getName().toLatin1().data() << " ";
        os << " layer address: " << e.m_layer << " ";
    }

    os << e.m_pImpl->pen << "\n";

    os << "variable list:\n";
    for (const auto& [fst, snd] : e.m_pImpl->varList) {
        os << fst.toLatin1().data() << ": " << snd.toLatin1().data() << ", ";
    }

    // There should be a better way then this...
    switch (e.rtti()) {
        case RS2::EntityPoint:
            os << static_cast<RS_Point&>(e);
            break;

        case RS2::EntityLine:
            os << static_cast<RS_Line&>(e);
            break;

        case RS2::EntityPolyline:
            os << static_cast<RS_Polyline&>(e);
            break;

        case RS2::EntityArc:
            os << static_cast<RS_Arc&>(e);
            break;

        case RS2::EntityCircle:
            os << static_cast<RS_Circle&>(e);
            break;

        case RS2::EntityEllipse:
            os << static_cast<RS_Ellipse&>(e);
            break;
        case RS2::EntityHyperbola:
            os << static_cast<LC_Hyperbola&>(e);
            break;

        case RS2::EntityInsert:
            os << static_cast<RS_Insert&>(e);
            break;

        case RS2::EntityMText:
            os << static_cast<RS_MText&>(e);
            break;

        case RS2::EntityText:
            os << static_cast<RS_Text&>(e);
            break;

        default:
            os << "Unknown Entity";
            break;
    }
    os << "}\n\n";

    return os;
}

bool RS_Entity::isParentIgnoredOnModifications() const {
    return m_parent != nullptr && m_parent->ignoredOnModification();
}

unsigned long long RS_Entity::getId() const {
    return m_pImpl != nullptr ? m_id : 0ULL;
}

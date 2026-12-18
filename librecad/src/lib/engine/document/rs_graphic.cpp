/****************************************************************************
**
** This file is part of the LibreCAD project, a 2D CAD program
**
** Copyright (C) 2010 R. van Twisk (librecad@rvt.dds.nl)
** Copyright (C) 2001-2003 RibbonSoft. All rights reserved.
** Copyright (C) 2016 ravas (github.com/r-a-v-a-s)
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

#include "rs_graphic.h"

#include <iostream>
#include <unordered_set>

#include <QCryptographicHash>
#include <QFile>
#include <QSet>

#include "dxf_format.h"
#include "lc_containertraverser.h"
#include "lc_defaults.h"
#include "lc_dimarrowregistry.h"
#include "lc_dimstyleslist.h"
#include "lc_dimstyletovariablesmapper.h"
#include "rs_debug.h"
#include "rs_dialogfactory.h"
#include "rs_dialogfactoryinterface.h"
#include "rs_dimension.h"
#include "rs_hatch.h"
#include "rs_layer.h"
#include "rs_math.h"
#include "rs_settings.h"
#include "rs_units.h"

#include <filesystem>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <io.h>
#include <qt_windows.h>
#else
#include <sys/stat.h>
#endif

namespace {
    // A new file can have the original bytes, and an in-place edit can keep
    // the original size and timestamp. Check both identity and contents.
    QByteArray autosaveFingerprint(const QFileInfo& info) {
        if (!info.isFile() || info.isSymLink()) {
            return {};
        }
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        const int descriptor = file.handle();
        if (descriptor < 0) {
            return {};
        }
#ifdef Q_OS_WIN
        BY_HANDLE_FILE_INFORMATION data{};
        const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(descriptor));
        if (!GetFileInformationByHandle(handle, &data) || data.nNumberOfLinks != 1) {
            return {};
        }
        const quint64 volume = data.dwVolumeSerialNumber;
        const quint64 id = (quint64(data.nFileIndexHigh) << 32) | data.nFileIndexLow;
#else
        struct stat data{};
        if (fstat(descriptor, &data) != 0 || !S_ISREG(data.st_mode) || data.st_nlink != 1) {
            return {};
        }
        const quint64 volume = data.st_dev;
        const quint64 id = data.st_ino;
#endif
        if (id == 0) {
            return {};
        }
        const QByteArray identity = QByteArray::number(volume) + ':' + QByteArray::number(id) + ':';
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(identity);
        if (!hash.addData(&file) || file.error() != QFileDevice::NoError || file.pos() != info.size()) {
            return {};
        }
        return hash.result();
    }

    // default paper size A4: 210x297 mm
    const RS_Vector g_paperSizeA4{210., 297.};

    // validate coordinates
    bool validCoordinate(const double x) {
        return x >= RS_MINDOUBLE && x <= RS_MAXDOUBLE;
    }

    // validate vector
    bool validRange(const RS_Vector& vp) {
        return vp.valid && validCoordinate(vp.x) && validCoordinate(vp.y);
    }

    // validate vpMin and vpMax forms a valid bounding box
    bool validRange(const RS_Vector& vpMin, const RS_Vector& vpMax) {
        const bool validCoords = validRange(vpMin) && validRange(vpMax);
        if (validCoords) {
            bool xValid{false};
            const double xDelta = vpMax.x - vpMin.x; // vpMax.x == vpMin.x is also valid for vertical lines
            if (std::signbit(xDelta)) {
                xValid = std::abs(xDelta) < RS_TOLERANCE; //
            }
            else {
                xValid = true;
            }
            if (xValid) {
                bool yValid{false};
                const double yDelta = vpMax.y - vpMin.y; // vpMax.x == vpMin.x is also valid for horizontal lines
                if (std::signbit(yDelta)) {
                    yValid = std::abs(yDelta) < RS_TOLERANCE;
                }
                else {
                    yValid = true;
                }
                return yValid;
            }
        }
        return false;
    }
}

void RS_Graphic::refreshBlockVisibility() {
    updateInserts();
    calculateBorders();
    validateSelection();
}

void RS_Graphic::refreshLayerVisibility() {
    // Expanded INSERT children flatten nested reference layers into their
    // visibility flags. Rebuild them before deriving bounds or selection.
    updateInserts();
    calculateBorders();
    validateSelection();
}

void RS_Graphic::toggleLayer(const QString& name) {
    toggleLayer(m_layerList.find(name));
}

void RS_Graphic::toggleLayer(RS_Layer* layer) {
    if (layer == nullptr) {
        return;
    }
    m_layerList.toggle(layer);
    refreshLayerVisibility();
}

/**
 * Makes the layer of the given name current, as the user chose it on the command line or in a
 * plugin, saying on the command line why when it is not (see activateChosenLayer(RS_Layer*)).
 *
 * @return true if the layer is current now
 */
bool RS_Graphic::activateChosenLayer(const QString& name) {
    RS_Layer* layer = m_layerList.find(name);
    if (layer == nullptr) {
        RS_DIALOGFACTORY->commandMessage(QObject::tr("There is no layer \"%1\".").arg(name));
        return false;
    }
    return activateChosenLayer(layer);
}

/**
 * Makes the layer current, as the user chose it: a hidden layer becomes current and stays hidden,
 * and a locked one is refused, as RS_LayerList::activate() does, with the reason on the command
 * line. Listeners are notified.
 *
 * @return true if the layer is current now
 */
bool RS_Graphic::activateChosenLayer(RS_Layer* layer) {
    if (layer != nullptr && m_layerList.contains(layer) && !m_layerList.canActivate(layer)) {
        RS_DIALOGFACTORY->commandMessage(
            QObject::tr("Layer \"%1\" is locked: unlock it to make it the current layer.").arg(layer->getName()));
        return false;
    }
    return activateLayer(layer, true);
}

/**
 * Says on the command line what locking layers did to the current layer, when it was among them: the
 * current layer is never left locked, so another layer became current, or, there being no other
 * unlocked layer, it was not locked.
 */
void RS_Graphic::reportCurrentLayerLock(const RS_LayerList::CurrentLayerLock& outcome) const {
    if (outcome.m_asked == nullptr) {
        return;
    }
    if (outcome.wasReplaced()) {
        RS_DIALOGFACTORY->commandMessage(
            QObject::tr("Layer \"%1\" is locked, so it cannot stay the current layer: \"%2\" is the current layer now.")
                .arg(outcome.m_asked->getName(), outcome.m_replacement->getName()));
    }
    else {
        RS_DIALOGFACTORY->commandMessage(
            QObject::tr("Layer \"%1\" was not locked: it is the current layer, and no other layer is unlocked to take its place.")
                .arg(outcome.m_asked->getName()));
    }
}

/**
 * Says on the command line why a lock control did nothing when it was used although
 * RS_LayerList::canToggleLock() had disabled it: the current layer is not locked, as no other layer is
 * unlocked to take its place.
 */
void RS_Graphic::reportLockUnavailable() const {
    RS_LayerList::CurrentLayerLock outcome;
    outcome.m_asked = m_layerList.getActive();
    reportCurrentLayerLock(outcome);
}

void RS_Graphic::toggleLayerLock(RS_Layer* layer) {
    const auto outcome = m_layerList.toggleLock(layer);
    validateSelection();
    reportCurrentLayerLock(outcome);
}

void RS_Graphic::lockAllLayers(const bool lock) {
    const auto outcome = m_layerList.lockAll(lock);
    validateSelection();
    reportCurrentLayerLock(outcome);
}

void RS_Graphic::toggleLockLayers(const QList<RS_Layer*>& layers) {
    const auto outcome = m_layerList.toggleLockMulti(layers);
    validateSelection();
    reportCurrentLayerLock(outcome);
}

void RS_Graphic::setLockLayers(const QList<RS_Layer*>& layersToUnlock, const QList<RS_Layer*>& layersToLock) {
    const auto outcome = m_layerList.setLockMulti(layersToUnlock, layersToLock);
    validateSelection();
    reportCurrentLayerLock(outcome);
}

void RS_Graphic::freezeAllLayers(const bool freeze) {
    m_layerList.freezeAll(freeze);
    refreshLayerVisibility();
}

void RS_Graphic::toggleFreezeLayers(const QList<RS_Layer*>& layers) {
    m_layerList.toggleFreezeMulti(layers);
    refreshLayerVisibility();
}

void RS_Graphic::setFreezeLayers(const QList<RS_Layer*>& layersEnable,
                                 const QList<RS_Layer*>& layersDisable) {
    m_layerList.setFreezeMulti(layersEnable, layersDisable);
    refreshLayerVisibility();
}

void RS_Graphic::toggleBlock(const QString& name) {
    toggleBlock(m_blockList.find(name));
}

void RS_Graphic::toggleBlock(RS_Block* block) {
    toggleBlocks(QList<RS_Block*>{block});
}

void RS_Graphic::toggleBlocks(const QList<RS_Block*>& blocks) {
    if (m_blockList.toggleMulti(blocks))
        refreshBlockVisibility();
}

void RS_Graphic::freezeAllBlocks(const bool freeze) {
    m_blockList.freezeAll(freeze);
    refreshBlockVisibility();
}

/**
 * Default constructor.
 */
RS_Graphic::RS_Graphic(RS_EntityContainer* parent)
    : RS_Document(parent), m_autosaveFilename{"Unnamed"}, m_plotSettings{std::make_unique<LC_PlotSettings>(this)} {

    RS_DEBUG->print("RS_Graphic constructor: autosaveFilename initialized as '%s'", m_autosaveFilename.toLatin1().data());

    LC_GROUP_GUARD("Defaults");
    {
        setUnit(RS_Units::stringToUnit(LC_GET_ONE_STR("Defaults", "Unit", "None")));
        addVariable("$SNAPSTYLE", LC_GET_INT("IsometricGrid", 0), 70);
        addVariable("$SNAPISOPAIR", LC_GET_INT("IsoGridView", 1), 70);
        setGridOn(!LC_GET_BOOL("GridOffForNewDrawing", false));

        const QString& defaultAnglesBase = LC_GET_STR("AnglesBaseAngle", "0.0");
        const bool anglesCounterClockwise = LC_GET_BOOL("AnglesCounterClockwise", true);

        const double angleBaseDegrees = RS_Math::eval(defaultAnglesBase, 0.0);
        const double angleBaseRadians = RS_Math::deg2rad(angleBaseDegrees);
        setAnglesCounterClockwise(anglesCounterClockwise);
        setAnglesBase(angleBaseRadians);
    }
    const RS2::Unit unit = getUnit();

    if (unit == RS2::Inch) {
        addVariable("$DIMASZ", 0.1, DXF_FORMAT_GC_DimASz);
        addVariable("$DIMEXE", 0.05, DXF_FORMAT_GC_DimEXE);
        addVariable("$DIMEXO", 0.025, DXF_FORMAT_GC_DimExO);
        addVariable("$DIMGAP", 0.025, DXF_FORMAT_GC_DimGap);
        addVariable("$DIMTXT", 0.1, DXF_FORMAT_GC_DimTxt);
    }
    else {
        addVariable("$DIMASZ", RS_Units::convert(2.5, RS2::Millimeter, unit), DXF_FORMAT_GC_DimASz);
        addVariable("$DIMEXE", RS_Units::convert(1.25, RS2::Millimeter, unit), DXF_FORMAT_GC_DimEXE);
        addVariable("$DIMEXO", RS_Units::convert(0.625, RS2::Millimeter, unit), DXF_FORMAT_GC_DimExO);
        addVariable("$DIMGAP", RS_Units::convert(0.625, RS2::Millimeter, unit), DXF_FORMAT_GC_DimGap);
        addVariable("$DIMTXT", RS_Units::convert(2.5, RS2::Millimeter, unit), DXF_FORMAT_GC_DimTxt);
    }
    addVariable("$DIMTIH", 0, DXF_FORMAT_GC_DimTIH);
    //initialize printer vars bug #3602444
    m_plotSettings->setPaperScale(m_plotSettings->getPaperScale());
    setPaperInsertionBase(getPaperInsertionBase());

    //set default values for point style
    addVariable("$PDMODE", LC_DEFAULTS_PDMode, DXF_FORMAT_GC_PDMode);
    addVariable("$PDSIZE", LC_DEFAULTS_PDSize, DXF_FORMAT_GC_PDSize);

    addVariable("$JOINSTYLE", 1, DXF_FORMAT_GC_JoinStyle);
    addVariable("$ENDCAPS", 1, DXF_FORMAT_GC_Endcaps);
    m_modified = false;
}

/**
 * Destructor.
 */
RS_Graphic::~RS_Graphic() = default;

void RS_Graphic::onLoadingCompleted() {
    m_layerList.settleActiveLayer();

    const auto fallBackDimStyleFromVars = m_dimstyleList.getFallbackDimStyleFromVars();
    fallBackDimStyleFromVars->fillByDefaults(); // cleanup (is it redundant?)
    LC_DimStyleToVariablesMapper dimStyleToVariablesMapper;
    dimStyleToVariablesMapper.fromDictionary(fallBackDimStyleFromVars, getVariableDictObjectRef(), getUnit());

    m_anglesCounterClockWize = getVariableBool("$ANGDIR", false);

    if (m_dimstyleList.isEmpty()) {
        // add content of vars to dimstyle list, to ensure that we have at least one style there
        m_dimstyleList.addDimStyle(fallBackDimStyleFromVars->getCopy());
    }
    else {
        // some programs (like AutoCAD) may store in DXF not all fields for the dim style definition, but only
        // modified ones.
        // For example, for dimension specific styles (like linear, ordinal, etc) only variables with values that
        // are different to values in the base style is store.
        // Therefore, for dimension type-specific styles, we perform a merge of non-set variables with values
        // from base style.
        m_dimstyleList.mergeStyles();
    }
    updateDimensions(true);
}

/**
 * Counts the m_entities on the given layer.
 */
unsigned RS_Graphic::countLayerEntities(RS_Layer* layer) const {
    unsigned c = 0;
    if (layer != nullptr) {
        for (const RS_Entity* t : *this) {
            if ((t->getLayer() != nullptr) && t->getLayer()->getName() == layer->getName()) {
                c += t->countDeep();
            }
        }
    }
    return c;
}

/**
 * Removes the layer, as the user chose it in a dock, where choosing a layer makes it current: the
 * current layer is removed too, another layer that is not locked becoming current in its place
 * (and, as the command line says, no entity moves to it). With no other layer unlocked, or for layer "0",
 * the layer stays, and the command line says why.
 *
 * @return true if the layer was removed
 */
bool RS_Graphic::removeChosenLayer(RS_Layer* layer) {
    if (layer != nullptr && layer == m_layerList.getActive() && layer->getName() != "0") {
        if (!m_layerList.canRemoveChosen(layer)) {
            RS_DIALOGFACTORY->commandMessage(RS_LayerList::removalNoTakeoverText(layer->getName()));
            return false;
        }
        const RS_Layer* replacement = m_layerList.handOverCurrentLayer();
        RS_DIALOGFACTORY->commandMessage(
            QObject::tr("Layer \"%1\" is being removed, so \"%2\" is the current layer now.")
                .arg(layer->getName(), replacement->getName()));
    }
    return removeLayer(layer);
}

/**
 * Removes the given layer and undoes all m_entities on it. Layer "0" is not removed, and neither is
 * the current layer (RS_LayerList::canRemove()): the command line says so.
 *
 * @return true if the layer was removed
 */
bool RS_Graphic::removeLayer(RS_Layer* layer) {
    // fixme - move to other class?
    bool removed = false;
    if (layer != nullptr) {
        const QString& layerName = layer->getName();
        if (m_layerList.canRemove(layer)) {
            std::vector<RS_Entity*> toRemove;
            //find entities on layer
            for (RS_Entity* e : *this) {
                const auto lay = e->getLayer();
                if (lay != nullptr && lay->getName() == layerName) {
                    toRemove.push_back(e);
                }
            }
            // remove all entities on that layer:
            if (!toRemove.empty()) {
                startUndoCycle();
                for (RS_Entity* e : toRemove) {
                    e->setLayer("0");
                    undoableDelete(e);
                }
                endUndoCycle();
            }

            toRemove.clear();

            // remove all entities in blocks that are on that layer:
            for (RS_Block* blk : m_blockList) {
                // fixme - REVIEW this logic, why entities are deleted in blocks??
                if (blk == nullptr) {
                    continue;
                }
                for (auto e : *blk) {
                    const auto lay = e->getLayer();
                    if ((lay != nullptr) && lay->getName() == layerName) {
                        toRemove.push_back(e);
                    }
                }
            }

            for (RS_Entity* e : toRemove) {
                e->mark(true);
                e->setLayer("0");
            }

            m_layerList.remove(layer);
            removed = true;
        }
        else if (m_layerList.contains(layer)) {
            RS_DIALOGFACTORY->commandMessage(layerName == "0" ? QObject::tr("Layer \"0\" can never be removed.")
                                                              : RS_LayerList::removalRefusedText(layerName));
        }
        validateSelection();
    }
    return removed;
}

/**
 * The names are in the order first seen. It walks what the writers walk: the
 * top level of model space and of each block, the children of pattern hatches,
 * dimension overrides, layers, dim styles, header variables and MLINESTYLE
 * elements. Names given by handle are left out: a handle only resolves through
 * a record the file already has.
 */
LC_LineType* RS_Graphic::adoptLineType(const LC_LineType& entry) {
    const bool wasModified = m_lineTypeList.isModified();
    m_lineTypeList.merge(entry);
    // Filling a name-only record is the merge's work, not the user's edit.
    m_lineTypeList.setModified(wasModified);
    return m_lineTypeList.find(entry.name);
}

std::vector<QString> RS_Graphic::referencedLineTypeNames() const {
    std::vector<QString> names;
    QSet<QString> seenNames;
    std::unordered_set<std::uint16_t> seenIds;
    const auto addName = [&](const QString& name) {
        if (name.trimmed().isEmpty() || seenNames.contains(name)) {
            return;
        }
        seenNames.insert(name);
        names.push_back(name);
    };
    const auto addPen = [&](const RS_Pen& pen) {
        if (pen.getLineTypeFoldId() != 0 && seenIds.insert(pen.getLineTypeId()).second) {
            addName(pen.getLineTypeName());
        }
    };
    const auto addDimStyle = [&](const LC_DimStyle& style) {
        addName(style.dimensionLine()->lineTypeName());
        addName(style.extensionLine()->lineTypeFirstRaw());
        addName(style.extensionLine()->lineTypeSecondRaw());
    };
    const auto addEntities = [&](const RS_EntityContainer& container) {
        for (RS_Entity* e : lc::LC_ContainerTraverser{container, RS2::ResolveNone}.entities()) {
            if (e->getFlag(RS2::FlagDeleted)) {
                continue;
            }
            addPen(e->getPen(false));
            switch (e->rtti()) {
                case RS2::EntityDimLinear:
                case RS2::EntityDimOrdinate:
                case RS2::EntityDimAligned:
                case RS2::EntityDimAngular:
                case RS2::EntityDimRadial:
                case RS2::EntityDimDiametric:
                case RS2::EntityDimArc:
                    if (const LC_DimStyle* style = static_cast<RS_Dimension*>(e)->getDimStyleOverride()) {
                        addDimStyle(*style);
                    }
                    break;
                case RS2::EntityHatch:
                    // R12 writes the pattern children with their own pens.
                    if (!static_cast<RS_Hatch*>(e)->isSolid()) {
                        for (RS_Entity* child :
                             lc::LC_ContainerTraverser{*static_cast<RS_Hatch*>(e), RS2::ResolveNone}.entities()) {
                            addPen(child->getPen(false));
                        }
                    }
                    break;
                default:
                    break;
            }
        }
    };

    addEntities(*this);
    for (int i = 0; i < m_blockList.count(); i++) {
        const RS_Block* block = m_blockList.at(i);
        if (!block->isDeleted()) {
            addEntities(*block);
        }
    }
    for (unsigned i = 0; i < m_layerList.count(); i++) {
        addPen(m_layerList.at(i)->getPen());
    }
    for (const LC_DimStyle* style : *m_dimstyleList.getStylesList()) {
        addDimStyle(*style);
    }
    for (const char* key : {"$CELTYPE", "$DIMLTYPE", "$DIMLTEX1", "$DIMLTEX2"}) {
        addName(getVariableString(QLatin1String(key), QString()));
    }
    for (const auto& style : m_dwgAdvancedMetadata.mlineStyles()) {
        for (const auto& element : style.elements) {
            addName(QString::fromStdString(element.linetype));
        }
    }
    return names;
}

/**
 * Clears all layers, blocks and entities of this graphic.
 * A default layer (0) is created.
 */
void RS_Graphic::initForNewDocument() {
    RS_DEBUG->print("RS_Graphic::newDoc: before clear, autosaveFilename='%s'", m_autosaveFilename.toLatin1().data());
    m_dwgAdvancedMetadata.clear();
    m_plotSettings->setManualPrintLayout(false);
    m_dxfRecoverySourceFile.clear();
    m_autosaveFingerprint.clear();
    m_lineTypeList.clear();
    clear();
    clearLayers();
    clearBlocks();
    addLayer(new RS_Layer("0"));
    setModified(false);
    RS_DEBUG->print("RS_Graphic::newDoc: after clear, autosaveFilename='%s'", m_autosaveFilename.toLatin1().data());
}

bool RS_Graphic::isDxfRecoverySourceFile(const QString& file) const {
    if (m_dxfRecoverySourceFile.isEmpty() || file.isEmpty())
        return false;
    // equivalent() also catches hard links; canonical paths alone do not.
    std::error_code error;
    if (std::filesystem::equivalent(
            std::filesystem::u8path(m_dxfRecoverySourceFile.toUtf8().constData()),
            std::filesystem::u8path(file.toUtf8().constData()), error))
        return true;
    const auto sourcePath = QFileInfo(m_dxfRecoverySourceFile).absoluteFilePath();
    const auto targetPath = QFileInfo(file).absoluteFilePath();
#ifdef Q_OS_WIN
    return sourcePath.compare(targetPath, Qt::CaseInsensitive) == 0;
#else
    return sourcePath == targetPath;
#endif
}

void RS_Graphic::clearVariables() {
    m_variableDict.clear();
}

QString RS_Graphic::getCustomProperty(const QString& key, const QString& defaultValue) const {
    return m_customVariablesDict.getString(key, defaultValue);
}

void RS_Graphic::addCustomProperty(const QString& key, const QString& value) {
    m_customVariablesDict.add(key, value, 1);
    setModified(true);
}

void RS_Graphic::removeCustomProperty(const QString& key) {
    m_customVariablesDict.remove(key);
}

bool RS_Graphic::hasCustomProperty(const QString& key) const {
    return m_customVariablesDict.has(key);
}

const QHash<QString, RS_Variable>& RS_Graphic::getCustomProperties() const {
    return m_customVariablesDict.getVariableDict();
}

int RS_Graphic::countVariables() const {
    return m_variableDict.count();
}

void RS_Graphic::addVariable(const QString& key, const RS_Vector& value, const int code) {
    if (m_variableDict.add(key, value, code)) {
        setModified(true);
    }
}

void RS_Graphic::addVariable(const QString& key, const QString& value, const int code) {
    if (m_variableDict.add(key, value, code)) {
        setModified(true);
    }
}

void RS_Graphic::addVariable(const QString& key, const int value, const int code) {
    if (m_variableDict.add(key, value, code)) {
        setModified(true);
    }
}

void RS_Graphic::addVariable(const QString& key, const bool value, const int code) {
    if (m_variableDict.add(key, value, code)) {
        setModified(true);
    }
}

void RS_Graphic::addVariable(const QString& key, const double value, const int code) {
    if (m_variableDict.add(key, value, code)) {
        setModified(true);
    }
}

void RS_Graphic::removeVariable(const QString& key) {
    m_variableDict.remove(key);
    setModified(true); // fixme - should we check for existence of such key?
}

RS_Vector RS_Graphic::getVariableVector(const QString& key, const RS_Vector& def) const {
    return m_variableDict.getVector(key, def);
}

QString RS_Graphic::getVariableString(const QString& key, const QString& def) const {
    return m_variableDict.getString(key, def);
}

int RS_Graphic::getVariableInt(const QString& key, const int def) const {
    return m_variableDict.getInt(key, def);
}

bool RS_Graphic::getVariableBool(const QString& key, const bool def) const {
    return m_variableDict.getInt(key, def ? 1 : 0) != 0;
}

double RS_Graphic::getVariableDouble(const QString& key, const double def) const {
    return m_variableDict.getDouble(key, def);
}

QHash<QString, RS_Variable>& RS_Graphic::getVariableDict() {
    return m_variableDict.getVariableDict();
}

//
// fixme - sand - actually, some additional caching of variables may be used,
// in order to avoid loading/writing them into hashmap on each access...
// need to measure and provile the cost of direct access to variables map first.
// so it might be something like common initialization below..
//  void RS_Graphic::loadVariables(){
//    gridOn = getVariableInt("$GRIDMODE", 1) != 0;
//     etc...
//  }
//

/**
 * @return true if the grid is switched on (visible).
 */
bool RS_Graphic::isGridOn() const {
    const int on = getVariableInt("$GRIDMODE", 1);
    return on != 0;
    //    return gridOn;
}

/**
 * Enables / disables the grid.
 */
void RS_Graphic::setGridOn(const bool on) {
    //    gridOn = on;
    addVariable("$GRIDMODE", on, 70);
}

/**
 * @return true if the isometric grid is switched on (visible).
 */
bool RS_Graphic::isIsometricGrid() const {
    //$ISOMETRICGRID == $SNAPSTYLE
    const int on = getVariableInt("$SNAPSTYLE", 0);
    return on != 0;
}

/**
 * Enables / disables isometric grid.
 */
void RS_Graphic::setIsometricGrid(const bool on) {
    //$ISOMETRICGRID == $SNAPSTYLE
    addVariable("$SNAPSTYLE", on, 70);
}

double RS_Graphic::getAnglesBase() const {
    const double result = getVariableDouble("$ANGBASE", 0.0);
    return result;
}

void RS_Graphic::setAnglesBase(const double baseAngle) {
    addVariable("$ANGBASE", baseAngle, 50);
}

bool RS_Graphic::areAnglesCounterClockWise() const {
    return m_anglesCounterClockWize;
}

void RS_Graphic::setAnglesCounterClockwise(const bool on) {
    addVariable("$ANGDIR", on, 70);
    m_anglesCounterClockWize = on;
}

RS_Vector RS_Graphic::getUserGridSpacing() const {
    return getVariableVector("$GRIDUNIT", {0.0, 0.0});
}

void RS_Graphic::setUserGridSpacing(const RS_Vector &spacing) {
    addVariable("$GRIDUNIT", spacing, 10);
}

void RS_Graphic::setCurrentUCS(const LC_UCS* ucs) {
    QString name = ucs->getName();
    if (!ucs->isUCS()) {
        name.clear();
    }
    addVariable("$UCSNAME", name, 2);
    addVariable("$UCSORG", ucs->getOrigin(), 10);

    // so far we don't support the following variables
    // http://entercad.ru/acad_dxf.en/ws1a9193826455f5ff18cb41610ec0a2e719-7a6f.htm
    /*
    $UCSORGBACK
    $UCSORGBOTTOM
    $UCSORGFRONT
    $UCSORGLEFT
    $UCSORGRIGHT
    $UCSORGTOP
    */

    // as for these variables... well, so far it' snot clear who they are related to $SNAPSTYLE.... should we rely on them for isometric mode?
    /*
      $UCSORTHOREF
    */

    addVariable("$UCSORTHOVIEW", ucs->getOrthoType(), 70);
    addVariable("$UCSXDIR", ucs->getXAxis(), 10);
    addVariable("$UCSYDIR", ucs->getYAxis(), 10);
}

LC_UCS* RS_Graphic::getCurrentUCS() const {
    const QString name = getVariableString("$UCSNAME", "");
    const RS_Vector origin = getVariableVector("$UCSORG", RS_Vector(0.0, 0.0));
    const int orthoType = getVariableInt("$UCSORTHOVIEW", 0);
    const RS_Vector xAxis = getVariableVector("$UCSXDIR", RS_Vector(1.0, 0.0));
    RS_Vector yAxis = xAxis;
    yAxis = getVariableVector("$UCSYDIR", yAxis.rotate(M_PI_2));

    const LC_UCS* wcs = m_ucsList.getWCS();

    auto result = new LC_UCS(name);
    result->setOrigin(origin);
    result->setOrthoType(orthoType);
    result->setXAxis(xAxis);
    result->setYAxis(yAxis);

    if (wcs->isSameTo(result)) {
        delete result;
        result = new LC_WCS();
    }
    return result;
}

RS2::IsoGridViewType RS_Graphic::getIsoView() const {
    const auto result = static_cast<RS2::IsoGridViewType>(getVariableInt("$SNAPISOPAIR", RS2::IsoGridViewType::IsoTop));
    return result;
}

void RS_Graphic::setIsoView(const RS2::IsoGridViewType viewType) {
    addVariable("$SNAPISOPAIR", viewType, 70);
}

/**
 * Sets the unit of this graphic to 'u'
 */
void RS_Graphic::setUnit(const RS2::Unit u) {
    // fixme - sand - add caching
    // The paper keeps its physical size, so only its numbers change with the unit.
    // That is not a choice of paper by the user: the size remembered for new
    // drawings (in millimetres) must not be touched. It used to be overwritten
    // with these numbers read as millimetres, so every drawing set to inches
    // divided it by 25.4 and every drawing made afterwards got a smaller page.
    m_plotSettings->setDrawingPaperSize(RS_Units::convert(m_plotSettings->getPaperSize(), getUnit(), u));
    addVariable("$INSUNITS", u, 70);
}

/**
 * Gets the unit of this graphic
 */
RS2::Unit RS_Graphic::getUnit() const {
    // fixme - sand - add caching
    return static_cast<RS2::Unit>(getVariableInt("$INSUNITS", 0));
}

/**
 * @return The linear format type for this document.
 * This is determined by the variable "$LUNITS".
 */
RS2::LinearFormat RS_Graphic::getLinearFormat() const {
    // fixme - sand - add caching
    const int lunits = getVariableInt("$LUNITS", 2);
    return convertLinearFormatDXF2LC(lunits);
}

void RS_Graphic::setLinearFormat(const RS2::LinearFormat linearFormat) {
    addVariable("$LUNITS", linearFormat + 1, 70);
}

void RS_Graphic::replaceCustomVars(const QHash<QString, QString>& vars) {
    m_customVariablesDict.clear();
    QHashIterator<QString, QString> customVar(vars);
    while (customVar.hasNext()) {
        customVar.next();
        m_customVariablesDict.add(customVar.key(), customVar.value(), 1);
    }
    setModified(true);
}

/**
 * @return The linear format type used by the variable "$LUNITS" & "$DIMLUNIT".
 */
// fixme - sand - move to generic utils!
RS2::LinearFormat RS_Graphic::convertLinearFormatDXF2LC(const int f) {
    switch (f) {
        case 1:
            return RS2::Scientific;
        case 2:
            return RS2::Decimal;
        case 3:
            return RS2::Engineering;
        case 4:
            return RS2::Architectural;
        case 5:
            return RS2::Fractional;
        case 6:
            return RS2::ArchitecturalMetric;
        default:
            return RS2::Decimal;
    }
}

/**
 * @return The linear precision for this document.
 * This is determined by the variable "$LUPREC".
 */
int RS_Graphic::getLinearPrecision() const {
    // fixme - sand - add caching
    return getVariableInt("$LUPREC", 4);
}

void RS_Graphic::setLinearPrecision(const int value)  {
    // fixme - sand - add caching
    addVariable("$LUPREC", value, 70);
}

/**
 * @return The angle format type for this document.
 * This is determined by the variable "$AUNITS".
 */
RS2::AngleFormat RS_Graphic::getAngleFormat() const {
    // fixme - sand - add caching
    const int aunits = getVariableInt("$AUNITS", 0);

    switch (aunits) {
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

void RS_Graphic::setAngleFormat(const RS2::AngleFormat angleFormat) {
    addVariable("$AUNITS", angleFormat, 70);
}

/**
 * @return The angle precision for this document.
 * This is determined by the variable "$AUPREC".
 */
int RS_Graphic::getAnglePrecision() const {
    // fixme - sand - add caching
    return getVariableInt("$AUPREC", 4);
}

void RS_Graphic::addAnglePrecision(const int value) {
    addVariable("$AUPREC", value, 70);
}

/**
 * @return The insertion point of the drawing into the paper space.
 * This is the distance from the lower left paper edge to the zero
 * point of the drawing. DXF: $PINSBASE.
 */
RS_Vector RS_Graphic::getPaperInsertionBase() const {
    return getVariableVector("$PINSBASE", RS_Vector(0.0, 0.0));
}

/**
 * Sets the PINSBASE variable.
 */
void RS_Graphic::setPaperInsertionBase(const RS_Vector& p) {
    addVariable("$PINSBASE", p, 10);
}

/**
 * Centers drawing on page. Affects DXF variable $PINSBASE.
 */
void RS_Graphic::centerToPage() {
    const RS_Vector paperSize = m_plotSettings->getPrintAreaSize(getUnit() != 0u);
    auto graphicSize = getSize();
    auto graphicMin = getMin();
    /** avoid zero size, bug#3573158 */
    if (std::abs(graphicSize.x) < RS_TOLERANCE) {
        graphicSize.x = 10.;
        graphicMin.x = -5.;
    }
    if (std::abs(graphicSize.y) < RS_TOLERANCE) {
        graphicSize.y = 10.;
        graphicMin.y = -5.;
    }

    const RS_Vector paperMin{
        m_plotSettings->getMarginLeftInUnits(),
        m_plotSettings->getMarginBottomInUnits()
    };
    // paper printable area center
    const RS_Vector paperCenter = paperMin + paperSize * 0.5;
    const double scale = m_plotSettings->getPaperScale();
    // graphic center
    const RS_Vector scaledCenter = (graphicMin + graphicSize * 0.5) * scale;

    // align graphic center to the paper center
    const RS_Vector pinsbase = paperCenter - scaledCenter;

    setPaperInsertionBase(pinsbase);
}

/**
 * Fits drawing on page. Affects DXF variable $PINSBASE.
 */
// fixme - check margins support in single and tiled modes - looks like they are shown differently
bool RS_Graphic::fitToPage() {
    const RS_Vector printSize = m_plotSettings->getPrintAreaSize(false);
    RS_Vector graphicSize = getSize();
    if (std::abs(graphicSize.x) < RS_TOLERANCE) {
        graphicSize.x = 10.;
    }
    if (std::abs(graphicSize.y) < RS_TOLERANCE) {
        graphicSize.y = 10.;
    }
    double scaleX = RS_MAXDOUBLE;
    double scaleY = RS_MAXDOUBLE;

    // tin-pot 2011-12-30: TODO: can s.x < 0.0 (==> fx < 0.0) happen?
    if (std::abs(graphicSize.x) > RS_TOLERANCE) {
        scaleX = printSize.x / graphicSize.x;
    }
    if (std::abs(graphicSize.y) > RS_TOLERANCE) {
        scaleY = printSize.y / graphicSize.y;
    }

    const double scale = std::min(scaleX, scaleY);
    if (scale >= RS_MAXDOUBLE || scale <= 1.0e-10) {
        m_plotSettings->setPaperSize(RS_Units::convert(g_paperSizeA4, RS2::Millimeter, getUnit()));
        RS_DIALOGFACTORY->commandMessage(QObject::tr("Invalid printing scale %1. Cannot fit print preview to page").arg(scale));
        return false;
    }
    m_plotSettings->setPaperScale(scale);
    centerToPage();
    return true;
}


/**
 * Dumps the entities to stdout.
 */
std::ostream& operator <<(std::ostream& os, RS_Graphic& g) {
    os << "--- Graphic: \n";
    os << "---" << *g.getLayerList() << "\n";
    os << "---" << *g.getBlockList() << "\n";
    os << "---" << (RS_Undo&)g << "\n";
    auto asContainer = static_cast<const RS_EntityContainer&>(g);
    os << "---" << asContainer << "\n";
    return os;
}

LC_PlotSettings* RS_Graphic::getPlotSettings() const {
    return m_plotSettings.get();
}

/**
 * Removes invalid objects.
 * @return how many objects were removed
 */
int RS_Graphic::clean() {
    int howMany = 0;

    forcedCalculateBorders();

    for (const RS_Entity* e : std::as_const(*this)) {
        if (e != nullptr) {
            if (!validRange(e->getMin(), e->getMax())) {
                // fixme - sand - files restore, the issue with
                // removeEntity(e);
                howMany += 1;
            }
        }
    }
    return howMany;
}


// ---- Paper-space layouts (PR 9) -----------------------------------------

const LC_Layout* RS_Graphic::findLayout(std::uint32_t handle) const {
    if (handle == 0) {
        return nullptr;
    }
    const auto& records = m_dwgAdvancedMetadata.layouts();
    for (const auto& record : records) {
        if (record.handle == handle) {
            return &record;
        }
    }
    return nullptr;
}

void RS_Graphic::setActiveLayoutHandle(std::uint32_t handle) {
    if (m_activeLayoutHandle == handle) {
        return;
    }
    m_activeLayoutHandle = handle;
    setModified(true);
}

bool RS_Graphic::setLayoutMargins(std::uint32_t handle,
                                  double left, double top,
                                  double right, double bottom) {
    if (handle == 0) {
        return false;
    }
    auto& records = m_dwgAdvancedMetadata.layouts();
    for (auto& record : records) {
        if (record.handle != handle) {
            continue;
        }
        bool changed = false;
        if (left >= 0.0 && record.marginLeft != left) {
            record.marginLeft = left;
            changed = true;
        }
        if (top >= 0.0 && record.marginTop != top) {
            record.marginTop = top;
            changed = true;
        }
        if (right >= 0.0 && record.marginRight != right) {
            record.marginRight = right;
            changed = true;
        }
        if (bottom >= 0.0 && record.marginBottom != bottom) {
            record.marginBottom = bottom;
            changed = true;
        }
        if (changed) {
            setModified(true);
        }
        return true;
    }
    return false;
}

std::array<double, 4> RS_Graphic::activeLayoutMargins() const {
    if (m_activeLayoutHandle != 0) {
        if (const LC_Layout* match = findLayout(m_activeLayoutHandle)) {
            return {match->marginLeft, match->marginTop,
                    match->marginRight, match->marginBottom};
        }
    }
    return {m_plotSettings->getMarginLeftMm(), m_plotSettings->getMarginTopMm(), m_plotSettings->getMarginRightMm(), m_plotSettings->getMarginBottomMm()};
}

void RS_Graphic::setActiveLayoutMargins(double left, double top,
                                        double right, double bottom) {
    if (m_activeLayoutHandle != 0
        && setLayoutMargins(m_activeLayoutHandle, left, top, right, bottom)) {
        return;
    }
    // Fall through to document-singleton margins for DXF / no-layout
    // documents and for active handles that don't match a stored record.
    m_plotSettings->setMarginsInMm(left, top, right, bottom);
}

QString RS_Graphic::formatAngle(const double angle) const{
    return RS_Units::formatAngle(angle, getAngleFormat(), getAnglePrecision());
}

QString RS_Graphic::formatLinear(const double linear) const {
    return RS_Units::formatLinear(linear, getUnit(), getLinearFormat(), getLinearPrecision(), false);
}

/**
  * @retval true The document has been modified since it was last saved.
  * @retval false The document has not been modified since it was last saved.
  */
bool RS_Graphic::isModified() const {
    return m_modified || m_layerList.isModified() || m_blockList.isModified() || m_namedViewsList.isModified() || m_ucsList.isModified() ||
        m_dimstyleList.isModified() || m_variableDict.isModified() || m_lineTypeList.isModified();
}

/**
 * Sets the documents modified status to 'm'.
 */
void RS_Graphic::setModified(const bool m) {
    m_modified = m;
    if (!m) {
        m_layerList.setModified(m);
        m_blockList.setModified(m);
        m_namedViewsList.setModified(m);
        m_ucsList.setModified(m);
        m_dimstyleList.setModified(m);
        m_variableDict.setModified(m);
        m_lineTypeList.setModified(m);
    }

    fireGraphicModified(m);
}

void RS_Graphic::fireGraphicModified(bool modified) const {
    for (const auto listener: std::as_const(m_modificationListeners)) {
        if (listener != nullptr) {
            listener->graphicModified(this, modified);
        }
    }
}

void RS_Graphic::markSaved(const QDateTime& lastSaveTime) {
    setModified(false);
    setLastSaveTime(lastSaveTime);
}

RS2::FormatType RS_Graphic::getFormatType() const {
    return m_formatType;
}

void RS_Graphic::setFormatType(const RS2::FormatType formatType) {
    m_formatType = formatType;
}

const QString& RS_Graphic::getAutosaveFilename() const {
    return m_autosaveFilename;
}

void RS_Graphic::setAutosaveFileName(const QString& fileName) {
    m_autosaveFilename = fileName;
    m_autosaveFingerprint.clear();
}

void RS_Graphic::recordAutosave() {
    const QFileInfo info(m_autosaveFilename);
    m_autosaveModified = info.lastModified();
    m_autosaveSize = info.size();
    m_autosaveFingerprint = autosaveFingerprint(info);
}

bool RS_Graphic::hasCurrentAutosave() const {
    if (m_autosaveFingerprint.isEmpty() || !m_autosaveModified.isValid()) {
        return false;
    }
    const QFileInfo info(m_autosaveFilename);
    return info.lastModified() == m_autosaveModified && info.size() == m_autosaveSize &&
           autosaveFingerprint(info) == m_autosaveFingerprint;
}

LC_DimStyle* RS_Graphic::getDimStyleByName(const QString& name, const RS2::EntityType dimType) const {
    return m_dimstyleList.resolveByName(name, dimType);
}

LC_DimStyle* RS_Graphic::getFallBackDimStyleFromVars() const {
    return m_dimstyleList.getFallbackDimStyleFromVars();
}

QString RS_Graphic::getDefaultDimStyleName() const {
    return getVariableString("$DIMSTYLE", "Standard");
}

void RS_Graphic::setDefaultDimStyleName(const QString& name) {
    addVariable("$DIMSTYLE", name, 2);
}

LC_DimStyle* RS_Graphic::getEffectiveDimStyle(const QString& styleName, const RS2::EntityType dimType,
                                              const LC_DimStyle* styleOverride) const {
    LC_DimStyle* globalDimStyle = getResolvedDimStyle(styleName, dimType);
    if (styleOverride == nullptr) {
        return globalDimStyle;
    }
    // NOTE: If there is style override, the returned instance SHOULD BE DELETED by caller code!!!
    // that's pretty ugly, yet avoid to eliminate additional copy operation for most cases, as
    // it's expected that style override is less commonly used feature comparing to just setting
    // existing styles to the dimension entity
    LC_DimStyle* styleOverrideCopy = styleOverride->getCopy();
    if (globalDimStyle != nullptr) {
        styleOverrideCopy->mergeWith(globalDimStyle, LC_DimStyle::ModificationAware::UNSET,
                                     LC_DimStyle::ModificationAware::UNSET);
    }
    return styleOverrideCopy;
}

LC_DimStyle* RS_Graphic::getEffectiveDimStyleForEdit(const QString& styleName, const RS2::EntityType dimType,
                                                     const LC_DimStyle* styleOverride) const {
    LC_DimStyle* globalDimStyle = getResolvedDimStyle(styleName, dimType);
    if (styleOverride == nullptr) {
        return globalDimStyle != nullptr ? globalDimStyle->getCopy() : nullptr;
    }
    LC_DimStyle* styleOverrideCopy = styleOverride->getCopy();
    if (globalDimStyle != nullptr) {
        styleOverrideCopy->mergeWith(globalDimStyle, LC_DimStyle::ModificationAware::UNSET,
                                     LC_DimStyle::ModificationAware::UNSET);
    }
    return styleOverrideCopy;
}

LC_DimStyle* RS_Graphic::getResolvedDimStyle(const QString& dimStyleName, const RS2::EntityType dimType) const {
    LC_DimStyle* result = nullptr;
    if (dimStyleName != nullptr && !dimStyleName.isEmpty()) {
        // try to get style by explicit name, if any
        result = getDimStyleByName(dimStyleName, dimType);
        if (result != nullptr) {
            return result;
        }
    }

    // try to find a style that is set as default
    const QString defaultStyleName = getDefaultDimStyleName();
    if (defaultStyleName != nullptr && !defaultStyleName.isEmpty()) {
        result = getDimStyleByName(defaultStyleName, dimType);
        if (result != nullptr) {
            return result;
        }
    }
    // nothing found, get default dim style from vars
    return getFallBackDimStyleFromVars();
}

void RS_Graphic::updateFallbackDimStyle(const LC_DimStyle* fromStyle) {
    if (fromStyle != nullptr) {
        LC_DimStyle* fallBackStyle = getFallBackDimStyleFromVars();
        fromStyle->copyTo(fallBackStyle);

        LC_DimStyleToVariablesMapper mapper;
        mapper.toDictionary(fallBackStyle, getVariableDictObjectRef());
    }
}

void RS_Graphic::replaceDimStylesList(const QString& defaultStyleName, const QList<LC_DimStyle*>& styles) {
    setDefaultDimStyleName(defaultStyleName);
    m_dimstyleList.replaceStyles(styles);
    LC_DimArrowRegistry::insertStandardArrowBlocks(this, styles);
}

void RS_Graphic::prepareForSave() {
    // fixme - sand - check what if dimension
    const auto entities = lc::LC_ContainerTraverser{*this, RS2::ResolveNone}.entities();
    QList<LC_DimStyle*> dimStyleOverrides;
    QList<RS_Dimension*> dimsWithOverrides;
    for (const auto e : entities) {
        if (e->isDeleted()) {
            continue;
        }
        const RS2::EntityType rtti = e->rtti();
        if (RS2::isDimensionalEntity(rtti)) {
            const auto dim = dynamic_cast<RS_Dimension*>(e);
            if (dim != nullptr) {
                LC_DimStyle* override = dim->getDimStyleOverride();
                if (override != nullptr) {
                    dimStyleOverrides.append(override);
                    dimsWithOverrides.append(dim);
                }
            }
        }
    }
    if (!dimStyleOverrides.isEmpty()) {
        LC_DimArrowRegistry::insertStandardArrowBlocks(this, dimStyleOverrides);
        // An override's arrow can only become a real block reference once its
        // block exists -- which the call above may have just made true for
        // the first time. Recompute now so this save, not just the next
        // reopen, draws it as an INSERT instead of falling back to a bare
        // LC_DimArrow that the writer can only approximate (or not draw at
        // all, for a kind with no export primitives of its own).
        for (const auto dim : dimsWithOverrides) {
            dim->update();
        }
    }
}

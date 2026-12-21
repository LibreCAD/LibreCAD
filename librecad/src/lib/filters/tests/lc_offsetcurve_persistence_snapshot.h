/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETCURVE_PERSISTENCE_SNAPSHOT_H
#define LC_OFFSETCURVE_PERSISTENCE_SNAPSHOT_H

#include "lc_offsetcurve_persistence_fixture.h"
#include "lc_dwgadvancedmetadata.h"
#include "rs_undo.h"
#include "rs_variable.h"

namespace lc::test::offset_persistence {
inline void vectorState(std::ostream& out, const RS_Vector& p) {
    out << p.valid << ':' << bits(p.x) << ',' << bits(p.y) << ',' << bits(p.z) << ';';
}
inline void cacheState(std::ostream& out, const RS_SplineData& data) {
    out << data.degree << ':' << static_cast<int>(data.type) << ':' << data.m_closedFlag << data.m_periodicFlag << ';';
    out << static_cast<int>(data.savedOpenType) << ':';
    for (double knot : data.savedOpenKnots) out << bits(knot) << ';';
    for (const auto& p : data.controlPoints) vectorState(out, p);
    out << '|'; for (const auto& p : data.fitPoints) vectorState(out, p);
    out << '|'; for (double knot : data.knotslist) out << bits(knot) << ';';
    out << '|'; for (double weight : data.weights) out << bits(weight) << ';';
}
inline void nativeState(std::ostream& out, const LC_OffsetCurve& curve) {
    const auto& d = curve.definition();
    vectorState(out, d.basis.center); vectorState(out, d.basis.majorP);
    for (double value : {d.basis.ratio, d.basis.angle1, d.basis.angle2, d.distance, d.relTolerance}) out << bits(value) << ';';
    out << d.basis.reversed << d.basis.isArc << d.towardCentre << d.cacheReversed
        << curve.isDefined() << curve.isConsistent() << ';';
    out << curve.unknownOwnedFlags() << ':' << bits(curve.checkedWorldTolerance()) << ';';
    for (const auto& item : curve.unknownOwnedTail()) {
        out << item.code << ':' << item.value.index() << ':';
        std::visit([&](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, QString>) { for (const auto unit : value) out << unit.unicode() << ','; }
            else if constexpr (std::is_same_v<T, RS_Vector>) vectorState(out, value);
            else if constexpr (std::is_same_v<T, double>) out << bits(value);
            else out << value;
        }, item.value);
        out << ';';
    }
    for (const auto& grip : curve.cachedDefinitionGrips()) vectorState(out, grip);
}

inline std::string metadataState(const LC_DwgAdvancedMetadata& metadata) {
    std::ostringstream out;
    out << static_cast<int>(metadata.sourceDwgVersion()) << ';' << metadata.appIdTableEntries().size() << ';';
    for (const auto& [name, value] : metadata.appIdTableEntries()) {
        out << std::quoted(name) << ':' << std::quoted(value.name) << ':' << value.tType << ':' << value.handle << ':' << value.parentHandle << ':'
            << value.flags << ':' << value.reactorCount() << ':' << unsigned(value.extensionDictionaryFlag())
            << ':' << value.hasDwgCommonLinkTail() << ':' << value.hasDataStorageBinaryData() << ':' << value.xDictHandle;
        for (auto handle : value.reactorHandles) out << ',' << handle;
        Tags tags;
        for (const auto* tag : value.extData) tags.push_back(tag ? std::make_shared<DRW_Variant>(*tag) : nullptr);
        out << ':' << tagsState(tags);
        for (const auto& group : value.appData) {
            tags.clear();
            for (const auto& tag : group) tags.push_back(std::make_shared<DRW_Variant>(tag));
            out << ':' << tagsState(tags);
        }
        for (const auto* refs : {&value.pendingAppIdResolutions, &value.pendingLayerRefResolutions}) {
            out << "refs=" << refs->size() << ';';
            for (const auto& ref : *refs)
                out << ':' << ref.indexInExtData << ',' << ref.handleRef << ',' << ref.rawHandleRef << ',' << ref.useRawHandleRef;
        }
        out << ';';
    }
    const auto rawDxf = [&out](const auto& objects) {
        for (const auto& object : objects) {
            out << std::quoted(object.name) << ':' << object.handle << ':' << object.parentHandle << ':'
                << static_cast<int>(object.m_version) << ':' << object.hasRawValues << ':';
            Tags tags;
            for (const auto& group : object.groups) tags.push_back(std::make_shared<DRW_Variant>(group));
            out << tagsState(tags);
            for (const auto& text : object.rawValues) out << std::quoted(text);
            out << ';';
        }
    };
    out << "objects=" << metadata.rawDxfObjects().size() << ';'; rawDxf(metadata.rawDxfObjects());
    out << "entities=" << metadata.rawDxfEntities().size() << ';'; rawDxf(metadata.rawDxfEntities());
    out << "raw=" << metadata.rawObjects().size() << ';';
    for (const auto& object : metadata.rawObjects()) {
        out << object.version << ':' << object.objectType << ':' << object.handle << ':' << object.parentHandle
            << ':' << object.commonHandleDataValidated << ':' << static_cast<int>(object.commonLinkEvidence)
            << ':' << object.xDictHandle << ':' << object.numReactors << ':' << unsigned(object.xDictFlag)
            << ':' << object.blockOwnerHandle << ':' << object.bodyBitSize << ':' << object.objectOffset
            << ':' << object.objectSize << ':' << object.isEntity << ':' << object.isCustomClass
            << ':' << static_cast<int>(object.family) << ':' << std::quoted(object.recordName)
            << ':' << std::quoted(object.className) << ':' << object.typedPayloadValidated
            << ':' << static_cast<int>(object.replayState) << ':' << object.hasDataStorage
            << ':' << object.hasClassDefinition << ':' << object.classProxyFlag << ':' << std::quoted(object.classAppName)
            << ':' << object.classWasProxy << ':' << object.classEntityFlagRaw << ':' << object.classDwgVersion
            << ':' << object.classMaintenanceVersion << ':' << object.classUnknown1 << ':' << object.classUnknown2;
        for (auto handle : object.reactorHandles) out << ',' << handle;
        out << '|'; for (auto byte : object.rawBytes) out << unsigned(byte) << ',';
        out << ';';
    }
    return out.str();
}

inline void variableState(std::ostream& out, const QHash<QString, RS_Variable>& variables) {
    auto keys = variables.keys();
    std::sort(keys.begin(), keys.end());
    for (const auto& key : keys) {
        const auto& value = variables[key];
        out << std::quoted(key.toStdString()) << ':' << value.getCode() << ':' << value.getType() << ':';
        switch (value.getType()) {
        case RS2::VariableString: out << std::quoted(value.getString().toStdString()); break;
        case RS2::VariableDouble: out << bits(value.getDouble()); break;
        case RS2::VariableInt: out << value.getInt(); break;
        case RS2::VariableVector: vectorState(out, value.getVector()); break;
        default: break;
        }
        out << ';';
    }
}

template<auto captureMetadata = metadataState, bool includeUndoEpoch = false>
struct Snapshot {
    RS_Graphic& graphic;
    std::string before;
    std::vector<RS_Pen> pens;
    RS_Pen activePen;
    RS_Layer* activeLayer = nullptr;
    QHash<QString, RS_Variable> variables, customProperties;
    std::string advanced;
    explicit Snapshot(RS_Graphic& graphic) : graphic(graphic), before(state()) {
        for (auto* e : graphic) { REQUIRE(e); pens.push_back(e->getPen(false)); }
        activePen = graphic.getActivePen(); activeLayer = graphic.getActiveLayer();
        for (auto it = graphic.getVariableDict().cbegin(); it != graphic.getVariableDict().cend(); ++it)
            variables.insert(it.key(), it.value());
        for (auto it = graphic.getCustomProperties().cbegin(); it != graphic.getCustomProperties().cend(); ++it)
            customProperties.insert(it.key(), it.value());
        advanced = captureMetadata(graphic.dwgAdvancedMetadata());
    }
    std::string state() const {
        std::ostringstream out;
        bool undo = false, redo = false; graphic.collectUndoState(undo, redo);
        out << graphic.count() << graphic.isModified() << undo << redo;
        if constexpr (includeUndoEpoch) out << ':' << graphic.undoStateEpoch();
        out << ';';
        out << static_cast<const RS_Undo&>(graphic);
        out << static_cast<int>(graphic.getFormatType()) << ':' << std::quoted(graphic.getFilename().toStdString()) << ';';
        out << graphic.getVariableDictObjectRef()->isModified() << ';';
        variableState(out, graphic.getVariableDict());
        variableState(out, graphic.getCustomProperties());
        for (auto* entity : graphic) {
            REQUIRE(entity);
            out << entity << ':' << entity->getParent() << ':' << entity->getLayer() << ':' << entity->rtti()
                << ':' << entity->getId() << ':' << entity->getFlags() << ':';
            out << entity->isDeleted() << entity->isSelected() << entity->isVisible() << ':';
            out << entity->sourceHandle() << ':' << entity->xDictHandle() << ':' << entity->lineage() << ':' << entity->ownerLineage() << ':';
            for (auto handle : entity->reactorHandles()) out << handle << ',';
            out << tagsState(entity->getDrwExtData()) << ':';
            for (const auto& tag : entity->getDrwExtData()) out << tag.get() << ',';
            vectorState(out, entity->getStartpoint());
            vectorState(out, entity->getEndpoint());
            if (const auto* spline = dynamic_cast<const RS_Spline*>(entity)) {
                cacheState(out, spline->getData());
                REQUIRE(spline->count() <= 65536);
                for (const auto* child : *spline) {
                    REQUIRE(child); out << child << ':' << child->getParent() << ':';
                    vectorState(out, child->getStartpoint()); vectorState(out, child->getEndpoint());
                }
            }
            if (const auto* curve = dynamic_cast<const LC_OffsetCurve*>(entity)) nativeState(out, *curve);
            out << '\n';
        }
        return out.str();
    }
    void check() const {
        CHECK(state() == before);
        CHECK(graphic.getVariableDict() == variables);
        CHECK(graphic.getCustomProperties() == customProperties);
        CHECK(captureMetadata(graphic.dwgAdvancedMetadata()) == advanced);
        CHECK(graphic.getActivePen() == activePen); CHECK(graphic.getActiveLayer() == activeLayer);
        std::size_t index = 0;
        for (const auto* e : graphic) { REQUIRE(index < pens.size()); CHECK(e->getPen(false) == pens[index++]); }
        CHECK(index == pens.size());
    }
};

}
#endif

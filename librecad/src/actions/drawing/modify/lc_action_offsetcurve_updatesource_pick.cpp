/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#include "lc_action_offsetcurve_updatesource.h"

#include <algorithm>
#include <cmath>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QScopeGuard>
#include <QSignalBlocker>

#include "lc_action_options_widget.h"
#include "rs_document.h"
#include "rs_graphic.h"
#include "rs_layer.h"
#include "../../../lib/offset_worker/lc_offsetworkerrequest.h"

namespace {
using SourceKind = LC_OffsetSourceGeometry::Kind;

QString sourceKindName(const SourceKind kind) {
    switch (kind) {
    case SourceKind::Line: return QObject::tr("Line");
    case SourceKind::Arc: return QObject::tr("Arc");
    case SourceKind::Circle: return QObject::tr("Circle");
    case SourceKind::Ellipse: return QObject::tr("Ellipse");
    case SourceKind::Spline: return QObject::tr("Spline");
    case SourceKind::SplinePoints: return QObject::tr("Spline points");
    case SourceKind::Parabola: return QObject::tr("Parabola");
    case SourceKind::BoundedHyperbola: return QObject::tr("Bounded hyperbola");
    case SourceKind::Polyline: return QObject::tr("Polyline");
    case SourceKind::Invalid: break;
    }
    return QObject::tr("Unsupported");
}

class UpdateSourceOptions final : public LC_ActionOptionsWidget {
public:
    UpdateSourceOptions() {
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(4, 0, 4, 0);
        layout->addWidget(new QLabel(tr("Source type:"), this));
        m_kind = new QComboBox(this);
        m_kind->setObjectName(QStringLiteral("cbUpdateSourceKind"));
        for (const auto kind : LC_OffsetSourceGeometry::SupportedKinds)
            m_kind->addItem(sourceKindName(kind), static_cast<int>(kind));
        layout->addWidget(m_kind);
        connect(m_kind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](const int index) {
            if (!m_action || index < 0) return;
            m_action->setSourceKind(static_cast<SourceKind>(m_kind->itemData(index).toInt()));
            if (m_action) m_action->updateOptions();
        });
    }

protected:
    void doUpdateByAction(RS_ActionInterface* action) override {
        m_action = dynamic_cast<LC_ActionOffsetCurveUpdateSource*>(action);
        if (!m_action) return;
        const QSignalBlocker blocker(m_kind);
        m_kind->setCurrentIndex(m_kind->findData(static_cast<int>(m_action->sourceKind())));
    }

private:
    QComboBox* m_kind = nullptr;
    QPointer<LC_ActionOffsetCurveUpdateSource> m_action;
};
}

bool LC_ActionOffsetCurveUpdateSource::registeredUpdateLayer(const RS_Entity& entity) {
    const RS_Entity* ancestor = &entity;
    RS_Layer* layer = nullptr;
    for (unsigned depth = 0; ancestor && depth < 64; ++depth, ancestor = ancestor->getParent()) {
        if (!layer) layer = ancestor->RS_Entity::getLayer(false);
        if (const auto* graphic = dynamic_cast<const RS_Graphic*>(ancestor))
            return !layer || const_cast<RS_Graphic*>(graphic)->RS_Graphic::getLayerList()->contains(layer);
    }
    return !ancestor && !layer;
}

bool LC_ActionOffsetCurveUpdateSource::SourceAdmission::current() const {
    return action && action->m_serial == serial && action->m_sourceKind == kind;
}

QString LC_ActionOffsetCurveUpdateSource::SourceAdmission::refusal(
    RS_Entity* entity, LC_OffsetSourceGeometry* captured) const {
    if (!entity) return tr("Pick a live top-level %1 in this editable document.").arg(sourceKindName(kind));
    if (!registeredUpdateLayer(*entity)) return tr("Source layer is no longer registered in this document.");
    if (entity->rtti() == RS2::EntityOffsetCurve)
        return tr("Offset curves are not valid source entities.");
    if (!current()) return tr("The Update from Source input or context changed.");
    auto geometry = LC_OffsetSourceGeometry::capture(*entity);
    if (!geometry || geometry->kind() != kind || !LC_OffsetWorkerRequest::Values::isSourceGeometryEncodable(*geometry))
        return tr("Source is not a supported %1.").arg(sourceKindName(kind));
    if (!entity->isVisible()) return tr("Source is hidden.");
    // A locked source is read-only input, not a replacement target.
    if (captured) *captured = std::move(*geometry);
    return {};
}

void LC_ActionOffsetCurveUpdateSource::setSourceKind(const LC_OffsetSourceGeometry::Kind kind) {
    if (std::find(LC_OffsetSourceGeometry::SupportedKinds.begin(),
                  LC_OffsetSourceGeometry::SupportedKinds.end(), kind) ==
        LC_OffsetSourceGeometry::SupportedKinds.end() || kind == m_sourceKind) return;
    m_sourceKind = kind;
    deletePreviewAndHighlights();
    updateActionPrompt();
    updateMouseCursor();
    redrawDrawing();
}

RS_Entity* LC_ActionOffsetCurveUpdateSource::sourceAt(const LC_MouseEvent* event) const {
    if (!event || !currentContext()) return nullptr;
    // The general editing picker excludes locked layers. Sources are read-only;
    // inspect directly owned candidates, retaining normal range and tie order.
    const SourceAdmission pick{this};
    double nearest = getCatchDistance(getSnapRange(), m_catchEntityGuiRange);
    RS_EntityContainer nearby(nullptr, false);
    m_document->appendNearby(event->graphPoint, nearest, nearby);
    RS_Entity* result = nullptr;
    for (auto* entity : nearby) {
        if (!pick.current()) return nullptr;
        if (!entity || entity->getParent() != m_document || entity->isDeleted() ||
            !pick.refusal(entity).isEmpty()) continue;
        if (!pick.current()) return nullptr;
        const double distance = entity->getDistanceToPoint(event->graphPoint);
        if (std::isfinite(distance) && distance >= 0 && distance <= nearest) {
            nearest = distance;
            result = entity;
        }
    }
    return pick.current() ? result : nullptr;
}

void LC_ActionOffsetCurveUpdateSource::onMouseMoveEventSelected(int, const LC_MouseEvent* event) {
    if (isPreparing()) return;
    if (auto* source = sourceAt(event)) highlightHover(source);
}

void LC_ActionOffsetCurveUpdateSource::onMouseLeftButtonReleaseSelected(int, const LC_MouseEvent* event) {
    if (isPreparing()) return;
    if (!currentContext()) {
        trigger();
        return;
    }
    const SourceAdmission pick{this};
    auto* source = sourceAt(event);
    if (!pick.current()) return;
    if (!source) {
        commandMessage(tr("Pick a visible top-level %1 in this editable document.").arg(sourceKindName(m_sourceKind)));
        return;
    }
    useSource(source);
}

void LC_ActionOffsetCurveUpdateSource::useSource(RS_Entity* source) {
    if (isPreparing()) return;
    const QPointer<LC_ActionOffsetCurveUpdateSource> alive(this);
    const auto clearSource = qScopeGuard([alive] {
        if (alive) { alive->m_source = nullptr; alive->m_sourceId = 0; }
    });
    m_source = source;
    auto* member = liveMember(source);
    m_sourceId = member ? member->getId() : 0;
    trigger();
}

void LC_ActionOffsetCurveUpdateSource::onMouseRightButtonReleaseSelected(int, const LC_MouseEvent*) {
    if (currentContext()) finish();
}

void LC_ActionOffsetCurveUpdateSource::updateActionPromptForSelection() {
    updatePromptTRCancel(tr("Select offset curves") + getSelectionCompletionHintMsg(),
        MOD_SHIFT_AND_CTRL(tr("Select contour"), tr("Complete selection")));
}

void LC_ActionOffsetCurveUpdateSource::updateActionPromptForSelected(int) {
    updatePromptTRCancel(isPreparing() ? tr("Updating offset curves...") :
        tr("Select source %1").arg(sourceKindName(m_sourceKind)));
}

LC_ActionOptionsWidget* LC_ActionOffsetCurveUpdateSource::createOptionsWidget() {
    return new UpdateSourceOptions();
}

RS2::CursorType LC_ActionOffsetCurveUpdateSource::doGetMouseCursorSelected(int) {
    return RS2::SelectCursor;
}

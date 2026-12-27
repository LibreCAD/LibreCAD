/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#include <functional>

#include <QEventLoop>
#include <QTimer>

#include "lc_actiontestsupport.h"
#include "lc_offsetcurveactiontestsupport.h"
#include "lc_offsetpreviewsnapshot.h"
#include "rs_modification.h"

class LC_OffsetCreationActionTestAccess final {
public:
    static bool busy(const LC_ActionModifyOffset& action) { return action.m_worker->busy(); }
    static qint64 requests(const LC_ActionModifyOffset& action) { return action.m_requestId; }
    static void timeout(LC_ActionModifyOffset& action, bool enabled) {
        action.m_worker->m_commitLimit = enabled ? 1 : LC_OffsetWorkerClient::Deadlines::commit;
    }
};

namespace {

using lc::test::eventAt;

class CapturingContext final : public LC_ActionContext {
public:
    QString prompt;
    QStringList messages;

    void updateActionPrompt(const QString& left, [[maybe_unused]] const QString& right,
                            [[maybe_unused]] const LC_ModifiersInfo& modifiers) override {
        prompt = left;
    }

    void commandMessage(const QString& message) override {
        messages << message;
    }
};

class OffsetProbe final : public LC_ActionModifyOffset {
public:
    explicit OffsetProbe(LC_ActionContext* context) : LC_ActionModifyOffset(context) {}

    using LC_ActionModifyOffset::SetReferencePoint;
    using LC_ActionModifyOffset::SetPosition;
    using LC_ActionModifyOffset::doProcessCommand;
    using LC_ActionModifyOffset::onMouseLeftButtonReleaseSelected;
    using LC_ActionModifyOffset::onMouseMoveEventSelected;
    using LC_ActionModifyOffset::updateActionPromptForSelected;
    using LC_ActionModifyOffset::updateActionPromptForSelection;
    using LC_ActionModifyOffset::onMouseRightButtonReleaseSelected;
    using LC_ActionPreSelectionAwareBase::m_selectedEntities;
    using LC_ActionPreSelectionAwareBase::m_selectionComplete;
    using RS_ActionSelectBase::m_catchForSelectionEntityTypes;
    using RS_PreviewActionInterface::catchEntityByEvent;
    using RS_PreviewActionInterface::deletePreviewAndHighlights;
    using RS_PreviewActionInterface::drawPreviewAndHighlights;
    using RS_PreviewActionInterface::m_preview;
    using RS_Snapper::m_infoCursorOverlayData;
    RS_OffsetData& options() { return *m_offsetData; }
    auto previewCache(const RS_Entity* source) const { return m_previewCache->snapshot(source); }
    const LC_OffsetBatchOutcome& workerReport() const { REQUIRE(m_workerReport); return *m_workerReport; }
};

class Graphic final : public RS_Graphic {
public:
    using RS_Graphic::countUndoCycles;
    using RS_Graphic::countRedoCycles;
};

void observeCreation(const std::function<bool()>& ready) {
    if (ready()) return;
    QEventLoop loop; QTimer poll, watchdog; bool expired = false;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (ready()) loop.quit(); });
    QObject::connect(&watchdog, &QTimer::timeout, &loop, [&] { expired = true; loop.quit(); });
    watchdog.setSingleShot(true); watchdog.start(3500); poll.start(1); loop.exec(); REQUIRE_FALSE(expired);
}

} // namespace

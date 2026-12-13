/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// RS_FilterDXFRW's offset-curve XDATA: carrier import, deferred admission and the XDATA context.
#include "intern/dwgreader.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <set>
#include <sstream>
#include <streambuf>
#include <stack>
#include <type_traits>
#include <utility>
#include <vector>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryFile>
#include <QByteArrayView>
#include <QStringConverter>
#include <QStringList>
#include "intern/drw_textcodec.h"
#include "lc_offsetcurve.h"
#include "lc_offsetcurvecarrier.h"
#include "lc_offsetimportsession.h"
#include "../offset_worker/lc_offsetworkertolerance.h"
#include "rs_ellipse.h"
#include "rs_filterdxfrw.h"
#include "rs_spline.h"
#include "rs_debug.h"

namespace {
// A carrier that stays ordinary geometry, counted once as downgraded.
void refuse(LC_OffsetImportBudget &budget, LC_OffsetImportDiagnostic::Kind kind, int reason, std::size_t item = 0) {
  ++budget.refused;
  budget.report(kind, reason, item);
}
} // namespace

bool RS_FilterDXFRW::addOffsetSpline(const DRW_Spline &data,
                                     const LC_OffsetCurveXData::ParseResult &parsed,
                                     bool context,
                                     const LC_OffsetCurveXData::XData *&remaining) {
  namespace xd = LC_OffsetCurveXData;
  using Kind = LC_OffsetImportDiagnostic::Kind;
  reportOffsetXDataDiagnostics("import", parsed.diagnostics);
  // One known carrier on a SPLINE, with its definition and the XDATA left after it.
  const bool sourced = parsed.status == xd::Status::Schema2 || parsed.status == xd::Status::Schema3;
  const bool carrier = context && (sourced || parsed.status == xd::Status::Schema1) &&
      parsed.definition && parsed.remaining && parsed.knownCandidates == 1 && data.eType == DRW::SPLINE;
  const bool deferring = m_deferOffsetAdmission && m_offsetImportBudget;
  if (deferring) {
    for (const auto &diagnostic : parsed.diagnostics)
      m_offsetImportBudget->report(Kind::XData, int(diagnostic.reason), diagnostic.item);
    if (parsed.knownCandidates && !carrier) ++m_offsetImportBudget->refused;
  }
  if (!carrier || (sourced && !parsed.definition->source)) return false;
  const auto raw = LC_OffsetCurveCarrier::fromRawSpline(data);
  if (m_offsetCurveCacheOnlyImport) {
    auto display = raw
        ? std::make_unique<RS_Spline>(m_currentContainer, *raw.data)
        : ordinarySpline(data);
    applyImportedSplineAttributes(display.get(), &data, remaining);
    m_currentContainer->addEntity(display.release());
    return true;
  }
  if (!raw) {
    if (m_offsetImportBudget && (sourced || m_deferOffsetAdmission))
      refuse(*m_offsetImportBudget, Kind::Carrier, int(raw.refusal), raw.item.value_or(0));
    if (!sourced)
      RS_DEBUG->print(RS_Debug::D_WARNING,
          "RS_FilterDXFRW: raw offset carrier refused reason=%d item=%zu",
          static_cast<int>(raw.refusal), raw.item.value_or(0));
    // Until a joined op-8 receipt certifies a source/cache pair, ordinary
    // fallback geometry keeps the exact schema-2 XDATA.
    if (sourced) remaining = &data.extData;
    return false;
  }
  if (sourced) {
    if (deferring) {
      try {
        auto source = parsed.definition->source->source.makeEntity();
        const double magnitude = std::abs(parsed.definition->source->signedDistance);
        const auto sourceOptions = source && std::isfinite(magnitude) && magnitude > RS_TOLERANCE
            ? LC_OffsetWorkerTolerance::directOptions(*parsed.definition->source, *source)
            : std::nullopt;
        const double tolerance = sourceOptions
            ? sourceOptions->tolerance.requestedGeometry
            : std::numeric_limits<double>::quiet_NaN();
        // A refused admission is counted by the budget itself.
        if (!std::isfinite(tolerance) || tolerance <= 0) refuse(*m_offsetImportBudget, Kind::Carrier, -1);
        else if (deferOffsetCarrier(data, remaining, *raw.data, *parsed.definition, tolerance, true)) return true;
      } catch (const std::bad_alloc &) {
        refuse(*m_offsetImportBudget, Kind::Budget, 2);
      }
    }
    remaining = &data.extData;
    return false;
  }
  const auto &definition = parsed.definition->geometry;
  const RS_Ellipse source{nullptr, definition.basis};
  const double tolerance = LC_CurveOffset::toleranceFor(
      source, definition.distance, definition.relTolerance);
  if (!std::isfinite(tolerance) || tolerance <= 0) {
    if (deferring) refuse(*m_offsetImportBudget, Kind::Carrier, -1);
    return false;
  }
  if (m_deferOffsetAdmission) {
    try {
      if (deferOffsetCarrier(data, remaining, *raw.data, *parsed.definition, tolerance, false)) return true;
    } catch (const std::bad_alloc &) {
      if (m_offsetImportBudget) refuse(*m_offsetImportBudget, Kind::Budget, 2);
    }
    RS_DEBUG->print(RS_Debug::D_WARNING,
        "RS_FilterDXFRW: deferred offset admission refused; keeping ordinary geometry");
    return false;
  }
  try {
    RS_Spline cache{m_currentContainer, *raw.data};
    LC_OffsetCheckResult checked;
    LC_OffsetCurveRefusal refusal = LC_OffsetCurveRefusal::InvalidInput;
    auto native = LC_OffsetCurve::adopt(cache, definition, tolerance, &checked, {}, &refusal);
    if (native) {
      if (native->setOwnedExtensions(parsed.definition->reservedFlags, parsed.definition->tail)) {
        applyImportedSplineAttributes(native.get(), &data, remaining);
        m_currentContainer->addEntity(native.release());
        return true;
      }
      RS_DEBUG->print(RS_Debug::D_WARNING,
          "RS_FilterDXFRW: offset owned-extension storage refused; keeping ordinary geometry");
    } else {
      RS_DEBUG->print(RS_Debug::D_WARNING,
          "RS_FilterDXFRW: offset adoption refused native=%d check=%d",
          static_cast<int>(refusal), static_cast<int>(checked.reason));
    }
  } catch (const std::bad_alloc &) {
    RS_DEBUG->print(RS_Debug::D_WARNING, "RS_FilterDXFRW: offset adoption allocation refused");
  }
  return false;
}

bool RS_FilterDXFRW::deferOffsetCarrier(const DRW_Spline &data,
                                        const LC_OffsetCurveXData::XData *remaining,
                                        const RS_SplineData &cache,
                                        const LC_OffsetCurveXData::Definition &definition,
                                        double tolerance, bool keepXData) {
  if (!m_offsetImportBudget ||
      !m_offsetImportBudget->admit(cache, definition, remaining->size(), keepXData ? &data.extData : nullptr))
    return false;
  auto fallback = ordinarySpline(data);
  applyImportedSplineAttributes(fallback.get(), &data, remaining);
  if (!fallback->cloneMetadataFits(1024, std::size_t{1} << 20, 4096)) {
    refuse(*m_offsetImportBudget, LC_OffsetImportDiagnostic::Kind::Budget, 1);
    m_currentContainer->addEntity(fallback.get()); fallback.release();
    return true;
  }
  auto carrier = std::make_shared<LC_OffsetImportPlaceholder::Carrier>();
  carrier->cache = cache;
  carrier->definition = definition;
  if (keepXData) carrier->fallbackXData = data.extData;
  carrier->tolerance = tolerance;
  auto pending = std::make_unique<LC_OffsetImportPlaceholder>(*fallback, std::move(carrier));
  m_currentContainer->addEntity(pending.get()); pending.release();
  return true;
}

std::optional<RS_FilterDXFRW::OffsetXDataContext>
RS_FilterDXFRW::makeOffsetXDataContext(bool dwg, DRW::Version version,
                                      const QString &codePage, bool binary) {
  switch (version) {
  case DRW::AC1009: case DRW::AC1012: case DRW::AC1014:
  case DRW::AC1015: case DRW::AC1018: case DRW::AC1021:
  case DRW::AC1024: case DRW::AC1027: case DRW::AC1032:
    break;
  default:
    return std::nullopt;
  }
  OffsetXDataContext context;
  context.codec = std::make_shared<DRW_TextCodec>();
  context.codec->setVersion(version, !dwg);
  auto &options = context.options;
  options.eed = dwg;
  options.asciiDxf = !binary;
  options.binaryDxfR12 = binary && version == DRW::AC1009;
  if (dwg) {
#ifdef DWGSUPPORT
    const QByteArray name = codePage.toUtf8();
    const char *selected = dwgCodePageName(dwgCodePageId(name.constData()));
    context.codec->setByteCodePage(selected ? selected : "ANSI_1252");
#else
    return std::nullopt;
#endif
  } else {
    context.codec->setCodePage(codePage.toUtf8().toStdString(), true);
  }
  options.textEncoding = version <= DRW::AC1018
      ? LC_OffsetCurveXData::TextEncoding::Legacy
      : dwg ? LC_OffsetCurveXData::TextEncoding::Utf16
            : LC_OffsetCurveXData::TextEncoding::Utf8;
  if (options.textEncoding == LC_OffsetCurveXData::TextEncoding::Legacy) {
    const auto codec = context.codec;
    options.legacyEncodedBytes = [codec, dwg](std::string_view text)
        -> std::optional<std::size_t> {
      const auto encoded = dwg ? codec->fromUtf8CP8(text) : codec->fromUtf8(text);
      const auto decoded = dwg ? codec->toUtf8CP8(encoded) : codec->toUtf8(encoded);
      if (decoded != text) return std::nullopt;
      return encoded.size();
    };
  }
  return context;
}

std::optional<RS_FilterDXFRW::OffsetXDataContext>
RS_FilterDXFRW::offsetInputContext() const {
  if (m_offsetInputKind == OffsetInputKind::None ||
      (m_offsetInputKind == OffsetInputKind::Dxf && m_dxfR == nullptr))
    return std::nullopt;
  // Operation-local source metadata, never the destination graphic's variables.
  const bool dwg = m_offsetInputKind == OffsetInputKind::Dwg;
  return makeOffsetXDataContext(dwg, m_offsetInputVersion, m_offsetInputCodePage,
                                !dwg && m_dxfR->isBinary());
}

void RS_FilterDXFRW::reportOffsetXDataDiagnostics(
    const char *operation, const LC_OffsetCurveXData::Diagnostics &diagnostics) {
  for (const auto &diagnostic : diagnostics)
    RS_DEBUG->print(RS_Debug::D_WARNING,
        "RS_FilterDXFRW: offset XDATA %s reason=%d item=%zu",
        operation, static_cast<int>(diagnostic.reason), diagnostic.item);
}

void RS_FilterDXFRW::applyImportedSplineAttributes(
    RS_Entity *entity, const DRW_Spline *raw,
    const LC_OffsetCurveXData::XData *remaining) {
  if (!entity) return;
  setEntityAttributes(entity, raw);
  // The common setter ignores empty raw XDATA; successful empty stripping must
  // still replace it. Null means parsing could not safely produce a remainder.
  if (remaining) entity->setDrwExtData(*remaining);
}

std::optional<LC_OffsetCurveXData::XData>
RS_FilterDXFRW::mergedOffsetSplineXData(const RS_Entity &source,
                                       bool includeDefinition) {
  namespace xd = LC_OffsetCurveXData;
  const auto fail = [this](xd::Reason reason = xd::Reason::Encoding) -> std::optional<xd::XData> {
    RS_DEBUG->print(RS_Debug::D_WARNING,
        "RS_FilterDXFRW: refusing unsafe offset spline serialization reason=%d",
        static_cast<int>(reason));
    m_writeFailed = true;
    return std::nullopt;
  };
  if (!m_offsetOutputContext) return fail(xd::Reason::InvalidOptions);
  try {
    const auto &context = *m_offsetOutputContext;
    std::optional<xd::Definition> current;
    const auto *native = dynamic_cast<const LC_OffsetCurve *>(&source);
    if (includeDefinition && native && native->hasGeneralizedSourceDefinition()) {
      if (native->unknownOwnedTail().size() > xd::MaximumTailItems) return fail(xd::Reason::TailLimit);
      xd::Definition definition;
      definition.source = *native->sourceDefinition();
      definition.reservedFlags = native->unknownOwnedFlags();
      definition.tail = native->unknownOwnedTail();
      current = std::move(definition);
    } else if (includeDefinition && native && native->hasEditableDefinition()) {
      if (native->unknownOwnedTail().size() > xd::MaximumTailItems) return fail(xd::Reason::TailLimit);
      current = xd::Definition{native->definition(), native->unknownOwnedFlags(),
                               native->unknownOwnedTail()};
    }
    xd::Diagnostics diagnostics;
    auto merged = xd::forExport(source.getDrwExtData(), current,
                                 context.options, &diagnostics);
    reportOffsetXDataDiagnostics("export", diagnostics);
    if (!merged) return fail();
    if (context.options.eed &&
        context.options.textEncoding == xd::TextEncoding::Utf16) return merged;
    // The helper sizes the actual encoder, but sizing cannot establish a
    // lossless inverse. Do not rewrite shared foreign tags to make them fit.
    for (const auto &tag : *merged) {
      if (!tag || tag->type() != DRW_Variant::STRING || !tag->content.s) continue;
      const int code = tag->code();
      if (code != 1000 && code != 1001 && code != 1003) continue;
      if (context.options.eed && code == 1003) continue;
      const auto &original = *tag->content.s;
      std::string encodedInput;
      const bool caret = !context.options.eed && context.options.asciiDxf && code == 1000;
      if (caret) encodedInput = DRW_TextCodec::encodeDxfXDataString(original);
      const std::string_view input = caret ? std::string_view(encodedInput) : std::string_view(original);
      const auto encoded = context.options.eed
          ? context.codec->fromUtf8CP8(input) : context.codec->fromUtf8(input);
      auto decoded = context.options.eed
          ? context.codec->toUtf8CP8(encoded) : context.codec->toUtf8(encoded);
      if (caret) decoded = DRW_TextCodec::decodeDxfXDataString(decoded);
      // The selected reader must recover the exact logical string. Literal
      // Unicode/MIF escape spellings without a lossless inverse still refuse.
      if (decoded != original) return fail();
    }
    return merged;
  } catch (const std::bad_alloc &) {
    return fail(xd::Reason::ResourceLimit);
  }
}

/*
 * This file is part of LibreCAD, a 2D CAD program.
 * Copyright (C) 2026 LibreCAD.org
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef LC_OFFSETWORKERREQUEST_H
#define LC_OFFSETWORKERREQUEST_H

#include "lc_offsetcachetrim.h"
#include "lc_offsetcurve.h"
#include "lc_offsetsource.h"
#include "rs_modification.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "lc_offsetpreviewsnapshot.h"

#include <QCborArray>
#include <cstddef>
#include <optional>
#include <variant>

/** Owned request values only. Syntax admission is NOT a geometric certificate. */
namespace LC_OffsetWorkerRequest {
struct Token {
    qint64 requestId = 0;
    qint64 generation = 0;
    qint64 sourceRevision = 0;
    qint64 undoEpoch = 0;
};
struct Segment { RS_Vector start, end; };
using Cutter = std::variant<Segment, RS_ArcData, RS_CircleData, RS_EllipseData, RS_SplineData>;
struct Generate {
    LC_EllipseOffsetDefinition definition;
    LC_OffsetRunLimits limits;
    std::optional<RS_Vector> throughPoint;
};
struct ValidateCache {
    RS_SplineData cache;
    LC_EllipseOffsetDefinition definition;
    double worldTolerance = 0;
    LC_OffsetCheckLimits limits;
};
struct TrimCache {
    RS_SplineData cache;
    Cutter cutter;
    LC_OffsetCacheTrim::Pick pick;
    LC_OffsetCacheTrim::Limits limits;
};
struct TrimConic {
    RS_SplineData cache;
    Cutter conic; // Only Arc, Circle and Ellipse are admitted.
    LC_OffsetCacheTrim::Pick conicPick;
    std::optional<LC_OffsetCacheTrim::Pick> cachePick;
    LC_OffsetCacheTrim::Limits limits;
};
struct CheckThrough {
    RS_SplineData cache;
    LC_EllipseOffsetDefinition definition;
    double worldTolerance = 0;
    RS_Vector point;
    LC_OffsetCheckLimits limits;
};
/** Geometry-only source series. Bounds preserve the original drawn-curve side
 * policy without repairing raw input or constructing a synthetic document.
 */
struct Produce {
    std::variant<RS_EllipseData, RS_SplineData, LC_OffsetSourceGeometry> source;
    LC_OffsetSourceContext context;
    std::optional<RS_Vector> minimum, maximum;
    RS_Vector coordinate;
    std::optional<RS_Vector> fallback;
    double distance = 0;
    int copies = 1;
    bool asOffsetCurve = false, preview = false;
    LC_OffsetBatchLimits limits;
    LC_OffsetMode mode{LC_OffsetMode::Curve};
    LC_CurveFillRule fillRule{LC_CurveFillRule::NonZero};
    LC_OffsetJoin join{LC_OffsetJoin::Miter};

    const LC_OffsetPolylineData* polyline() const;
    const RS_CircleData* areaCircle() const;
    bool producesPolylines() const { return mode == LC_OffsetMode::Curve && polyline(); }
    bool hasValidPolicy(bool cached = false) const;
};
struct CachedProduce {
    Produce produce;
    LC_OffsetPreviewSnapshot cache;
};
/** General source geometry job. Results are bounded ordinary branches, not a native cache certificate. */
struct GenerateSource {
    LC_OffsetSourceDefinition definition;
    LC_OffsetRunLimits limits;
};
/** Regenerate a typed source and accept only its exact canonical single cache. */
struct ValidateSourceCache {
    RS_SplineData cache;
    LC_OffsetSourceDefinition definition;
    LC_OffsetRunLimits limits;
};
struct Request {
    Token token;
    std::variant<Generate, ValidateCache, TrimCache, TrimConic, CheckThrough, Produce, CachedProduce,
                 GenerateSource, ValidateSourceCache> operation;
};

/** Shared strict value syntax, NOT C certificates or geometric proof.
 * These use exactly the request layouts and admission caps, including latent
 * fields. No geometry is normalized or repaired; refusals have no partial value.
 */
namespace Values {
inline constexpr std::size_t MaximumSourceControlPoints = 16384;
inline constexpr std::size_t MaximumSourceKnots = 32768;
inline constexpr std::size_t MaximumSourceFitPoints = 4096;

std::optional<QCborArray> encodeCache(const RS_SplineData&);
std::optional<RS_SplineData> decodeCache(const QCborArray&);
std::optional<QCborArray> encodeDefinition(const LC_EllipseOffsetDefinition&);
std::optional<LC_EllipseOffsetDefinition> decodeDefinition(const QCborArray&);
std::optional<QCborArray> encodeSourceGeometry(const LC_OffsetSourceGeometry&);
std::optional<LC_OffsetSourceGeometry> decodeSourceGeometry(const QCborArray&);
std::optional<QCborArray> encodeProducedGeometry(const LC_OffsetSourceGeometry&);
std::optional<LC_OffsetSourceGeometry> decodeProducedGeometry(const QCborArray&);
bool isSourceGeometryEncodable(const LC_OffsetSourceGeometry&);
/** Check the wire item budget before staging a polyline in either mode. */
bool fitsPolylineRequest(const LC_OffsetSourceGeometry&, bool hasMinimum, bool hasMaximum, bool hasFallback);
std::optional<QCborArray> encodeSourceDefinition(const LC_OffsetSourceDefinition&);
std::optional<LC_OffsetSourceDefinition> decodeSourceDefinition(const QCborArray&);
std::optional<QCborArray> encodePick(const LC_OffsetCacheTrim::Pick&);
std::optional<LC_OffsetCacheTrim::Pick> decodePick(const QCborArray&);
std::optional<QCborArray> encodeCutter(const Cutter&);
std::optional<Cutter> decodeCutter(const QCborArray&);
std::optional<QCborArray> encodePreview(const LC_OffsetPreviewSnapshot&);
std::optional<LC_OffsetPreviewSnapshot> decodePreview(const QCborArray&);
bool scanPreview(const QCborArray&);
}

/** Envelope [ProtocolVersion, [requestId,generation,sourceRevision,undoEpoch], op, body].
 * Bodies: [definition,run,throughPoint-or-null], [cache,definition,worldTolerance,check],
 * [cache,cutter,pick,trim], [cache,conic,conicPick,cachePick-or-null,trim].
 * CheckThrough (op 4): [cache,definition,worldTolerance,point,check].
 * Produce (op 5): [source,context,bounds,coordinate,fallback-or-null,distance,
 * copies,asOffsetCurve,preview,batchLimits,mode,fillRule,join]. Curve uses NonZero.
 * Curve polylines accept Miter or Round without caching or native adoption.
 * All other requests use the default Miter field.
 * Area accepts explicitly closed typed sources (circle, ellipse, polyline,
 * spline or spline points) with NonZero or EvenOdd, without adoption or reuse.
 * CachedProduce (op 6): [Curve Produce-body,preview-snapshot]. Snapshot
 * [revision,otherEntries,cleared,entries], entry [side,magnitude,budget,status,
 * usage,validation,error-or-null,ordinary-Cutter-values]. Only LINE and raw
 * normalized nonrational spline geometry is admitted; it is not a C certificate.
 * Source [0 ellipse / 1 raw spline / 2 typed geometry,record]; context [topLevel,nativeSource,definition-or-null];
 * bounds [minimum-or-null,maximum-or-null]; batchLimits [outputBudget,samples,pairs,requestDeep].
 * Copies are 1..100. Signed distances are finite; zero/overflow are typed kernel refusals.
 * GenerateSource (op 7): [tagged-source-definition,run-limits]. Its reply is
 * ordinary generated geometry only and conveys no native cache certificate.
 * ValidateSourceCache (op 8): [canonical-cache,tagged-source-definition,run-limits].
 * It reruns source generation and accepts only an exactly equal canonical
 * one-entity cache; no cache repair or partial output is returned.
 * No attributes, document identity, cache import or publication authority is transported.
 * Cutter [ordinal 0..4,record]; vector [x,y,z,valid]; pick [point,hint-or-null,seed-or-null].
 * Definition [basis,distance,towardCentre,cacheReversed,relTolerance].
 * Source-definition spline adds fitTolerance,fitTangentsConstrained,startTangent,endTangent
 * to [controls,knots,weights,fit,degree,type,savedOpenType,savedOpenKnots,closed,periodic].
 * Ordinary cache splines keep the ten-field form and never carry source metadata.
 * Arc/ellipse/circle and budget arrays follow their native data member order,
 * including rendering caches. Run [outputBudget,maxSamples,maxIntersectionPairs,check].
 * Record arrays have exact arity; collection arrays have bounded counts.
 * Doubles are finite CBOR doubles, never integers. Raw floating-point width and
 * framing are checked separately by LC_OffsetWorkerWire before typed decoding.
 * Spline degree and worldTolerance are transported without geometric validation.
 * Refusals return no partial request. Only allocation exceptions may propagate.
 */
std::optional<QCborArray> encode(const Request&);
std::optional<Request> decode(const QCborArray&);
/** Allocation-free admission for already owned values; still not geometry validation. */
bool admitted(const Request&);
}
#endif

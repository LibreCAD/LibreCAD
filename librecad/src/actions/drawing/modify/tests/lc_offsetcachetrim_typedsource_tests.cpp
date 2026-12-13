/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Trim Two on worker-created typed line, arc, circle, ellipse, spline and polyline offsets.

#include "lc_offsetcachetrim_action_fixture.h"

TEST_CASE("T Trim Two action trims a worker-created typed line offset against a circle in both pick orders",
          "[gui][lc-offsetcurve][trim-action][typed-source][line][trim-two]") {
    const std::array<double, 4> orientations{{
        0.0, 0.37, 1.5707963267948966, 1.5707953267948966}};
    for (const double scale : {1.0, 1e5, 1e6})
    for (const double angle : orientations)
    for (const bool lineFirst : {false, true}) {
        CAPTURE(scale, angle, lineFirst);
        Drawing<true> f;
        const RS_Vector center = scale == 1.0 ? RS_Vector{0, 0}
            : scale == 1e5 ? RS_Vector{1e12, -2e12} : RS_Vector{1e13, -2e13};
        if (center.x != 0.0) {
            const double zoom = scale == 1e6 ? 1e-5 : .001;
            f.view.getViewPort()->setSize(640, 480);
            f.view.getViewPort()->setOffsetAndFactor(
                qRound(320.0 - center.x * zoom),
                qRound(240.0 - center.y * zoom), zoom);
        }
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {scale, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, .25 * scale, false);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        const RS_Vector direction{std::cos(angle), std::sin(angle)};
        const RS_Vector normal{-direction.y, direction.x};
        auto* source = new RS_Line(&f.graphic, RS_LineData{
            center - direction * scale, center + direction * scale});
        f.graphic.addEntity(source);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Line);
        update.use(source);
        lc::test::awaitUpdate(update);
        REQUIRE(update.lastReport().updated == 1);
        REQUIRE(previous->isDeleted());
        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);

        double first = 0, last = 0;
        REQUIRE(native->getParameterDomain(first, last));
        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        const double parameter = breaks.front() + (breaks[1] - breaks.front()) * .43;
        const RS_Vector intersection = native->getPointAt(parameter);
        auto* cutter = new RS_Line(&f.graphic,
            RS_LineData{intersection - normal * (2.0 * scale),
                        intersection + normal * (2.0 * scale)});
        f.graphic.addEntity(cutter);
        const RS_Vector nativePick = native->getPointAt(
            breaks.front() + (breaks[1] - breaks.front()) * .9);
        const RS_Vector cutterPick = intersection + normal * (1.5 * scale);

        f.action->click(lineFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto previewUndoEpoch = f.graphic.undoStateEpoch();
        f.action->hover(lineFirst ? cutterPick : nativePick);
        CHECK_FALSE(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);

        f.action->click(lineFirst ? cutterPick : nativePick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        for (auto* entity : live(f.graphic)) {
            if (entity == source) continue;
            REQUIRE(entity->rtti() != RS2::EntityOffsetCurve);
            fragments.push_back(entity);
        }
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntitySpline;
        }));
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntityLine;
        }));

        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
            RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        const auto close = [](double a, double b) {
            return std::abs(a - b) <= 2e-10 * std::max({1.0, std::abs(a), std::abs(b)});
        };
        const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
            return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
        };
        const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
            if (expected.rtti() != actual.rtti()) return false;
            if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Spline*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                    x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                    x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
                for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                    if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
                for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                    if (!close(x.knotslist[i], y.knotslist[i])) return false;
                for (std::size_t i = 0; i < x.weights.size(); ++i)
                    if (!close(x.weights[i], y.weights[i])) return false;
                return true;
            }
            if (const auto* a = dynamic_cast<const RS_Line*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Line*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                return (closeVector(x.startpoint, y.startpoint) && closeVector(x.endpoint, y.endpoint)) ||
                    (closeVector(x.startpoint, y.endpoint) && closeVector(x.endpoint, y.startpoint));
            }
            return false;
        };
        for (std::size_t i = 0; i < formats.size(); ++i) {
            const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("typed-line-trim-two-%1").arg(i) + (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                unsigned splines = 0, lines = 0;
                for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                    const QString entity = value.toObject().value("entity").toString();
                    splines += entity == QLatin1String("SPLINE");
                    lines += entity == QLatin1String("LINE");
                }
                CHECK(splines > 0);
                CHECK(lines > 0);
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
            const auto expectedEntities = live(f.graphic);
            const auto reopenedEntities = live(reopened);
            REQUIRE(reopenedEntities.size() == expectedEntities.size());
            CHECK(std::none_of(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            std::vector<bool> consumed(reopenedEntities.size(), false);
            for (const auto* expected : expectedEntities) {
                bool found = false;
                for (std::size_t j = 0; j < reopenedEntities.size(); ++j) {
                    if (consumed[j] || !sameGeometry(*expected, *reopenedEntities[j])) continue;
                    consumed[j] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
        }
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK_FALSE(source->isDeleted());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Line);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}

TEST_CASE("T Trim Two action trims a worker-created typed arc offset against a line in both pick orders",
          "[gui][lc-offsetcurve][trim-action][typed-source][arc][trim-two][offset-trim-profile-arc]") {
    const bool pinProfile =
        qEnvironmentVariableIsSet("LC_OFFSET_TRIM_TYPED_ARC_PROFILE");
    const int requestedProfile =
        qEnvironmentVariableIntValue("LC_OFFSET_TRIM_TYPED_ARC_PROFILE");
    REQUIRE_FALSE((pinProfile && (requestedProfile < 0 || requestedProfile > 18)));
    const std::array<std::pair<double, double>, 3> veryHighOriginDomains{{
        {1.2, 3.55}, {2.4, 4.75}, {0.15, 5.95}}};
    for (const unsigned profile : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
                                   9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u, 17u, 18u})
    for (const bool arcFirst : {false, true}) {
        if (pinProfile && profile != static_cast<unsigned>(requestedProfile)) continue;
        CAPTURE(profile, arcFirst);
        Drawing<true> f;
        const bool highOrigin = profile >= 9;
        const bool veryHighOrigin = profile >= 11;
        const RS_Vector center = profile < 9 ? RS_Vector{}
            : veryHighOrigin ? RS_Vector{1e13, -2e13} : RS_Vector{1e12, -2e12};
        if (highOrigin) {
            const double zoom = veryHighOrigin ? 1e-5 : .001;
            f.view.getViewPort()->setSize(640, 480);
            f.view.getViewPort()->setOffsetAndFactor(
                qRound(320.0 - center.x * zoom),
                qRound(240.0 - center.y * zoom), zoom);
        }
        const double offsetDistance = veryHighOrigin ? 25000.0 : highOrigin ? 2500.0 : .25;
        RS_Ellipse seed(nullptr, RS_EllipseData{
            {0, 0}, {veryHighOrigin ? 200000.0 : highOrigin ? 20000.0 : 1.0, 0}, 1, 0, .1, false});
        const bool towardCentre = profile == 7 || profile == 8 || profile == 9 || profile == 12;
        auto initial = LC_OffsetCurve::create(seed, offsetDistance, towardCentre);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        const unsigned highOriginVariant = profile >= 13 ? profile - 13 : 0;
        const auto [veryHighStart, veryHighEnd] =
            veryHighOriginDomains[highOriginVariant / 2];
        const RS_ArcData sourceData = profile >= 13
            ? RS_ArcData{center, 1e6, veryHighStart, veryHighEnd,
                         highOriginVariant % 2 == 1}
            : profile >= 9
            ? RS_ArcData{center, veryHighOrigin ? 1e6 : 1e5, .35, 2.7,
                         profile == 10 || profile == 12}
            : profile == 0
            ? RS_ArcData{{0, 0}, 2, .1, 1.4, false}
            : profile == 1
                ? RS_ArcData{{3, -4}, 3.2, 2.0 * M_PI - .55, .55, false}
                : profile == 2
                    ? RS_ArcData{{-5, 3}, 2.8, .4, 2.0 * M_PI - .4, true}
                    : profile == 3
                        ? RS_ArcData{{3, -4}, 4.0, 1e-4, 2.0 * M_PI - 1e-4, false}
                        : profile == 4
                            ? RS_ArcData{{-3, 4}, 4.3, 2.0 * M_PI - 1e-4, 1e-4, true}
                            : profile == 5
                                ? RS_ArcData{{3, -4}, 4.0, 1e-8, 2.0 * M_PI - 1e-8, false}
                                : profile == 6
                                    ? RS_ArcData{{-3, 4}, 4.3, 2.0 * M_PI - 1e-8, 1e-8, true}
                                    : profile == 7
                                        ? RS_ArcData{{3, -4}, 4.0, 1e-8, 2.0 * M_PI - 1e-8, false}
                                        : RS_ArcData{{-3, 4}, 4.3, 2.0 * M_PI - 1e-8, 1e-8, true};
        REQUIRE(sourceData.isValid());
        auto* source = new RS_Arc(&f.graphic, sourceData);
        f.graphic.addEntity(source);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Arc);
        update.use(source);
        lc::test::awaitUpdate(update);
        REQUIRE(update.lastReport().updated == 1);
        REQUIRE(previous->isDeleted());
        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Arc);
        CHECK(native->definition().distance == offsetDistance);
        CHECK(native->definition().towardCentre == towardCentre);

        double first = 0, last = 0;
        REQUIRE(native->getParameterDomain(first, last));
        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        const double parameter = breaks.front() + (breaks[1] - breaks.front()) * .43;
        const RS_Vector intersection = native->getPointAt(parameter);
        const RS_Vector before = native->getPointAt(parameter - 1e-5);
        const RS_Vector after = native->getPointAt(parameter + 1e-5);
        RS_Vector tangent{after.x - before.x, after.y - before.y};
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        const RS_Vector normal{-tangent.y, tangent.x};
        const double cutterHalfLength = veryHighOrigin ? 100000.0 : highOrigin ? 10000.0 : 3.0;
        auto* cutter = new RS_Line(&f.graphic,
            RS_LineData{intersection - normal * cutterHalfLength,
                        intersection + normal * cutterHalfLength});
        f.graphic.addEntity(cutter);
        const RS_Vector nativePick = native->getPointAt(
            breaks.front() + (breaks[1] - breaks.front()) * .9);
        const RS_Vector cutterPick = intersection + normal * cutterHalfLength * .65;

        f.action->click(arcFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto previewUndoEpoch = f.graphic.undoStateEpoch();
        f.action->hover(arcFirst ? cutterPick : nativePick);
        CHECK_FALSE(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);

        f.action->click(arcFirst ? cutterPick : nativePick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        for (auto* entity : live(f.graphic)) {
            if (entity == source) continue;
            REQUIRE(entity->rtti() != RS2::EntityOffsetCurve);
            fragments.push_back(entity);
        }
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntitySpline;
        }));
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntityLine;
        }));
        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
            RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        const auto close = [](double a, double b) {
            return std::abs(a - b) <= 2e-10 * std::max({1.0, std::abs(a), std::abs(b)});
        };
        const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
            return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
        };
        const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
            if (expected.rtti() != actual.rtti()) return false;
            if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Spline*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                    x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                    x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
                for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                    if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
                for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                    if (!close(x.knotslist[i], y.knotslist[i])) return false;
                for (std::size_t i = 0; i < x.weights.size(); ++i)
                    if (!close(x.weights[i], y.weights[i])) return false;
                return true;
            }
            if (const auto* a = dynamic_cast<const RS_Line*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Line*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                return (closeVector(x.startpoint, y.startpoint) && closeVector(x.endpoint, y.endpoint)) ||
                    (closeVector(x.startpoint, y.endpoint) && closeVector(x.endpoint, y.startpoint));
            }
            if (const auto* a = dynamic_cast<const RS_Arc*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Arc*>(&actual);
                if (!b) return false;
                const RS_Vector aStart = a->getStartpoint();
                const RS_Vector aEnd = a->getEndpoint();
                const RS_Vector bStart = b->getStartpoint();
                const RS_Vector bEnd = b->getEndpoint();
                const bool sameEndpoints = closeVector(aStart, bStart) && closeVector(aEnd, bEnd);
                const bool reversedEndpoints = closeVector(aStart, bEnd) && closeVector(aEnd, bStart);
                return closeVector(a->getCenter(), b->getCenter()) && close(a->getRadius(), b->getRadius()) &&
                    closeVector(a->getMiddlePoint(), b->getMiddlePoint()) &&
                    close(a->getLength(), b->getLength()) && (sameEndpoints || reversedEndpoints);
            }
            return false;
        };
        for (std::size_t i = 0; i < formats.size(); ++i) {
            const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("typed-arc-trim-two-%1").arg(i) + (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                unsigned splines = 0, lines = 0, arcs = 0;
                for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                    const QString entity = value.toObject().value("entity").toString();
                    splines += entity == QLatin1String("SPLINE");
                    lines += entity == QLatin1String("LINE");
                    arcs += entity == QLatin1String("ARC");
                }
                CHECK(splines > 0);
                CHECK(lines > 0);
                CHECK(arcs > 0);
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
            const auto expectedEntities = live(f.graphic);
            const auto reopenedEntities = live(reopened);
            REQUIRE(reopenedEntities.size() == expectedEntities.size());
            CHECK(std::none_of(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            std::vector<bool> consumed(reopenedEntities.size(), false);
            for (const auto* expected : expectedEntities) {
                bool found = false;
                for (std::size_t j = 0; j < reopenedEntities.size(); ++j) {
                    if (consumed[j] || !sameGeometry(*expected, *reopenedEntities[j])) continue;
                    consumed[j] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
            unsigned reopenedArcs = 0;
            for (const auto* entity : reopenedEntities) {
                if (entity->rtti() != RS2::EntityArc) continue;
                ++reopenedArcs;
                const auto* loadedArc = dynamic_cast<const RS_Arc*>(entity);
                REQUIRE(loadedArc);
                CHECK(sameGeometry(*source, *loadedArc));
            }
            CAPTURE(formats[i]);
            CHECK(reopenedArcs == 1);
        }
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK_FALSE(source->isDeleted());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Arc);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}

TEST_CASE("T Trim Two action trims a worker-created typed circle offset against a line in both pick orders",
          "[gui][lc-offsetcurve][trim-action][typed-source][circle][trim-two]") {
    for (const double scale : {0.1, 1.0, 10.0, 1e5, 1e6, 1e7})
    for (const bool circleFirst : {false, true}) {
        CAPTURE(scale, circleFirst);
        Drawing<true> f;
        const RS_Vector center = scale == 1e5 ? RS_Vector{1e12, -2e12}
            : scale >= 1e6 ? RS_Vector{1e13, -2e13} : RS_Vector{0, 0};
        if (center.x != 0.0) {
            const double zoom = scale >= 1e6 ? 1e-5 * (1e6 / scale) : .001;
            f.view.getViewPort()->setSize(640, 480);
            f.view.getViewPort()->setOffsetAndFactor(
                qRound(320.0 - center.x * zoom),
                qRound(240.0 - center.y * zoom), zoom);
        }
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {scale, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, .25 * scale, false);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        auto* source = new RS_Circle(&f.graphic, RS_CircleData{center, 2 * scale});
        f.graphic.addEntity(source);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Circle);
        update.use(source);
        lc::test::awaitUpdate(update);
        REQUIRE(update.lastReport().updated == 1);
        REQUIRE(previous->isDeleted());
        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Circle);

        double first = 0, last = 0;
        REQUIRE(native->getParameterDomain(first, last));
        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        const double parameter = first + (last - first) * .487;
        const RS_Vector intersection = native->getPointAt(parameter);
        const double step = std::max(1e-7, (last - first) * 1e-5);
        const RS_Vector before = native->getPointAt(parameter - step);
        const RS_Vector after = native->getPointAt(parameter + step);
        RS_Vector tangent{after.x - before.x, after.y - before.y};
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        const RS_Vector normal{-tangent.y, tangent.x};
        RS_Vector cutterDirection = normal;
        REQUIRE(cutterDirection.magnitude() > RS_TOLERANCE);
        cutterDirection /= cutterDirection.magnitude();
        cutterDirection += tangent;
        REQUIRE(cutterDirection.magnitude() > RS_TOLERANCE);
        cutterDirection = cutterDirection / cutterDirection.magnitude() * (12.0 * scale);
        auto* cutter = new RS_Line(&f.graphic,
            RS_LineData{intersection - cutterDirection, intersection + cutterDirection});
        f.graphic.addEntity(cutter);
        const RS_Vector nativePick = native->getPointAt(first + (last - first) * .1);
        const RS_Vector cutterPick = intersection + cutterDirection * .75;
        f.action->click(circleFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto previewUndoEpoch = f.graphic.undoStateEpoch();
        f.action->hover(circleFirst ? cutterPick : nativePick);
        CHECK_FALSE(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);

        f.action->click(circleFirst ? cutterPick : nativePick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        for (auto* entity : live(f.graphic)) {
            if (entity == source) continue;
            REQUIRE(entity->rtti() != RS2::EntityOffsetCurve);
            fragments.push_back(entity);
        }
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntitySpline;
        }));
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntityLine;
        }));
        const RS_CircleData sourceBefore = source->getData();
        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
            RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        const auto close = [](double a, double b) {
            return std::abs(a - b) <= 2e-10 * std::max({1.0, std::abs(a), std::abs(b)});
        };
        const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
            return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
        };
        const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
            if (expected.rtti() != actual.rtti()) return false;
            if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Spline*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                    x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                    x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
                for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                    if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
                for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                    if (!close(x.knotslist[i], y.knotslist[i])) return false;
                for (std::size_t i = 0; i < x.weights.size(); ++i)
                    if (!close(x.weights[i], y.weights[i])) return false;
                return true;
            }
            if (const auto* a = dynamic_cast<const RS_Line*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Line*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                return (closeVector(x.startpoint, y.startpoint) && closeVector(x.endpoint, y.endpoint)) ||
                    (closeVector(x.startpoint, y.endpoint) && closeVector(x.endpoint, y.startpoint));
            }
            if (const auto* a = dynamic_cast<const RS_Circle*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Circle*>(&actual);
                return b && closeVector(a->getData().center, b->getData().center) &&
                    close(a->getData().radius, b->getData().radius);
            }
            return false;
        };
        for (std::size_t i = 0; i < formats.size(); ++i) {
            const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("typed-circle-trim-two-%1").arg(i) + (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                unsigned splines = 0, lines = 0, circles = 0;
                for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                    const QString entity = value.toObject().value("entity").toString();
                    splines += entity == QLatin1String("SPLINE");
                    lines += entity == QLatin1String("LINE");
                    circles += entity == QLatin1String("CIRCLE");
                }
                CHECK(splines > 0);
                CHECK(lines > 0);
                CHECK(circles > 0);
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
            const auto expectedEntities = live(f.graphic);
            const auto reopenedEntities = live(reopened);
            REQUIRE(reopenedEntities.size() == expectedEntities.size());
            CHECK(std::none_of(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            std::vector<bool> consumed(reopenedEntities.size(), false);
            for (const auto* expected : expectedEntities) {
                bool found = false;
                for (std::size_t j = 0; j < reopenedEntities.size(); ++j) {
                    if (consumed[j] || !sameGeometry(*expected, *reopenedEntities[j])) continue;
                    consumed[j] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
            unsigned reopenedCircles = 0;
            for (const auto* entity : reopenedEntities) {
                if (entity->rtti() != RS2::EntityCircle) continue;
                ++reopenedCircles;
                const auto* loadedCircle = dynamic_cast<const RS_Circle*>(entity);
                REQUIRE(loadedCircle);
                CHECK(closeVector(loadedCircle->getData().center, sourceBefore.center));
                CHECK(close(loadedCircle->getData().radius, sourceBefore.radius));
            }
            CAPTURE(formats[i]);
            CHECK(reopenedCircles == 1);
        }
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK_FALSE(source->isDeleted());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Circle);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}

TEST_CASE("T Trim kernel certifies exact internal knots on a worker-created closed circle cache",
          "[gui][lc-offsetcurve][trim-action][typed-source][circle][trim-two][exact-knot]") {
    Drawing<true> f;
    RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
    auto initial = LC_OffsetCurve::create(seed, .25, false);
    REQUIRE(initial);
    auto* previous = initial.entity.release();
    f.graphic.addEntity(previous);
    auto* source = new RS_Circle(&f.graphic, RS_CircleData{{0, 0}, 2});
    f.graphic.addEntity(source);
    f.graphic.select(QList<RS_Entity*>{previous}, true);

    UpdateSourceProbe update(&f.context);
    update.init(0);
    update.setSourceKind(LC_OffsetSourceGeometry::Kind::Circle);
    update.use(source);
    lc::test::awaitUpdate(update);
    REQUIRE(update.lastReport().updated == 1);
    LC_OffsetCurve* native = nullptr;
    for (auto* entity : live(f.graphic))
        if (entity->rtti() == RS2::EntityOffsetCurve) native = dynamic_cast<LC_OffsetCurve*>(entity);
    REQUIRE(native);
    const auto breaks = native->getBreakParameters();
    REQUIRE(breaks.size() >= 5);
    const auto& cache = native->getData();
    REQUIRE(cache.degree == 3);
    const RS_Vector firstKnot = cache.controlPoints[cache.degree];
    const RS_Vector lineEnd{-2 * firstKnot.x, 2 * firstKnot.y};
    auto* cutter = new RS_Line(&f.graphic, firstKnot, lineEnd);
    f.graphic.addEntity(cutter);
    const auto pick = native->getPointAt((breaks[2] + breaks[3]) * .5);
    const auto result = LC_OffsetCacheTrim::prepare(native->getData(), *cutter, {pick});
    INFO("refusal=" << int(result.refusal) << ", roots=" << result.rootCount
         << ", pairs=" << result.work.intersections.totalBoxPairs
         << ", leaves=" << result.work.intersections.generatedLeaves
         << ", items=" << result.work.intersections.generatedItems
         << ", depth=" << result.work.intersections.deepestPairRefinement
         << ", kernelItems=" << result.work.kernelItems
         << ", comparisons=" << result.work.kernelComparisons);
    CHECK(result.refusal == LC_OffsetCacheTrim::Refusal::None);
    CHECK(result.rootCount == 2);
    CHECK(result.fragments.size() == 1);
    REQUIRE(result.roots.size() == 2);
    bool exactKnot = false;
    bool interiorCrossing = false;
    for (const auto& root : result.roots) {
        const double sourceParameter = double(root.target.rawSpan) + root.target.localParameter.lo();
        exactKnot |= root.proof == LC_IntersectionProof::AnalyticEndpoint &&
                     sourceParameter == std::round(sourceParameter);
        interiorCrossing |= (root.proof == LC_IntersectionProof::IntervalUniqueTransverse ||
                             root.proof == LC_IntersectionProof::AnalyticMonotoneTransverse) &&
                            std::abs(sourceParameter - std::round(sourceParameter)) > .1;
    }
    CHECK(exactKnot);
    CHECK(interiorCrossing);

    RS_SplineData lineData{1, false};
    lineData.controlPoints = {firstKnot, lineEnd};
    lineData.knotslist = {0, 0, 1, 1};
    lineData.weights = {1, 1};
    const RS_Vector cutterPick = (firstKnot + lineEnd) * .5;
    const auto lineResult = LC_OffsetCacheTrim::prepare(lineData, *native, {cutterPick});
    INFO("line refusal=" << int(lineResult.refusal) << ", roots=" << lineResult.rootCount);
    REQUIRE(lineResult.refusal == LC_OffsetCacheTrim::Refusal::None);
    REQUIRE(lineResult.rootCount == 2);
    REQUIRE(result.fragments.size() == 1);
    REQUIRE(lineResult.fragments.size() == 1);

    const auto nativePick = native->getPointAt((breaks[2] + breaks[3]) * .5);
    f.action->click(nativePick);
    REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
    const auto previewUndoEpoch = f.graphic.undoStateEpoch();
    f.action->hover(cutterPick);
    CHECK_FALSE(f.action->m_preview->isEmpty());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);
    f.action->click(cutterPick);
    REQUIRE(native->isDeleted());
    REQUIRE(cutter->isDeleted());
    const auto committed = live(f.graphic);
    CHECK(std::any_of(committed.begin(), committed.end(), [](const RS_Entity* entity) {
        return entity->rtti() == RS2::EntitySpline;
    }));
    REQUIRE(f.graphic.undo());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    REQUIRE(f.graphic.redo());
    CHECK(native->isDeleted());
    CHECK(cutter->isDeleted());

    const auto expected = live(f.graphic);
    REQUIRE(expected.size() == 3);
    CHECK(std::count_if(expected.begin(), expected.end(), [](const RS_Entity* entity) {
        return entity->rtti() == RS2::EntitySpline;
    }) == 1);
    CHECK(std::count_if(expected.begin(), expected.end(), [](const RS_Entity* entity) {
        return entity->rtti() == RS2::EntityLine;
    }) == 1);
    CHECK(std::count_if(expected.begin(), expected.end(), [](const RS_Entity* entity) {
        return entity->rtti() == RS2::EntityCircle;
    }) == 1);
    const auto close = [](double a, double b) {
        return std::abs(a - b) <= 2e-10 * std::max({1.0, std::abs(a), std::abs(b)});
    };
    const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
        return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
    };
    const auto sameGeometry = [&](const RS_Entity& a, const RS_Entity& b) {
        if (a.rtti() != b.rtti()) return false;
        if (const auto* x = dynamic_cast<const RS_Spline*>(&a)) {
            const auto* y = dynamic_cast<const RS_Spline*>(&b);
            if (!y) return false;
            const auto& xd = x->getData();
            const auto& yd = y->getData();
            if (xd.degree != yd.degree || xd.m_closedFlag != yd.m_closedFlag ||
                xd.m_periodicFlag != yd.m_periodicFlag || xd.controlPoints.size() != yd.controlPoints.size() ||
                xd.knotslist.size() != yd.knotslist.size() || xd.weights.size() != yd.weights.size()) return false;
            for (std::size_t i = 0; i < xd.controlPoints.size(); ++i)
                if (!closeVector(xd.controlPoints[i], yd.controlPoints[i])) return false;
            for (std::size_t i = 0; i < xd.knotslist.size(); ++i)
                if (!close(xd.knotslist[i], yd.knotslist[i])) return false;
            for (std::size_t i = 0; i < xd.weights.size(); ++i)
                if (!close(xd.weights[i], yd.weights[i])) return false;
            return true;
        }
        if (const auto* x = dynamic_cast<const RS_Line*>(&a)) {
            const auto* y = dynamic_cast<const RS_Line*>(&b);
            if (!y) return false;
            const auto& xd = x->getData();
            const auto& yd = y->getData();
            return (closeVector(xd.startpoint, yd.startpoint) && closeVector(xd.endpoint, yd.endpoint)) ||
                   (closeVector(xd.startpoint, yd.endpoint) && closeVector(xd.endpoint, yd.startpoint));
        }
        const auto* x = dynamic_cast<const RS_Circle*>(&a);
        const auto* y = dynamic_cast<const RS_Circle*>(&b);
        return x && y && closeVector(x->getData().center, y->getData().center) &&
               close(x->getData().radius, y->getData().radius);
    };
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
        RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
    QString libreDwgReader = qEnvironmentVariable("DWGREAD");
    if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
    for (std::size_t i = 0; i < formats.size(); ++i) {
        const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
        const auto file = std::filesystem::path(directory.filePath(
            QStringLiteral("typed-circle-exact-knot-trim-two-%1").arg(i) +
            (dwg ? ".dwg" : ".dxf")).toStdString());
        REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
        if (dwg && !libreDwgReader.isEmpty()) {
            QProcess reader;
            reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
            REQUIRE(reader.waitForStarted());
            REQUIRE(reader.waitForFinished(30000));
            INFO(reader.readAllStandardError().toStdString());
            REQUIRE(reader.exitStatus() == QProcess::NormalExit);
            REQUIRE(reader.exitCode() == 0);
            const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
            REQUIRE(document.isObject());
            unsigned splines = 0, lines = 0, circles = 0;
            for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                const QString entity = value.toObject().value("entity").toString();
                splines += entity == QLatin1String("SPLINE");
                lines += entity == QLatin1String("LINE");
                circles += entity == QLatin1String("CIRCLE");
            }
            CHECK(splines == 1);
            CHECK(lines == 1);
            CHECK(circles == 1);
        }
#endif
        RS_Graphic reopened;
        REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
        const auto actual = live(reopened);
        REQUIRE(actual.size() == expected.size());
        CHECK(std::none_of(actual.begin(), actual.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntityOffsetCurve;
        }));
        std::array<bool, 3> consumed{};
        for (const auto* expectedEntity : expected) {
            bool found = false;
            for (std::size_t j = 0; j < actual.size(); ++j) {
                if (consumed[j] || !sameGeometry(*expectedEntity, *actual[j])) continue;
                consumed[j] = true;
                found = true;
                break;
            }
            CAPTURE(formats[i], expectedEntity->rtti());
            CHECK(found);
        }
    }
}

TEST_CASE("T Trim Two action trims a worker-created typed ellipse offset against a line in both pick orders",
          "[gui][lc-offsetcurve][trim-action][typed-source][ellipse][trim-two][offset-trim-profile-ellipse]") {
    const bool pinProfile = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_TYPED_ELLIPSE_ROW");
    const int requestedRow = qEnvironmentVariableIntValue("LC_OFFSET_TRIM_TYPED_ELLIPSE_ROW");
    REQUIRE_FALSE((pinProfile && (requestedRow < 0 || requestedRow > 75)));
    constexpr double rotation = .41;
    constexpr double fullRotation = .67;
    constexpr double inwardRotation = .93;
    constexpr double reversedArcRotation = -.38;
    constexpr double nearCuspRotation = 1.17;
    for (const unsigned profile : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u,
                                   12u, 13u, 14u, 15u, 16u, 17u, 18u, 19u, 20u,
                                   21u, 22u, 23u, 24u, 25u, 26u, 27u, 28u, 29u, 30u, 31u,
                                   32u, 33u, 34u, 35u, 36u, 37u})
    for (const bool ellipseFirst : {false, true}) {
        const unsigned row = profile * 2 + unsigned(ellipseFirst);
        if (pinProfile && row != static_cast<unsigned>(requestedRow)) continue;
        CAPTURE(profile, ellipseFirst, row);
        Drawing<true> f;
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
        const double offsetDistance = profile >= 35 ? .03 :
                                      profile == 5 ? .0135 : profile == 6 ? .003375 :
                                      profile == 7 ? .00084375 : profile == 8 ? .0075 :
                                      profile == 9 ? .0225 : profile == 10 ? .03 :
                                      profile == 11 ? .0315 : profile == 12 ? .03 :
                                      profile == 13 ? .054 : profile == 14 ? .09 :
                                      profile == 15 ? .12 : profile == 16 ? .126 :
                                      profile == 17 ? .0675 : profile == 18 ? .1215 :
                                      profile == 19 ? .2025 : profile == 20 ? .27 :
                                      profile == 21 ? .1875 : profile == 22 ? .3375 :
                                      profile == 23 ? .5625 : profile == 25 ? .5 :
                                      profile == 26 ? .25 :
                                      profile == 27 || profile == 28 || profile == 29 ||
                                      profile == 30 || profile == 31 || profile == 32 ||
                                      profile == 33 ? .5 : .054;
        const bool towardCentre = profile == 3 ||
                                  (profile >= 5 && profile != 25 && profile != 28 &&
                                   profile != 29 && profile != 32);
        auto initial = LC_OffsetCurve::create(seed, offsetDistance, towardCentre);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        const RS_EllipseData sourceData = profile == 0
            ? RS_EllipseData{{0, 0}, {3, 0}, .7, 0, 0, false}
            : profile == 1
                ? RS_EllipseData{{5, -4}, {3 * std::cos(rotation), 3 * std::sin(rotation)},
                                 .5, -.8, 1.1, false, true}
                : profile == 2
                    ? RS_EllipseData{{8, -6}, {2.5 * std::cos(fullRotation),
                                               2.5 * std::sin(fullRotation)},
                                     .9, 0, 0, false}
                    : profile == 3
                        ? RS_EllipseData{{-6, 8}, {2.5 * std::cos(inwardRotation),
                                                   2.5 * std::sin(inwardRotation)},
                                         .9, 0, 0, false}
                    : profile == 4
                        ? RS_EllipseData{{-4, 6}, {3 * std::cos(reversedArcRotation),
                                                   3 * std::sin(reversedArcRotation)},
                                         .6, .25, 1.6, true, true}
                    : profile == 29 || profile == 30
                        ? RS_EllipseData{{-6, 8}, {3 * std::cos(nearCuspRotation),
                                                   3 * std::sin(nearCuspRotation)},
                                         .6, -.4, 2.4, true, false}
                    : profile == 32 || profile == 33
                        ? RS_EllipseData{{-6, 8}, {3 * std::cos(nearCuspRotation),
                                                   3 * std::sin(nearCuspRotation)},
                                         .6, -.4, 2.4, true, true}
                    : profile == 35
                        ? RS_EllipseData{{4, -3}, {3 * std::cos(.37), 3 * std::sin(.37)},
                                         .2, .8, 1.5, true, false}
                    : profile == 36
                        ? RS_EllipseData{{4, -3}, {3 * std::cos(.37), 3 * std::sin(.37)},
                                         .2, -.45, .75, true, false}
                    : profile == 37
                        ? RS_EllipseData{{4, -3}, {3 * std::cos(.37), 3 * std::sin(.37)},
                                         .2, -.45, .75, true, false}
                    : profile == 34
                        ? RS_EllipseData{{-6, 8}, {3 * std::cos(nearCuspRotation),
                                                   3 * std::sin(nearCuspRotation)},
                                         .2, -.4, 2.4, true, false}
                    : profile == 31
                        ? RS_EllipseData{{-6, 8}, {3 * std::cos(nearCuspRotation),
                                                   3 * std::sin(nearCuspRotation)},
                                         .6, .25, 1.6, true, false}
                    : profile == 25 || profile == 26 || profile == 27 || profile == 28
                        ? RS_EllipseData{{-6, 8}, {3 * std::cos(nearCuspRotation),
                                                   3 * std::sin(nearCuspRotation)},
                                         .6, .25, 1.6, true, profile != 28}
                        : RS_EllipseData{{-6, 8}, {3 * std::cos(nearCuspRotation),
                                                   3 * std::sin(nearCuspRotation)},
                                         profile == 6 ? .05 : profile == 7 ? .025 : profile == 24 ? .2 :
                                             profile >= 21 ? .5 : profile >= 17 ? .3 :
                                             profile >= 12 ? .2 : .1,
                                         0, 0, false, profile == 24};
        auto* source = new RS_Ellipse(&f.graphic, sourceData);
        f.graphic.addEntity(source);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Ellipse);
        update.use(source);
        lc::test::awaitUpdate(update);
        const QString updateRefusal = update.lastReport().outcomes.empty()
            ? QString{} : update.lastReport().outcomes.front().refusal;
        CAPTURE(update.lastReport().updated, update.lastReport().refused, updateRefusal);
        if (profile == 20) {
            REQUIRE(update.lastReport().updated == 0);
            REQUIRE(update.lastReport().refused == 1);
            REQUIRE(update.lastReport().outcomes.size() == 1);
            CHECK(update.lastReport().outcomes.front().refusal.contains(
                QStringLiteral("bounded cache validation limit reached")));
            CHECK_FALSE(previous->isDeleted());
            CHECK_FALSE(source->isDeleted());
            CHECK(previous->definition().distance == offsetDistance);
            continue;
        }
        REQUIRE(update.lastReport().updated == 1);
        REQUIRE(previous->isDeleted());
        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        CHECK(native->hasEditableDefinition());
        CHECK_FALSE(native->sourceDefinition());
        CHECK(native->definition().distance == offsetDistance);
        CHECK(native->definition().towardCentre == towardCentre);

        double first = 0, last = 0;
        REQUIRE(native->getParameterDomain(first, last));
        REQUIRE(native->getBreakParameters().size() >= 2);
        const double parameter = first + (last - first) *
                                 (profile == 36 ? .9 :
                                  (profile == 27 || profile == 30 || profile == 31 ||
                                   profile == 32 || profile == 33 || profile == 34) ? .25 :
                                  profile == 29 ? .75 : .487);
        const RS_Vector intersection = native->getPointAt(parameter);
        const double step = std::max(1e-7, (last - first) * 1e-5);
        const RS_Vector before = native->getPointAt(parameter - step);
        const RS_Vector after = native->getPointAt(parameter + step);
        RS_Vector tangent{after.x - before.x, after.y - before.y};
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        RS_Vector cutterDirection{-tangent.y, tangent.x};
        REQUIRE(cutterDirection.magnitude() > RS_TOLERANCE);
        cutterDirection /= cutterDirection.magnitude();
        if (profile != 3 && profile < 5) cutterDirection += tangent;
        REQUIRE(cutterDirection.magnitude() > RS_TOLERANCE);
        cutterDirection = cutterDirection / cutterDirection.magnitude() * (profile >= 35 ? 2.0 : 18.0);
        auto* cutter = new RS_Line(&f.graphic,
            RS_LineData{intersection - cutterDirection, intersection + cutterDirection});
        f.graphic.addEntity(cutter);
        const std::uint64_t nativeGeometryFingerprint = RS_Spline::geometryFingerprint(native->getData());
        const RS_LineData cutterGeometry = cutter->getData();

        double nativePickFraction = profile >= 5 ? .25 : .1;
        bool hasCertifiedArcPick = false;
        const RS_Vector cutterPick = intersection + cutterDirection * .75;
        if (profile >= 5 && (!ellipseFirst || profile >= 27)) {
            for (const double fraction : {.05, .1, .15, .2, .25, .3, .35, .4,
                                          .45, .5, .55, .6, .65, .7, .75, .8,
                                          .85, .9, .95}) {
                if (profile == 25 && fraction != .25) continue;
                CAPTURE(fraction);
                const auto probe = LC_OffsetCacheTrim::prepare(native->getData(), *cutter,
                    {native->getPointAt(first + (last - first) * fraction)});
                if (profile >= 26) {
                    if (probe.refusal == LC_OffsetCacheTrim::Refusal::None) {
                        if (!hasCertifiedArcPick) nativePickFraction = fraction;
                        hasCertifiedArcPick = true;
                    } else {
                        CHECK(probe.fragments.empty());
                    }
                    continue;
                }
                if (profile == 23 && fraction == .5) {
                    CHECK(probe.refusal == LC_OffsetCacheTrim::Refusal::LimitExceeded);
                    CHECK(probe.fragments.empty());
                    continue;
                }
                REQUIRE(probe.refusal == LC_OffsetCacheTrim::Refusal::None);
                if (profile >= 10) CHECK_FALSE(probe.fragments.empty());
                else CHECK(probe.fragments.size() == 1);
            }
        }
        if (profile >= 26 && !ellipseFirst) {
            if (profile == 37) CHECK_FALSE(hasCertifiedArcPick);
            else CHECK(hasCertifiedArcPick);
        }
        const RS_Vector nativePick = native->getPointAt(first + (last - first) * nativePickFraction);
        f.action->click(ellipseFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto previewUndoEpoch = f.graphic.undoStateEpoch();
        const bool traceEnabled = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_DIAGNOSTICS");
        PreviewStateSampler previewSampler(LC_ActionModifyTrimTestAccess::worker(*f.action), traceEnabled);
        f.action->hover(ellipseFirst ? cutterPick : nativePick);
        previewSampler.sample();
        f.action->waitForTrim();
        previewSampler.stop();
        if (traceEnabled) {
            qInfo().noquote() << "Trim ellipse preview row=" << row << "elapsed=" << previewSampler.elapsed()
                              << "ms; trace:" << previewSampler.describe();
        }
        INFO("preview elapsed=" << previewSampler.elapsed() << "ms; state trace: "
             << previewSampler.describe().toStdString());
        if (profile == 37) CHECK(f.action->m_preview->isEmpty());
        else if (profile != 5) CHECK_FALSE(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);

        f.action->click(ellipseFirst ? cutterPick : nativePick);
        INFO(f.context.messages.join('\n').toStdString());
        if (profile == 37) {
            CHECK_FALSE(native->isDeleted());
            CHECK_FALSE(cutter->isDeleted());
            CHECK(RS_Spline::geometryFingerprint(native->getData()) == nativeGeometryFingerprint);
            CHECK(cutter->getData().startpoint == cutterGeometry.startpoint);
            CHECK(cutter->getData().endpoint == cutterGeometry.endpoint);
            CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);
            CHECK(f.context.messages.join('\n').contains(
                QStringLiteral("uncertain, tangent or overlapping intersections")));
            continue;
        }
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        for (auto* entity : live(f.graphic)) {
            if (entity == source) continue;
            REQUIRE(entity->rtti() != RS2::EntityOffsetCurve);
            fragments.push_back(entity);
        }
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntitySpline;
        }));
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntityLine;
        }));
        CHECK(native->hasEditableDefinition());
        CHECK_FALSE(native->sourceDefinition());
        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
            RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        const auto close = [](double a, double b) {
            return std::abs(a - b) <= 2e-10 * std::max({1.0, std::abs(a), std::abs(b)});
        };
        const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
            return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
        };
        const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
            if (expected.rtti() != actual.rtti()) return false;
            if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Spline*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                    x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                    x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
                for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                    if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
                for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                    if (!close(x.knotslist[i], y.knotslist[i])) return false;
                for (std::size_t i = 0; i < x.weights.size(); ++i)
                    if (!close(x.weights[i], y.weights[i])) return false;
                return true;
            }
            if (const auto* a = dynamic_cast<const RS_Line*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Line*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                return (closeVector(x.startpoint, y.startpoint) && closeVector(x.endpoint, y.endpoint)) ||
                    (closeVector(x.startpoint, y.endpoint) && closeVector(x.endpoint, y.startpoint));
            }
            if (const auto* a = dynamic_cast<const RS_Ellipse*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Ellipse*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (x.isArc || y.isArc) {
                    if (!x.isArc || !y.isArc) return false;
                    const RS_Vector aStart = a->getStartpoint();
                    const RS_Vector aEnd = a->getEndpoint();
                    const RS_Vector bStart = b->getStartpoint();
                    const RS_Vector bEnd = b->getEndpoint();
                    const bool sameEndpoints = closeVector(aStart, bStart) && closeVector(aEnd, bEnd);
                    const bool reversedEndpoints = closeVector(aStart, bEnd) && closeVector(aEnd, bStart);
                    return closeVector(x.center, y.center) && close(x.majorP.magnitude(), y.majorP.magnitude()) &&
                        close(x.ratio, y.ratio) && close(a->getLength(), b->getLength()) &&
                        closeVector(a->getMiddlePoint(), b->getMiddlePoint()) && (sameEndpoints || reversedEndpoints);
                }
                return closeVector(x.center, y.center) && closeVector(x.majorP, y.majorP) &&
                    close(x.ratio, y.ratio) && close(x.angle1, y.angle1) && close(x.angle2, y.angle2) &&
                    x.reversed == y.reversed && x.isArc == y.isArc;
            }
            return false;
        };
        for (std::size_t i = 0; i < formats.size(); ++i) {
            const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("typed-ellipse-trim-two-%1-%2").arg(profile).arg(i) +
                (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                unsigned splines = 0, lines = 0, ellipses = 0;
                for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                    const QString entity = value.toObject().value("entity").toString();
                    splines += entity == QLatin1String("SPLINE");
                    lines += entity == QLatin1String("LINE");
                    ellipses += entity == QLatin1String("ELLIPSE");
                }
                CHECK(splines > 0);
                CHECK(lines > 0);
                CHECK(ellipses > 0);
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
            const auto expectedEntities = live(f.graphic);
            const auto reopenedEntities = live(reopened);
            REQUIRE(reopenedEntities.size() == expectedEntities.size());
            CHECK(std::none_of(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            std::vector<bool> consumed(reopenedEntities.size(), false);
            for (const auto* expected : expectedEntities) {
                bool found = false;
                for (std::size_t j = 0; j < reopenedEntities.size(); ++j) {
                    if (consumed[j] || !sameGeometry(*expected, *reopenedEntities[j])) continue;
                    consumed[j] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
            unsigned reopenedEllipses = 0;
            for (const auto* entity : reopenedEntities) {
                if (entity->rtti() != RS2::EntityEllipse) continue;
                ++reopenedEllipses;
                const auto* loadedEllipse = dynamic_cast<const RS_Ellipse*>(entity);
                REQUIRE(loadedEllipse);
                CHECK(sameGeometry(*source, *loadedEllipse));
            }
            CAPTURE(formats[i]);
            CHECK(reopenedEllipses == 1);
        }
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK_FALSE(source->isDeleted());
        CHECK(native->hasEditableDefinition());
        CHECK_FALSE(native->sourceDefinition());
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}

TEST_CASE("T Trim Two trims a worker-created high-origin ellipse offset",
          "[gui][lc-offsetcurve][trim-action][typed-source][ellipse][high-origin][trim-two]"
          "[offset-trim-profile-high-origin-ellipse]") {
    REQUIRE(lc::test::ensureSettings());
    const std::array<std::pair<double, double>, 6> profiles{{
        {0.1, 0.41}, {0.25, 0.67}, {0.45, 0.17}, {0.45, 1.2},
        {0.75, 0.67}, {0.9, 0.93}}};
    constexpr int profileCount = 52;
    const bool hasRequestedProfile =
        qEnvironmentVariableIsSet("LC_OFFSET_TRIM_HIGH_ORIGIN_ELLIPSE_PROFILE");
    bool profileValid = true;
    const int profile = hasRequestedProfile
        ? qEnvironmentVariableIntValue("LC_OFFSET_TRIM_HIGH_ORIGIN_ELLIPSE_PROFILE", &profileValid)
        : GENERATE(Catch::Generators::range(0, 52));
    REQUIRE(profileValid);
    REQUIRE(profile >= 0);
    REQUIRE(profile < profileCount);
    const bool ellipseFirst = (profile % 2) != 0;
    const bool towardCentre = ((profile / 2) % 2) != 0;
    const int geometryProfile = profile / 4;
    const bool boundedArc = geometryProfile == 12;
    const double frame = geometryProfile < 6 ? 1e12 : 1e13;
    const std::size_t ellipseProfile =
        boundedArc ? 2 : std::size_t(geometryProfile % 6);
    const auto [axisRatio, rotation] = profiles.at(ellipseProfile);
    CAPTURE(frame, axisRatio, rotation, boundedArc, towardCentre, ellipseFirst);
    Drawing<true> f;
    const qint64 requestedPreviewTimeout =
        qEnvironmentVariableIntValue("LIBRECAD_TEST_OFFSET_WORKER_TIMEOUT_MS");
    if (requestedPreviewTimeout > 0) {
      const qint64 previewDeadline = std::clamp<qint64>(
          requestedPreviewTimeout, LC_OffsetWorkerClient::Deadlines::preview,
          LC_OffsetWorkerClient::Deadlines::commit);
      LC_OffsetTrimWorkerTestAccess::previewDeadline(
          LC_ActionModifyTrimTestAccess::worker(*f.action), previewDeadline);
      LC_ActionModifyTrimTestAccess::previewDeadline(*f.action,
                                                     previewDeadline);
    }
    const bool largestFrame = frame == 1e13;
    const double sourceRadius = largestFrame ? 1e6 : 1e5;
    const double offsetDistance =
        sourceRadius * (axisRatio < .2 ? axisRatio * axisRatio * .25 : .025);
    const RS_Vector center{frame, -2 * frame};
    const double zoom = largestFrame ? 5e-5 : .001;
    f.view.getViewPort()->setSize(640, 480);
    f.view.getViewPort()->setOffsetAndFactor(
        qRound(320.0 - center.x * zoom), qRound(240.0 - center.y * zoom), zoom);

    RS_Ellipse seed(
        nullptr,
        RS_EllipseData{{0, 0}, {sourceRadius * .2, 0}, .25, 0, 0, false});
    auto initial = LC_OffsetCurve::create(seed, offsetDistance, towardCentre);
    REQUIRE(initial);
    auto *previous = initial.entity.release();
    f.graphic.addEntity(previous);

    RS_EllipseData sourceData{
        center,
        {sourceRadius * std::cos(rotation), sourceRadius * std::sin(rotation)},
        axisRatio};
    if (boundedArc) {
      sourceData.setAngle1(5.9);
      sourceData.setAngle2(.2);
      sourceData.reversed = true;
    }
    auto *source = new RS_Ellipse(&f.graphic, sourceData);
    f.graphic.addEntity(source);
    f.graphic.select(QList<RS_Entity *>{previous}, true);
    UpdateSourceProbe update(&f.context);
    update.init(0);
    update.setSourceKind(LC_OffsetSourceGeometry::Kind::Ellipse);
    update.use(source);
    lc::test::awaitUpdate(update);
    INFO(f.context.messages.join('\n').toStdString());
    REQUIRE(update.lastReport().updated == 1);
    REQUIRE(previous->isDeleted());

    LC_OffsetCurve *native = nullptr;
    for (auto *entity : live(f.graphic)) {
      if (entity->rtti() != RS2::EntityOffsetCurve)
        continue;
      REQUIRE(native == nullptr);
      native = dynamic_cast<LC_OffsetCurve *>(entity);
    }
    REQUIRE(native);
    CHECK(native->definition().distance == offsetDistance);
    CHECK(native->definition().towardCentre == towardCentre);

    double first = 0, last = 0;
    REQUIRE(native->getParameterDomain(first, last));
    const RS_Vector major{std::cos(rotation), std::sin(rotation)};
    const RS_Vector target = center + major *
                                          (boundedArc     ? -1.0
                                           : towardCentre ? .9
                                                          : 1.2) *
                                          sourceRadius;
    double nativePickParameter = first;
    double nearestDistance = std::numeric_limits<double>::infinity();
    for (unsigned i = 0; i <= 8192; ++i) {
      const double parameter = first + (last - first) * i / 8192.0;
      const double distance = native->getPointAt(parameter).distanceTo(target);
      if (distance >= nearestDistance)
        continue;
      nearestDistance = distance;
      nativePickParameter = parameter;
    }
    const RS_Vector nativePick = native->getPointAt(nativePickParameter);
    const RS_Vector minor{-major.y, major.x};
    const double cutterHalfLength = sourceRadius * axisRatio * 1.5;
    const RS_Vector cutterPick = center + minor * sourceRadius * axisRatio * .8;
    auto *cutter =
        new RS_Line(&f.graphic, RS_LineData{center - minor * cutterHalfLength,
                                            center + minor * cutterHalfLength});
    f.graphic.addEntity(cutter);
    const auto trimProbe =
        LC_OffsetCacheTrim::prepare(native->getData(), *cutter, {nativePick});
    INFO("high-origin ellipse trim probe refusal="
         << static_cast<int>(trimProbe.refusal) << " roots="
         << trimProbe.rootCount << " fragments=" << trimProbe.fragments.size());
    REQUIRE(trimProbe.refusal == LC_OffsetCacheTrim::Refusal::None);

    const auto geometryBefore =
        RS_Spline::geometryFingerprint(native->getData());
    f.action->click(ellipseFirst ? nativePick : cutterPick);
    REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
    RS_Entity *expectedLimit =
        ellipseFirst ? static_cast<RS_Entity *>(native) : cutter;
    CHECK(f.action->retainedLimit() == expectedLimit);
    const auto undoEpoch = f.graphic.undoStateEpoch();
    f.action->hover(ellipseFirst ? cutterPick : nativePick);
    f.action->waitForTrim();
    REQUIRE_FALSE(f.action->m_preview->isEmpty());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(f.graphic.undoStateEpoch() == undoEpoch);
    f.action->click(ellipseFirst ? cutterPick : nativePick);
    INFO(f.context.messages.join('\n').toStdString());
    REQUIRE(native->isDeleted());
    REQUIRE(cutter->isDeleted());
    CHECK(native->hasEditableDefinition());
    CHECK_FALSE(native->sourceDefinition());
    std::vector<RS_Entity *> fragments;
    for (auto *entity : live(f.graphic)) {
      if (entity == source)
        continue;
      CHECK(entity->rtti() != RS2::EntityOffsetCurve);
      fragments.push_back(entity);
    }
    REQUIRE(std::any_of(fragments.begin(), fragments.end(),
                        [](const RS_Entity *entity) {
                          return entity->rtti() == RS2::EntitySpline;
                        }));

    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const std::array<RS2::FormatType, 5> formats{
        {RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDWG,
         RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
    const double geometryTolerance = largestFrame ? .02 : 1e-3;
    const auto sameRoundTripGeometry = [geometryTolerance](
                                           const RS_Entity &expected,
                                           const RS_Entity &actual) {
      if (expected.rtti() != actual.rtti())
        return false;
      if (const auto *a = dynamic_cast<const RS_Spline *>(&expected)) {
        const auto *b = dynamic_cast<const RS_Spline *>(&actual);
        if (!b)
          return false;
        const auto &x = a->getData();
        const auto &y = b->getData();
        if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
            x.m_periodicFlag != y.m_periodicFlag ||
            x.controlPoints.size() != y.controlPoints.size() ||
            x.knotslist.size() != y.knotslist.size() ||
            x.weights.size() != y.weights.size())
          return false;
        for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
          if (x.controlPoints[i].distanceTo(y.controlPoints[i]) >
              geometryTolerance)
            return false;
        for (std::size_t i = 0; i < x.knotslist.size(); ++i)
          if (std::abs(x.knotslist[i] - y.knotslist[i]) > 1e-12)
            return false;
        for (std::size_t i = 0; i < x.weights.size(); ++i)
          if (std::abs(x.weights[i] - y.weights[i]) > 1e-12)
            return false;
        return true;
      }
      if (const auto *a = dynamic_cast<const RS_Ellipse *>(&expected)) {
        const auto *b = dynamic_cast<const RS_Ellipse *>(&actual);
        if (!b)
          return false;
        const auto &x = a->getData();
        const auto &y = b->getData();
        if (x.isArc || y.isArc) {
          if (!x.isArc || !y.isArc)
            return false;
          const bool sameEnds = a->getStartpoint().distanceTo(
                                    b->getStartpoint()) <= geometryTolerance &&
                                a->getEndpoint().distanceTo(b->getEndpoint()) <=
                                    geometryTolerance;
          const bool reversedEnds =
              a->getStartpoint().distanceTo(b->getEndpoint()) <=
                  geometryTolerance &&
              a->getEndpoint().distanceTo(b->getStartpoint()) <=
                  geometryTolerance;
          return x.center.distanceTo(y.center) <= geometryTolerance &&
                 x.majorP.distanceTo(y.majorP) <= geometryTolerance &&
                 std::abs(x.ratio - y.ratio) <= 1e-12 &&
                 std::abs(a->getLength() - b->getLength()) <=
                     geometryTolerance &&
                 a->getMiddlePoint().distanceTo(b->getMiddlePoint()) <=
                     geometryTolerance &&
                 (sameEnds || reversedEnds);
        }
        return x.center.distanceTo(y.center) <= geometryTolerance &&
               x.majorP.distanceTo(y.majorP) <= geometryTolerance &&
               std::abs(x.ratio - y.ratio) <= 1e-12 &&
               std::abs(x.angle1 - y.angle1) <= 1e-12 &&
               std::abs(x.angle2 - y.angle2) <= 1e-12 && x.isArc == y.isArc &&
               x.reversed == y.reversed;
      }
      if (const auto *a = dynamic_cast<const RS_Line *>(&expected)) {
        const auto *b = dynamic_cast<const RS_Line *>(&actual);
        if (!b)
          return false;
        const auto &x = a->getData();
        const auto &y = b->getData();
        const bool same =
            x.startpoint.distanceTo(y.startpoint) <= geometryTolerance &&
            x.endpoint.distanceTo(y.endpoint) <= geometryTolerance;
        const bool reversed =
            x.startpoint.distanceTo(y.endpoint) <= geometryTolerance &&
            x.endpoint.distanceTo(y.startpoint) <= geometryTolerance;
        return same || reversed;
      }
      return trimGeometry(expected) == trimGeometry(actual);
    };
    for (std::size_t i = 0; i < formats.size(); ++i) {
      const bool dwg =
          formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
      const auto file = std::filesystem::path(
          directory
              .filePath(QStringLiteral("high-origin-ellipse-trim-%1-%2")
                            .arg(towardCentre ? 1 : 0)
                            .arg(ellipseFirst ? 1 : 0)
                            .arg(i) +
                        (dwg ? ".dwg" : ".dxf"))
              .toStdString());
      REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
      RS_Graphic reopened;
      REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
      const auto reopenedEntities = live(reopened);
      CHECK(std::none_of(reopenedEntities.begin(), reopenedEntities.end(),
                         [](const RS_Entity *entity) {
                           return entity->rtti() == RS2::EntityOffsetCurve;
                         }));
      const auto expectedEntities = live(f.graphic);
      REQUIRE(reopenedEntities.size() == expectedEntities.size());
      std::vector<bool> matched(reopenedEntities.size(), false);
      for (const auto *expected : expectedEntities) {
        bool found = false;
        for (std::size_t j = 0; j < reopenedEntities.size(); ++j) {
          if (matched[j] ||
              !sameRoundTripGeometry(*expected, *reopenedEntities[j]))
            continue;
          matched[j] = true;
          found = true;
          break;
        }
        CAPTURE(formats[i], expected->rtti());
        CHECK(found);
      }
    }

    REQUIRE(f.graphic.undo());
    CHECK_FALSE(native->isDeleted());
    CHECK_FALSE(cutter->isDeleted());
    CHECK(RS_Spline::geometryFingerprint(native->getData()) == geometryBefore);
    REQUIRE(f.graphic.redo());
    CHECK(native->isDeleted());
    CHECK(cutter->isDeleted());
    for (const auto *fragment : fragments)
      CHECK_FALSE(fragment->isDeleted());
}

TEST_CASE("T Trim Two action trims worker-created typed spline and spline-points sources in both pick orders",
          "[gui][lc-offsetcurve][trim-action][typed-source][spline][fit-points][trim-two][offset-trim-profile-spline]") {
    const bool pinProfile = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_TYPED_SPLINE_PROFILE");
    const int requestedProfile =
        qEnvironmentVariableIntValue("LC_OFFSET_TRIM_TYPED_SPLINE_PROFILE");
    REQUIRE_FALSE((pinProfile && (requestedProfile < 0 || requestedProfile > 42)));
    for (unsigned profile = 0; profile <= 42; ++profile)
    for (const bool nativeFirst : {false, true}) {
        if (pinProfile && profile != static_cast<unsigned>(requestedProfile)) continue;
        const bool fitPoints = profile >= 5;
        const bool splinePointsSource = profile == 2 || fitPoints;
        CAPTURE(profile, fitPoints, splinePointsSource, nativeFirst);
        Drawing<true> f;
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
        const double sourceOffset = profile == 25 ? 0.1 : profile == 26 ? 0.5 : 0.15;
        auto initial = LC_OffsetCurve::create(seed, sourceOffset, false);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);

        RS_Entity* source = nullptr;
        const auto kind = splinePointsSource ? LC_OffsetSourceGeometry::Kind::SplinePoints :
                                               LC_OffsetSourceGeometry::Kind::Spline;
        if (splinePointsSource) {
            LC_SplinePointsData data{false, false};
            if (fitPoints) {
                data.closed = profile >= 8 && profile <= 34;
                data.splinePoints = profile == 20 || profile == 21
                    ? std::vector<RS_Vector>{{0, 0}, {10, 0}, {10.001, 0}, {13, 8}, {4, 13}, {-3, 8}}
                    : profile >= 22 && profile <= 24
                    ? std::vector<RS_Vector>{}
                    : profile == 15 || profile == 16 || profile == 17 || profile == 18 || profile == 19
                    ? std::vector<RS_Vector>{}
                    : profile == 14
                    ? std::vector<RS_Vector>{}
                    : profile == 13
                    ? std::vector<RS_Vector>{{-4, 0}, {-2.5, 2.4}, {-0.5, 3.1},
                                             {2.2, 2.7}, {3.8, 0.6}, {1.8, -2.7},
                                             {-2.3, -2.1}}
                    : profile == 12
                    ? std::vector<RS_Vector>{{-4, 0}, {-1, 3.2}, {2.8, 2.1},
                                             {3.6, -1.8}, {-1.7, -3}}
                    : profile == 11
                    ? std::vector<RS_Vector>{{-4, 0}, {0, 3}, {4, 0}, {0, -3}}
                    : profile == 36
                        ? std::vector<RS_Vector>{{-4, 0}, {-2, 2.2}, {0, 3.1},
                                                 {2, 2.2}, {4, 0}}
                    : profile == 37 || profile == 40
                        ? std::vector<RS_Vector>{{-4, 0}, {-3, 1.5}, {-2, 2.5},
                                                 {-1, 3.1}, {0, 3.3}, {1, 3.1},
                                                 {2, 2.5}, {4, 0}}
                    : profile == 38
                        ? std::vector<RS_Vector>{{0, 0}, {1, 4}, {3, 5},
                                                 {6, 2}, {8, 0}}
                    : profile == 39
                        ? std::vector<RS_Vector>{{-4, 0}, {-2, 2.2}, {0, 3.1},
                                                 {2, 2.2}, {4, 0}}
                    : profile == 10
                    ? std::vector<RS_Vector>{{-5, 0}, {-4, 3}, {-1, 5}, {3, 4},
                                             {5, 0}, {3, -4}, {-1, -5}, {-4, -3}}
                    : profile >= 8
                        ? std::vector<RS_Vector>{{-4, 0}, {-2, 3}, {2, 3},
                                                 {4, 0}, {2, -3}, {-2, -3}}
                    : profile == 6
                    ? std::vector<RS_Vector>{{-4, 0}, {-1, 2}, {2, 3}, {4, 0}}
                    : profile == 7
                        ? std::vector<RS_Vector>{{-4, 0}, {-2, 1.5}, {0, 2.2},
                                                 {2, 1.4}, {4, 0}}
                        : std::vector<RS_Vector>{{-4, 0}, {0, 3}, {4, 0}};
                if (profile == 25 || profile == 26)
                    data.splinePoints = {{-4.0, -2.0}, {4.0, -2.0}, {0.0, 5.0}};
                if (profile == 27) {
                    data.splinePoints.clear();
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 11; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 11.0;
                        const double radius = 4.0 + 0.3 * std::cos(3.0 * angle) +
                                              0.1 * std::sin(2.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.85 * radius * std::sin(angle));
                    }
                }
                if (profile == 28) {
                    data.splinePoints.clear();
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 13; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 13.0;
                        const double radius = 4.2 + 0.25 * std::cos(4.0 * angle) -
                                              0.12 * std::sin(3.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.9 * radius * std::sin(angle));
                    }
                }
                if (profile == 29) {
                    data.splinePoints.clear();
                    data.fitTolerance = 3e-4;
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 14; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 14.0;
                        const double radius = 4.1 + 0.22 * std::cos(5.0 * angle) +
                                              0.09 * std::sin(3.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.88 * radius * std::sin(angle));
                    }
                }
                if (profile == 30) {
                    data.splinePoints.clear();
                    data.fitTolerance = 1e-4;
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 15; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 15.0;
                        const double radius = 4.3 + 0.18 * std::cos(5.0 * angle) +
                                              0.14 * std::sin(3.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.9 * radius * std::sin(angle));
                    }
                }
                if (profile == 31) {
                    data.splinePoints.clear();
                    data.fitTolerance = 1e-4;
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 32; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 32.0;
                        const double radius = 5.0 + 0.15 * std::cos(5.0 * angle) +
                                              0.06 * std::sin(7.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.92 * radius * std::sin(angle));
                    }
                }
                if (profile == 32) {
                    data.splinePoints.clear();
                    data.fitTolerance = 1e-4;
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 64; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 64.0;
                        const double radius = 5.5 + 0.12 * std::cos(7.0 * angle) +
                                              0.05 * std::sin(13.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.94 * radius * std::sin(angle));
                    }
                }
                if (profile == 33) {
                    data.splinePoints.clear();
                    data.fitTolerance = 1e-4;
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 128; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 128.0;
                        const double radius = 6.0 + 0.1 * std::cos(5.0 * angle) +
                                              0.04 * std::sin(9.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.96 * radius * std::sin(angle));
                    }
                }
                if (profile == 34) {
                    data.splinePoints.clear();
                    data.fitTolerance = 1e-4;
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 256; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 256.0;
                        const double radius = 6.5 + 0.08 * std::cos(7.0 * angle) +
                                              0.03 * std::sin(13.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.97 * radius * std::sin(angle));
                    }
                }
                if (profile == 35) {
                    data.closed = false;
                    data.splinePoints.clear();
                    data.fitTolerance = 1e-4;
                    for (unsigned i = 0; i < 256; ++i) {
                        const double t = static_cast<double>(i) / 255.0;
                        const double x = -8.0 + 16.0 * t;
                        const double y = 1.8 * std::sin(0.42 * x) +
                                         0.24 * std::sin(1.1 * x) + 0.04 * x;
                        data.splinePoints.emplace_back(x, y);
                    }
                }
                if (profile == 41) {
                    data.splinePoints.clear();
                    constexpr double pi = 3.14159265358979323846;
                    for (unsigned i = 0; i < 12; ++i) {
                        const double t = static_cast<double>(i) / 11.0;
                        const double x = -5.0 + 10.0 * t;
                        const double y = 1.8 * std::sin(0.6 * pi * t) +
                                         0.3 * std::sin(1.8 * pi * t);
                        data.splinePoints.emplace_back(x, y);
                    }
                }
                if (profile == 42) {
                    data.splinePoints.clear();
                    constexpr double pi = 3.14159265358979323846;
                    constexpr double angle = 0.47;
                    constexpr double scale = 1.5;
                    const double cosine = std::cos(angle);
                    const double sine = std::sin(angle);
                    for (unsigned i = 0; i < 16; ++i) {
                        const double t = static_cast<double>(i) / 15.0;
                        const double x = -5.0 + 10.0 * t;
                        const double y = 1.4 * std::sin(pi * t) +
                                         0.22 * std::sin(3.0 * pi * t);
                        data.splinePoints.emplace_back(
                            35.0 + scale * (x * cosine - y * sine),
                            -21.0 + scale * (x * sine + y * cosine));
                    }
                    std::reverse(data.splinePoints.begin(), data.splinePoints.end());
                }
                if (profile == 14) {
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 9; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 9.0;
                        const double radius = 3.2 + 0.4 * std::cos(2.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.8 * radius * std::sin(angle));
                    }
                }
                if (profile == 15) {
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 10; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 10.0;
                        const double radius = 3.0 + 0.35 * std::cos(3.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.75 * radius * std::sin(angle));
                    }
                }
                if (profile == 16 || profile == 17 || profile == 18 || profile == 19) {
                    constexpr double twoPi = 6.2831853071795864769;
                    for (unsigned i = 0; i < 12; ++i) {
                        const double angle = twoPi * static_cast<double>(i) / 12.0;
                        const double radius = 3.4 + 0.05 * std::cos(3.0 * angle) +
                                              0.02 * std::sin(5.0 * angle);
                        data.splinePoints.emplace_back(radius * std::cos(angle),
                                                       0.9 * radius * std::sin(angle));
                    }
                    if (profile == 18) data.splinePoints.push_back(data.splinePoints.front());
                    if (profile == 19)
                        data.splinePoints.insert(data.splinePoints.begin() + 6, data.splinePoints[5]);
                }
                if (profile == 9 || profile == 15 || profile == 17) {
                    const double angle = profile == 9 ? 0.47 : profile == 15 ? 0.29 : 0.63;
                    const double scale = profile == 9 ? 2.0 : profile == 15 ? 1.5 : 2.25;
                    const double originX = profile == 9 ? 18.0 : profile == 15 ? -12.0 : 35.0;
                    const double originY = profile == 9 ? -11.0 : profile == 15 ? 8.0 : -21.0;
                    const double cosine = std::cos(angle);
                    const double sine = std::sin(angle);
                    for (RS_Vector& point : data.splinePoints) {
                        const double x = point.x;
                        const double y = point.y;
                        point = {originX + scale * (x * cosine - y * sine),
                                 originY + scale * (x * sine + y * cosine)};
                    }
                }
                if (profile == 21) {
                    const double angle = 0.63;
                    constexpr double scale = 2.25;
                    const double cosine = std::cos(angle);
                    const double sine = std::sin(angle);
                    for (RS_Vector& point : data.splinePoints) {
                        const double x = point.x;
                        const double y = point.y;
                        point = {35.0 + scale * (x * cosine - y * sine),
                                 -21.0 + scale * (x * sine + y * cosine)};
                    }
                }
                if (profile >= 22 && profile <= 24) {
                    constexpr double starPi = 3.14159265358979323846;
                    for (const std::size_t vertex : {0U, 2U, 4U, 1U, 3U}) {
                        const double angle = -starPi / 2.0 +
                            2.0 * starPi * static_cast<double>(vertex) / 5.0;
                        data.splinePoints.emplace_back(8.0 * std::cos(angle),
                                                       8.0 * std::sin(angle));
                    }
                    if (profile == 23) {
                        const RS_Vector repeatedStarPoint = data.splinePoints[1];
                        data.splinePoints.insert(data.splinePoints.begin() + 2,
                                                 repeatedStarPoint);
                    }
                    if (profile == 24) {
                        for (RS_Vector& point : data.splinePoints) {
                            const double reflectedY = -point.y;
                            point = {1.0e6 + 1.25 * (point.x * std::cos(0.73) -
                                                      reflectedY * std::sin(0.73)),
                                     -2.0e6 + 1.25 * (point.x * std::sin(0.73) +
                                                      reflectedY * std::cos(0.73))};
                        }
                        std::reverse(data.splinePoints.begin(), data.splinePoints.end());
                    }
                    data.fitTolerance = 1e-8;
                }
                if (profile == 26) {
                    for (RS_Vector& point : data.splinePoints) {
                        const double reflectedY = -point.y;
                        point = {35.0 + 1.5 * (point.x * std::cos(0.63) -
                                                reflectedY * std::sin(0.63)),
                                 -21.0 + 1.5 * (point.x * std::sin(0.63) +
                                                reflectedY * std::cos(0.63))};
                    }
                    std::reverse(data.splinePoints.begin(), data.splinePoints.end());
                }
                if (profile == 10) data.fitTolerance = 1e-4;
                if (profile == 15 || profile == 17 || profile == 18 || profile == 19)
                    data.fitTolerance = 2e-4;
                if (profile == 7) data.fitTolerance = 1e-3;
                if (profile == 38) data.fitTolerance = 1e-8;
            } else {
                data.useControlPoints = true;
                data.controlPoints = {{-4, 0}, {0, 3}, {4, 0}};
            }
            source = new LC_SplinePoints(&f.graphic, data);
            if (profile == 6 || profile == 36 || profile == 37 || profile == 38 ||
                profile == 39 || profile == 40 || profile == 41 || profile == 42) {
                auto* fitted = dynamic_cast<LC_SplinePoints*>(source);
                REQUIRE(fitted);
                CHECK(fitted->getData().splinePoints.size() ==
                      (profile == 6 ? 4u : (profile == 37 || profile == 40) ? 8u :
                       profile == 41 ? 12u : profile == 42 ? 16u : 5u));
                LC_CurveJet startJet;
                LC_CurveJet endJet;
                REQUIRE(fitted->tryEvaluateJet(0.0, LC_CurveEvaluationSide::Right, startJet));
                REQUIRE(fitted->tryEvaluateJet(static_cast<double>(fitted->getSegmentCount()),
                    LC_CurveEvaluationSide::Left, endJet));
                LC_SplinePointsData fittedData = fitted->getData();
                fittedData.fitTangentsConstrained = true;
                fittedData.fitStartTangent =
                    profile == 39 || profile == 40 || profile == 41 || profile == 42
                    ? RS_Vector{0.0, 0.0, 0.0} : startJet.first;
                fittedData.fitEndTangent = profile == 38
                    ? RS_Vector{0.0, 0.0, 0.0} : endJet.first;
                auto constrained = std::make_unique<LC_SplinePoints>(
                    &f.graphic, std::move(fittedData));
                REQUIRE(constrained->fitTangentsMatchCurve());
                delete source;
                source = constrained.release();
            }
        } else if (profile == 4) {
            RS_Spline closed(nullptr, RS_SplineData{3, false});
            const std::array<RS_Vector, 8> controlPoints{{
                {-4, 0}, {-3, 3}, {0, 4}, {3, 3},
                {4, 0}, {3, -3}, {0, -4}, {-3, -3}}};
            const std::array<double, 8> weights{{1, .8, 1.1, .9, 1.2, .85, 1.05, .95}};
            for (std::size_t i = 0; i < controlPoints.size(); ++i)
                closed.addControlPoint(controlPoints[i], weights[i]);
            closed.setClosed(true);
            RS_SplineData data = closed.getData();
            source = new RS_Spline(&f.graphic, data);
        } else {
            RS_SplineData data{profile == 1 ? 3 : 2, false};
            if (profile == 1) {
                data.controlPoints = {{-5, 0}, {-3, 3}, {-1, 2}, {2, 4}, {5, 0}};
                data.knotslist = {0, 0, 0, 0, .45, 1, 1, 1, 1};
                data.weights = {1, .8, 1.2, .9, 1};
            } else if (profile == 3) {
                data = RS_SplineData{3, false};
                data.controlPoints = {{-5, 0}, {-4, 2}, {-2, 3}, {1, 3}, {3, 2}, {5, 0}};
                data.knotslist = {0, 0, 0, 0, .45, .45, 1, 1, 1, 1};
                data.weights = {1, .8, 1.2, .9, 1.1, 1};
            } else {
                data.controlPoints = {{-4, 0}, {0, 3}, {4, 0}};
                data.knotslist = {0, 0, 0, 1, 1, 1};
                data.weights = {1, .8, 1};
            }
            source = new RS_Spline(&f.graphic, data);
        }
        f.graphic.addEntity(source);
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(kind);
        update.use(source);
        lc::test::awaitUpdate(update);
        QStringList updateOutcomes;
        for (const auto& outcome : update.lastReport().outcomes)
            updateOutcomes << QStringLiteral("target=%1 refusal=%2 exactWorkerWorkKnown=%3")
                .arg(qulonglong(outcome.targetId)).arg(outcome.refusal)
                .arg(outcome.exactWorkerWorkKnown ? QStringLiteral("true") : QStringLiteral("false"));
        INFO("Update source report: updated=" << update.lastReport().updated
             << " unchanged=" << update.lastReport().unchanged
             << " refused=" << update.lastReport().refused
             << " sourceRefusal=" << update.lastReport().sourceRefusal.toStdString()
             << " outcomes=" << updateOutcomes.join(QStringLiteral("; ")).toStdString());
        REQUIRE(update.lastReport().updated == 1);
        REQUIRE(previous->isDeleted());
        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->hasGeneralizedSourceDefinition());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == kind);

        double first = 0, last = 0;
        REQUIRE(native->getParameterDomain(first, last));
        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= 2);
        const double step = std::max(1e-7, (last - first) * 1e-5);
        double parameter = breaks.front() + (breaks[1] - breaks.front()) * .43;
        auto tangentAt = [&](const double t) {
            const RS_Vector before = native->getPointAt(t - step);
            const RS_Vector after = native->getPointAt(t + step);
            RS_Vector tangent{after.x - before.x, after.y - before.y};
            if (tangent.magnitude() > RS_TOLERANCE) tangent /= tangent.magnitude();
            return tangent;
        };
        RS_Vector tangent = tangentAt(parameter);
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        RS_Vector intersection = native->getPointAt(parameter);
        RS_Vector cutterDirection{-tangent.y, tangent.x};
        REQUIRE(cutterDirection.magnitude() > RS_TOLERANCE);
        cutterDirection /= cutterDirection.magnitude();
        cutterDirection += tangent;
        REQUIRE(cutterDirection.magnitude() > RS_TOLERANCE);
        cutterDirection = cutterDirection / cutterDirection.magnitude();
        cutterDirection *= 16.0;
        RS_Vector nativePick = native->getPointAt(breaks.front() + (breaks[1] - breaks.front()) * .9);
        if (profile == 16 || profile == 18 || profile == 19 || profile == 20 || profile == 21 || profile >= 22) {
            bool foundCertifiedCut = false;
            int lastRefusal = -1;
            RS_LineData lastCutterData;
            RS_Vector lastPick;
            for (std::size_t interval = 0; interval + 1 < breaks.size() && !foundCertifiedCut; ++interval) {
                for (const double contactFraction : {.1, .2, .3, .4, .5, .6, .7, .8, .9}) {
                    parameter = breaks[interval] +
                        (breaks[interval + 1] - breaks[interval]) * contactFraction;
                    tangent = tangentAt(parameter);
                    if (tangent.magnitude() <= RS_TOLERANCE) continue;
                    intersection = native->getPointAt(parameter);
                    for (const double tangentSkew : {-1.0, 0.0, 1.0}) {
                        RS_Vector direction{-tangent.y, tangent.x};
                        direction += tangent * tangentSkew;
                        if (direction.magnitude() <= RS_TOLERANCE) continue;
                        direction = direction / direction.magnitude() * 16.0;
                        cutterDirection = direction;
                        RS_Line probeCutter(nullptr,
                            RS_LineData{intersection - direction, intersection + direction});
                        const RS_Vector pick = native->getPointAt(
                            breaks[interval] + (breaks[interval + 1] - breaks[interval]) * .95);
                        lastCutterData = probeCutter.getData();
                        lastPick = pick;
                        const auto probe = LC_OffsetCacheTrim::prepare(native->getData(), probeCutter, {pick});
                        lastRefusal = static_cast<int>(probe.refusal);
                        if (probe.refusal != LC_OffsetCacheTrim::Refusal::None) continue;
                        nativePick = pick;
                        foundCertifiedCut = true;
                        break;
                    }
                    if (foundCertifiedCut) break;
                }
            }
            CAPTURE(lastRefusal);
            if (profile >= 22 && !foundCertifiedCut && profile != 40 && profile != 41 &&
                profile != 42) {
                CHECK(lastRefusal == static_cast<int>(LC_OffsetCacheTrim::Refusal::AmbiguousRoots));
                nativePick = lastPick;
                auto* cutter = new RS_Line(&f.graphic, lastCutterData);
                f.graphic.addEntity(cutter);
                const RS_Vector cutterPick = intersection + cutterDirection * .75;
                const auto undoEpoch = f.graphic.undoStateEpoch();
                f.action->click(nativeFirst ? nativePick : cutterPick);
                REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
                f.action->hover(nativeFirst ? cutterPick : nativePick);
                CHECK(f.action->m_preview->isEmpty());
                CHECK_FALSE(native->isDeleted());
                CHECK_FALSE(cutter->isDeleted());
                f.action->click(nativeFirst ? cutterPick : nativePick);
                CHECK_FALSE(native->isDeleted());
                CHECK_FALSE(cutter->isDeleted());
                CHECK(f.graphic.undoStateEpoch() == undoEpoch);
                CHECK(native->hasGeneralizedSourceDefinition());
                CHECK(native->sourceDefinition()->source.kind() == kind);
                continue;
            }
            REQUIRE(foundCertifiedCut);
        }
        auto* cutter = new RS_Line(&f.graphic,
            RS_LineData{intersection - cutterDirection, intersection + cutterDirection});
        f.graphic.addEntity(cutter);

        const RS_Vector cutterPick = intersection + cutterDirection * .75;
        f.action->click(nativeFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        const auto previewUndoEpoch = f.graphic.undoStateEpoch();
        f.action->hover(nativeFirst ? cutterPick : nativePick);
        CHECK_FALSE(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);

        f.action->click(nativeFirst ? cutterPick : nativePick);
        INFO(f.context.messages.join('\n').toStdString());
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        for (auto* entity : live(f.graphic)) {
            if (entity == source) continue;
            REQUIRE(entity->rtti() != RS2::EntityOffsetCurve);
            fragments.push_back(entity);
        }
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntitySpline;
        }));
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntityLine;
        }));
        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
            RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        const auto close = [](double a, double b) {
            return std::abs(a - b) <= 2e-10 * std::max({1.0, std::abs(a), std::abs(b)});
        };
        const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
            return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
        };
        const auto sameSpline = [&](const RS_SplineData& a, const RS_SplineData& b) {
            if (a.degree != b.degree || a.m_closedFlag != b.m_closedFlag ||
                a.m_periodicFlag != b.m_periodicFlag || a.controlPoints.size() != b.controlPoints.size() ||
                a.knotslist.size() != b.knotslist.size() || a.weights.size() != b.weights.size()) return false;
            for (std::size_t i = 0; i < a.controlPoints.size(); ++i)
                if (!closeVector(a.controlPoints[i], b.controlPoints[i])) return false;
            for (std::size_t i = 0; i < a.knotslist.size(); ++i)
                if (!close(a.knotslist[i], b.knotslist[i])) return false;
            for (std::size_t i = 0; i < a.weights.size(); ++i)
                if (!close(a.weights[i], b.weights[i])) return false;
            return true;
        };
        bool controlNetFallback = false;
        const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
            if (const auto* a = dynamic_cast<const LC_SplinePoints*>(&expected)) {
                if (const auto* b = dynamic_cast<const LC_SplinePoints*>(&actual)) {
                    const auto& x = a->getData();
                    const auto& y = b->getData();
                    if (x.closed != y.closed) return false;
                    if (controlNetFallback) {
                        if (y.fitTangentsConstrained || !y.useControlPoints || y.cut)
                            return false;
                        const auto sourceControls = a->getControlPoints();
                        const auto actualControls = b->getControlPoints();
                        if (sourceControls.size() != actualControls.size()) return false;
                        for (std::size_t i = 0; i < sourceControls.size(); ++i)
                            if (!closeVector(sourceControls[i], actualControls[i])) return false;
                        return true;
                    }
                    if (x.closed && !x.cut && !x.useControlPoints && y.cut) {
                        const double sourceEnd = static_cast<double>(a->getSegmentCount());
                        const double actualEnd = static_cast<double>(b->getSegmentCount());
                        if (!(sourceEnd > 0.0) || !(actualEnd > 0.0)) return false;
                        for (unsigned sample = 0; sample <= 128; ++sample) {
                            const double fraction = static_cast<double>(sample) / 128.0;
                            LC_CurveJet sourceJet;
                            LC_CurveJet actualJet;
                            const auto side = sample == 128
                                ? LC_CurveEvaluationSide::Left
                                : LC_CurveEvaluationSide::Right;
                            if (!a->tryEvaluateJet(sourceEnd * fraction, side, sourceJet) ||
                                !b->tryEvaluateJet(actualEnd * fraction, side, actualJet))
                                return false;
                            const double scale = std::max({1.0, std::abs(sourceJet.point.x),
                                std::abs(sourceJet.point.y), std::abs(actualJet.point.x),
                                std::abs(actualJet.point.y)});
                            if (sourceJet.point.distanceTo(actualJet.point) > 2e-8 * scale)
                                return false;
                        }
                        return true;
                    }
                    if (x.cut != y.cut) return false;
                    if (x.fitTangentsConstrained &&
                        (!y.fitTangentsConstrained ||
                         !closeVector(x.fitStartTangent, y.fitStartTangent) ||
                         !closeVector(x.fitEndTangent, y.fitEndTangent))) return false;
                    if (x.useControlPoints) {
                        if (x.controlPoints.size() != y.controlPoints.size()) return false;
                        for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                            if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
                    } else {
                        if (x.splinePoints.size() != y.splinePoints.size()) return false;
                        for (std::size_t i = 0; i < x.splinePoints.size(); ++i)
                            if (!closeVector(x.splinePoints[i], y.splinePoints[i])) return false;
                        if (!close(x.fitTolerance, y.fitTolerance)) return false;
                    }
                    return true;
                }
                const auto* b = dynamic_cast<const RS_Spline*>(&actual);
                if (!b) return false;
                const auto& sourceData = a->getData();
                const auto& loadedData = b->getData();
                if (controlNetFallback) {
                    if (loadedData.fitTangentsConstrained || loadedData.degree != 2)
                        return false;
                    const auto sourceControls = a->getControlPoints();
                    if (sourceControls.size() != loadedData.controlPoints.size()) return false;
                    for (std::size_t i = 0; i < sourceControls.size(); ++i)
                        if (!closeVector(sourceControls[i], loadedData.controlPoints[i]))
                            return false;
                    return true;
                }
                if (sourceData.fitTangentsConstrained &&
                    (!loadedData.fitTangentsConstrained ||
                     !closeVector(sourceData.fitStartTangent, loadedData.fitStartTangent) ||
                     !closeVector(sourceData.fitEndTangent, loadedData.fitEndTangent)))
                    return false;
                if (!sourceData.useControlPoints &&
                    !close(sourceData.fitTolerance, loadedData.fitTolerance)) return false;
                if (profile < 6) {
                    RS_SplineData data{2, false};
                    data.controlPoints = a->getControlPoints();
                    const auto n = data.controlPoints.size();
                    if (n < 3) return false;
                    data.knotslist.insert(data.knotslist.end(), 3, 0.0);
                    for (std::size_t i = 3; i < n; ++i)
                        data.knotslist.push_back(double(i - 2) / double(n - 2));
                    data.knotslist.insert(data.knotslist.end(), 3, 1.0);
                    return sameSpline(data, loadedData);
                }
                double loadedStart = 0.0, loadedEnd = 0.0;
                if (!b->getParameterDomain(loadedStart, loadedEnd) ||
                    !(loadedEnd > loadedStart)) return false;
                const double sourceEnd = static_cast<double>(a->getSegmentCount());
                if (!(sourceEnd > 0.0)) return false;
                for (unsigned sample = 0; sample <= 128; ++sample) {
                    const double fraction = static_cast<double>(sample) / 128.0;
                    const double sourceParameter = sourceEnd * fraction;
                    const double loadedParameter = loadedStart +
                        (loadedEnd - loadedStart) * fraction;
                    LC_CurveJet sourceJet;
                    LC_CurveJet loadedJet;
                    if (!a->tryEvaluateJet(sourceParameter,
                            sample == 128 ? LC_CurveEvaluationSide::Left
                                          : LC_CurveEvaluationSide::Right,
                            sourceJet) ||
                        !b->tryEvaluateJet(loadedParameter,
                            sample == 128 ? LC_CurveEvaluationSide::Left
                                          : LC_CurveEvaluationSide::Right,
                            loadedJet)) return false;
                    const auto& sourcePoint = sourceJet.point;
                    const auto& loadedPoint = loadedJet.point;
                    const double scale = std::max({1.0, std::abs(sourcePoint.x),
                        std::abs(sourcePoint.y), std::abs(loadedPoint.x),
                        std::abs(loadedPoint.y)});
                    if (sourcePoint.distanceTo(loadedPoint) > 2e-8 * scale) return false;
                }
                return true;
            }
            if (expected.rtti() != actual.rtti()) return false;
            if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Spline*>(&actual);
                return b && sameSpline(a->getData(), b->getData());
            }
            if (const auto* a = dynamic_cast<const RS_Line*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Line*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                return (closeVector(x.startpoint, y.startpoint) && closeVector(x.endpoint, y.endpoint)) ||
                    (closeVector(x.startpoint, y.endpoint) && closeVector(x.endpoint, y.startpoint));
            }
            return false;
        };
        for (std::size_t i = 0; i < formats.size(); ++i) {
            const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
            const auto* sourcePoints = dynamic_cast<const LC_SplinePoints*>(source);
            controlNetFallback = sourcePoints &&
                (sourcePoints->getData().closed || sourcePoints->getData().cut ||
                 (dwg && sourcePoints->getData().fitTangentsConstrained));
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("typed-spline-trim-two-%1-%2").arg(profile).arg(i) +
                    (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                unsigned splines = 0, lines = 0;
                for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                    const QString entity = value.toObject().value("entity").toString();
                    splines += entity == QLatin1String("SPLINE");
                    lines += entity == QLatin1String("LINE");
                }
                CHECK(splines > 0);
                CHECK(lines > 0);
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
            const auto expectedEntities = live(f.graphic);
            const auto reopenedEntities = live(reopened);
            REQUIRE(reopenedEntities.size() == expectedEntities.size());
            CHECK(std::none_of(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            std::vector<bool> consumed(reopenedEntities.size(), false);
            for (const auto* expected : expectedEntities) {
                CAPTURE(profile, fitPoints, nativeFirst, formats[i], expected->rtti());
                bool found = false;
                for (std::size_t j = 0; j < reopenedEntities.size(); ++j) {
                    if (consumed[j] || !sameGeometry(*expected, *reopenedEntities[j])) continue;
                    consumed[j] = true;
                    found = true;
                    break;
                }
                CHECK(found);
            }
            CAPTURE(profile, fitPoints, nativeFirst, formats[i]);
        }
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK_FALSE(source->isDeleted());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == kind);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}

TEST_CASE("T Trim Two action trims worker-created mixed-bulge and high-segment polyline sources in both pick orders",
          "[gui][lc-offsetcurve][trim-action][typed-source][polyline][trim-two][offset-trim-profile-polyline]") {
    const bool pinSegments = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_POLYLINE_SEGMENTS");
    const bool pinProfile = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_POLYLINE_PROFILE_KIND");
    const bool pinOrder = qEnvironmentVariableIsSet("LC_OFFSET_TRIM_POLYLINE_FIRST");
    const int requestedSegments =
        qEnvironmentVariableIntValue("LC_OFFSET_TRIM_POLYLINE_SEGMENTS");
    const int requestedProfile =
        qEnvironmentVariableIntValue("LC_OFFSET_TRIM_POLYLINE_PROFILE_KIND");
    const int requestedOrder =
        qEnvironmentVariableIntValue("LC_OFFSET_TRIM_POLYLINE_FIRST");
    for (const unsigned segmentCount : {0u, 256u})
    for (const unsigned profileKind : {0u, 1u, 2u, 3u})
    for (const double sourceBulge : {1.0, .5})
        for (const bool addThirdSpan : {false, true})
        for (const bool trimLineSpan : {false, true}) for (const bool polylineFirst : {false, true}) {
        if ((profileKind && !segmentCount) ||
            (segmentCount && (sourceBulge != 1.0 || addThirdSpan || trimLineSpan))) continue;
        if ((pinSegments && requestedSegments != int(segmentCount)) ||
            (pinProfile && requestedProfile != int(profileKind)) ||
            (pinOrder && requestedOrder != int(polylineFirst))) continue;
        CAPTURE(segmentCount, profileKind, sourceBulge, addThirdSpan, trimLineSpan, polylineFirst);
        Drawing<true> f;
        const qint64 requestedPreviewTimeout = qEnvironmentVariableIntValue("LIBRECAD_TEST_OFFSET_WORKER_TIMEOUT_MS");
        if (requestedPreviewTimeout > 0) {
            const qint64 previewDeadline = std::clamp<qint64>(requestedPreviewTimeout,
                LC_OffsetWorkerClient::Deadlines::preview, LC_OffsetWorkerClient::Deadlines::commit);
            LC_OffsetTrimWorkerTestAccess::previewDeadline(LC_ActionModifyTrimTestAccess::worker(*f.action),
                previewDeadline);
            LC_ActionModifyTrimTestAccess::previewDeadline(*f.action, previewDeadline);
        }
        RS_Ellipse seed(nullptr, RS_EllipseData{{0, 0}, {1, 0}, 1, 0, .1, false});
        auto initial = LC_OffsetCurve::create(seed, .15, false);
        REQUIRE(initial);
        auto* previous = initial.entity.release();
        f.graphic.addEntity(previous);
        auto* source = new RS_Polyline(&f.graphic);
        if (segmentCount) {
            for (unsigned i = 0; i <= segmentCount; ++i) {
                const double x = 0.1 * static_cast<double>(i);
                double y = 0.02 * x;
                if (profileKind == 1 && x > 6.4) y += 0.1 * (x - 6.4);
                if (profileKind == 2) y = 0.15 * std::sin(0.3 * x) + 0.02 * x;
                if (profileKind == 3) y = 0.001 * x * x;
                source->addVertex({x, y});
            }
        }
        else {
            source->addVertex({0, 0}, sourceBulge);
            source->addVertex({2, 0});
            source->addVertex({2, 2});
            if (addThirdSpan) source->addVertex({0, 2});
        }
        source->endPolyline();
        f.graphic.addEntity(source);
        const bool belowFiveOutputCap = sourceBulge == .5 && addThirdSpan && !trimLineSpan && !polylineFirst;
        if (belowFiveOutputCap) f.action->options.maxOutputEntities = 4;
        f.graphic.select(QList<RS_Entity*>{previous}, true);

        UpdateSourceProbe update(&f.context);
        update.init(0);
        update.setSourceKind(LC_OffsetSourceGeometry::Kind::Polyline);
        update.use(source);
        lc::test::awaitUpdate(update);
        REQUIRE(update.lastReport().updated == 1);
        REQUIRE(previous->isDeleted());
        LC_OffsetCurve* native = nullptr;
        for (auto* entity : live(f.graphic)) {
            if (entity->rtti() != RS2::EntityOffsetCurve) continue;
            REQUIRE(native == nullptr);
            native = dynamic_cast<LC_OffsetCurve*>(entity);
        }
        REQUIRE(native);
        REQUIRE(native->hasGeneralizedSourceDefinition());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Polyline);

        double first = 0, last = 0;
        REQUIRE(native->getParameterDomain(first, last));
        const auto breaks = native->getBreakParameters();
        REQUIRE(breaks.size() >= (trimLineSpan ? 3u : 2u));
        if (addThirdSpan) REQUIRE(breaks.size() >= 4);
        const std::size_t span = segmentCount ? (breaks.size() - 2) / 2 :
                                 trimLineSpan ? breaks.size() - 2 : 0;
        const double parameter = breaks[span] + (breaks[span + 1] - breaks[span]) * .43;
        const RS_Vector intersection = native->getPointAt(parameter);
        const double step = std::max(1e-7, (last - first) * 1e-5);
        const RS_Vector before = native->getPointAt(parameter - step);
        const RS_Vector after = native->getPointAt(parameter + step);
        RS_Vector tangent{after.x - before.x, after.y - before.y};
        REQUIRE(tangent.magnitude() > RS_TOLERANCE);
        tangent /= tangent.magnitude();
        RS_Vector cutterDirection{-tangent.y, tangent.x};
        REQUIRE(cutterDirection.magnitude() > RS_TOLERANCE);
        cutterDirection /= cutterDirection.magnitude();
        if (segmentCount == 256) cutterDirection = {0.0, 1.0};
        else {
            cutterDirection += tangent;
            REQUIRE(cutterDirection.magnitude() > RS_TOLERANCE);
            cutterDirection = cutterDirection / cutterDirection.magnitude();
        }
        cutterDirection *= 16.0;
        auto* cutter = new RS_Line(&f.graphic,
            RS_LineData{intersection - cutterDirection, intersection + cutterDirection});
        f.graphic.addEntity(cutter);
        const RS_Vector nativePick = segmentCount == 256 && profileKind == 2
            ? native->getPointAt(first + (last - first) * .9)
            : native->getPointAt(breaks[span] + (breaks[span + 1] - breaks[span]) * .9);
        const RS_Vector cutterPick = intersection + cutterDirection * .75;
        if (profileKind == 3) {
            const auto curveByLine = LC_OffsetCacheTrim::prepare(native->getData(), *cutter, {nativePick});
            RS_SplineData lineCache{1, false};
            lineCache.controlPoints = {cutter->getStartpoint(), cutter->getEndpoint()};
            lineCache.knotslist = {0, 0, 1, 1}; lineCache.weights = {1, 1};
            const auto lineByCurve = LC_OffsetCacheTrim::prepare(lineCache, *native, {cutterPick});
            CAPTURE(static_cast<int>(curveByLine.refusal), curveByLine.rootCount,
                    static_cast<int>(lineByCurve.refusal), lineByCurve.rootCount,
                    curveByLine.work.intersections.totalBoxPairs,
                    lineByCurve.work.intersections.totalBoxPairs,
                    lineByCurve.work.intersections.generatedLeaves);
            CHECK(curveByLine.refusal == LC_OffsetCacheTrim::Refusal::None);
            CHECK(curveByLine.rootCount == 1);
            CHECK(lineByCurve.refusal == LC_OffsetCacheTrim::Refusal::None);
            CHECK(lineByCurve.rootCount == 1);
        }
        f.action->click(polylineFirst ? nativePick : cutterPick);
        REQUIRE(f.action->getStatus() == CacheTrim<true>::ChooseTrimEntity);
        RS_Entity* expectedSecond = polylineFirst ? static_cast<RS_Entity*>(cutter) : native;
        CHECK(f.action->caughtAt(polylineFirst ? cutterPick : nativePick) == expectedSecond);
        const auto previewUndoEpoch = f.graphic.undoStateEpoch();
        f.action->hover(polylineFirst ? cutterPick : nativePick);
        if (((segmentCount == 256 && profileKind == 2) || segmentCount >= 512) &&
            f.action->m_preview->isEmpty()) {
            CHECK_FALSE(native->isDeleted());
            CHECK_FALSE(cutter->isDeleted());
            CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);
            continue;
        }
        if (belowFiveOutputCap) {
            CHECK(f.action->m_preview->isEmpty());
            CHECK_FALSE(native->isDeleted()); CHECK_FALSE(cutter->isDeleted());
            CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);
            const auto count = f.graphic.count();
            f.action->click(polylineFirst ? cutterPick : nativePick);
            CHECK_FALSE(native->isDeleted()); CHECK_FALSE(cutter->isDeleted());
            CHECK(f.graphic.count() == count);
            CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);
            REQUIRE_FALSE(f.context.messages.isEmpty());
            CHECK(f.context.messages.back().contains("nothing changed"));
            continue;
        }
        CHECK_FALSE(f.action->m_preview->isEmpty());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK(f.graphic.undoStateEpoch() == previewUndoEpoch);

        f.action->click(polylineFirst ? cutterPick : nativePick);
        REQUIRE(native->isDeleted());
        REQUIRE(cutter->isDeleted());
        std::vector<RS_Entity*> fragments;
        for (auto* entity : live(f.graphic)) {
            if (entity == source) continue;
            REQUIRE(entity->rtti() != RS2::EntityOffsetCurve);
            fragments.push_back(entity);
        }
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntitySpline;
        }));
        CHECK(std::any_of(fragments.begin(), fragments.end(), [](const RS_Entity* entity) {
            return entity->rtti() == RS2::EntityLine;
        }));
        QTemporaryDir directory;
        REQUIRE(directory.isValid());
        const std::array<RS2::FormatType, 5> formats{{RS2::FormatDXFRW14, RS2::FormatDXFRW2000,
            RS2::FormatDWG, RS2::FormatDXFRW2018, RS2::FormatDWG2018}};
#ifdef DWGSUPPORT
        QString libreDwgReader = qEnvironmentVariable("DWGREAD");
        if (libreDwgReader.isEmpty()) libreDwgReader = QStandardPaths::findExecutable("dwgread");
#endif
        const auto close = [](double a, double b) {
            return std::abs(a - b) <= 2e-10 * std::max({1.0, std::abs(a), std::abs(b)});
        };
        const auto closeVector = [&](const RS_Vector& a, const RS_Vector& b) {
            return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
        };
        const auto sameSegment = [&](const RS_Entity& expected, const RS_Entity& actual) {
            if (expected.rtti() != actual.rtti()) return false;
            if (const auto* a = dynamic_cast<const RS_Spline*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Spline*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                if (x.degree != y.degree || x.m_closedFlag != y.m_closedFlag ||
                    x.m_periodicFlag != y.m_periodicFlag || x.controlPoints.size() != y.controlPoints.size() ||
                    x.knotslist.size() != y.knotslist.size() || x.weights.size() != y.weights.size()) return false;
                for (std::size_t i = 0; i < x.controlPoints.size(); ++i)
                    if (!closeVector(x.controlPoints[i], y.controlPoints[i])) return false;
                for (std::size_t i = 0; i < x.knotslist.size(); ++i)
                    if (!close(x.knotslist[i], y.knotslist[i])) return false;
                for (std::size_t i = 0; i < x.weights.size(); ++i)
                    if (!close(x.weights[i], y.weights[i])) return false;
                return true;
            }
            if (const auto* a = dynamic_cast<const RS_Line*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Line*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                return (closeVector(x.startpoint, y.startpoint) && closeVector(x.endpoint, y.endpoint)) ||
                    (closeVector(x.startpoint, y.endpoint) && closeVector(x.endpoint, y.startpoint));
            }
            if (const auto* a = dynamic_cast<const RS_Arc*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Arc*>(&actual);
                if (!b) return false;
                const auto& x = a->getData();
                const auto& y = b->getData();
                return closeVector(x.center, y.center) && close(x.radius, y.radius) &&
                    close(x.angle1, y.angle1) && close(x.angle2, y.angle2) && x.reversed == y.reversed;
            }
            return false;
        };
        const auto sameGeometry = [&](const RS_Entity& expected, const RS_Entity& actual) {
            if (const auto* a = dynamic_cast<const RS_Polyline*>(&expected)) {
                const auto* b = dynamic_cast<const RS_Polyline*>(&actual);
                if (!b || a->isClosed() != b->isClosed() || a->size() != b->size()) return false;
                for (qsizetype i = 0; i < a->size(); ++i)
                    if (!sameSegment(*a->entityAt(i), *b->entityAt(i))) return false;
                return true;
            }
            return sameSegment(expected, actual);
        };
        for (std::size_t i = 0; i < formats.size(); ++i) {
            const bool dwg = formats[i] == RS2::FormatDWG || formats[i] == RS2::FormatDWG2018;
            const auto file = std::filesystem::path(directory.filePath(
                QStringLiteral("typed-polyline-trim-two-%1").arg(i) + (dwg ? ".dwg" : ".dxf")).toStdString());
            REQUIRE(lc::test::exportDrawing(f.graphic, file, formats[i]));
#ifdef DWGSUPPORT
            if (dwg && !libreDwgReader.isEmpty()) {
                QProcess reader;
                reader.start(libreDwgReader, {"-O", "minJSON", lc::test::toQString(file)});
                REQUIRE(reader.waitForStarted());
                REQUIRE(reader.waitForFinished(30000));
                INFO(reader.readAllStandardError().toStdString());
                REQUIRE(reader.exitStatus() == QProcess::NormalExit);
                REQUIRE(reader.exitCode() == 0);
                const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
                REQUIRE(document.isObject());
                unsigned splines = 0, lines = 0;
                for (const QJsonValue& value : document.object().value("OBJECTS").toArray()) {
                    const QString entity = value.toObject().value("entity").toString();
                    splines += entity == QLatin1String("SPLINE");
                    lines += entity == QLatin1String("LINE");
                }
                CHECK(splines > 0);
                CHECK(lines > 0);
            }
#endif
            RS_Graphic reopened;
            REQUIRE(lc::test::importDrawing(reopened, file, formats[i]));
            const auto expectedEntities = live(f.graphic);
            const auto reopenedEntities = live(reopened);
            REQUIRE(reopenedEntities.size() == expectedEntities.size());
            CHECK(std::none_of(reopenedEntities.begin(), reopenedEntities.end(), [](const RS_Entity* entity) {
                return entity->rtti() == RS2::EntityOffsetCurve;
            }));
            std::vector<bool> consumed(reopenedEntities.size(), false);
            for (const auto* expected : expectedEntities) {
                bool found = false;
                for (std::size_t j = 0; j < reopenedEntities.size(); ++j) {
                    if (consumed[j] || !sameGeometry(*expected, *reopenedEntities[j])) continue;
                    consumed[j] = true;
                    found = true;
                    break;
                }
                CAPTURE(sourceBulge, trimLineSpan, polylineFirst, formats[i], expected->rtti());
                CHECK(found);
            }
        }
        REQUIRE(f.graphic.undo());
        CHECK_FALSE(native->isDeleted());
        CHECK_FALSE(cutter->isDeleted());
        CHECK_FALSE(source->isDeleted());
        REQUIRE(native->sourceDefinition());
        CHECK(native->sourceDefinition()->source.kind() == LC_OffsetSourceGeometry::Kind::Polyline);
        for (const auto* fragment : fragments) CHECK(fragment->isDeleted());
        REQUIRE(f.graphic.redo());
        CHECK(native->isDeleted());
        CHECK(cutter->isDeleted());
        for (const auto* fragment : fragments) CHECK_FALSE(fragment->isDeleted());
    }
}

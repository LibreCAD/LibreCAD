/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETFILETESTSUPPORT_H
#define LC_OFFSETFILETESTSUPPORT_H

#include "lc_filtertestsupport.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

namespace lc::test {
struct DrawingLane {
    RS2::FormatType format;
    const char* extension;

    bool isDwg() const {
        return format == RS2::FormatDWG || format == RS2::FormatDWG2018;
    }
};

inline constexpr std::array<DrawingLane, 5> drawingLanes{{
    {RS2::FormatDXFRW14, "r14.dxf"},
    {RS2::FormatDXFRW2000, "r2000.dxf"},
    {RS2::FormatDWG, "r2000.dwg"},
    {RS2::FormatDXFRW2018, "r2018.dxf"},
    {RS2::FormatDWG2018, "r2018.dwg"},
}};

#ifdef DWGSUPPORT
inline QString findDwgReader() {
    const QString command = qEnvironmentVariable("DWGREAD");
    return command.isEmpty() ? QStandardPaths::findExecutable("dwgread") : command;
}

inline QJsonArray readDwgObjects(const QString& command, const std::filesystem::path& path) {
    QProcess reader;
    reader.start(command, {"-O", "minJSON", toQString(path)});
    REQUIRE(reader.waitForStarted());
    REQUIRE(reader.waitForFinished(30000));
    INFO(reader.readAllStandardError().toStdString());
    REQUIRE(reader.exitStatus() == QProcess::NormalExit);
    REQUIRE(reader.exitCode() == 0);
    const QJsonDocument document = QJsonDocument::fromJson(reader.readAllStandardOutput());
    REQUIRE(document.isObject());
    return document.object().value("OBJECTS").toArray();
}
#endif

} // namespace lc::test

#endif

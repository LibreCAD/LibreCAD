/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef LC_OFFSETFILETESTSUPPORT_H
#define LC_OFFSETFILETESTSUPPORT_H

#include "lc_filtertestsupport.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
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
#ifdef DWGSUPPORT
        return format == RS2::FormatDWG || format == RS2::FormatDWG2004 || format == RS2::FormatDWG2018;
#else
        return false;
#endif
    }
};

inline constexpr std::array drawingLanes{
    DrawingLane{RS2::FormatDXFRW14, "r14.dxf"},
    DrawingLane{RS2::FormatDXFRW2000, "r2000.dxf"},
#ifdef DWGSUPPORT
    DrawingLane{RS2::FormatDWG, "r2000.dwg"},
#endif
    DrawingLane{RS2::FormatDXFRW2018, "r2018.dxf"},
#ifdef DWGSUPPORT
    DrawingLane{RS2::FormatDWG2018, "r2018.dwg"},
#endif
};

#ifdef DWGSUPPORT
inline QString findDwgReader() {
    const QString command = qEnvironmentVariable("DWGREAD");
    return command.isEmpty() ? QStandardPaths::findExecutable("dwgread") : command;
}

inline QJsonDocument readDwgDocument(const QString& command, const QString& path) {
    QProcess reader;
    reader.start(command, {"-O", "minJSON", path});
    REQUIRE(reader.waitForStarted());
    REQUIRE(reader.waitForFinished(30000));
    INFO(reader.readAllStandardError().toStdString());
    REQUIRE(reader.exitStatus() == QProcess::NormalExit);
    REQUIRE(reader.exitCode() == 0);
    const QByteArray output = reader.readAllStandardOutput();
    REQUIRE_FALSE(output.isEmpty());
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
    REQUIRE(parseError.error == QJsonParseError::NoError);
    REQUIRE(document.isObject());
    return document;
}

inline QJsonArray readDwgObjects(const QString& command, const QString& path) {
    return readDwgDocument(command, path).object().value("OBJECTS").toArray();
}

inline QJsonArray readDwgObjects(const QString& command, const std::filesystem::path& path) {
    return readDwgObjects(command, toQString(path));
}
#endif

} // namespace lc::test

#endif

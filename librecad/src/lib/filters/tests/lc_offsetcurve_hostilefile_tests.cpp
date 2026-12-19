/* Copyright (C) 2026 LibreCAD.org. SPDX-License-Identifier: GPL-2.0-or-later */
// Hostile and malformed offset-curve carriers: XDATA, tails, DWG paths and native writer failures.

#include "lc_offsetcurve_hostilefile_fixture.h"

#if defined(DWGSUPPORT) && defined(Q_OS_UNIX)
TEST_CASE("DWG path import reads the already-open drawing after path replacement",
          "[lc-offsetcurve][import-session][dwg-version][source-identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-dwg-version-source");
    for (const auto original : {Lane::Eed2000, Lane::Eed18}) {
        const auto replacement = original == Lane::Eed2000 ? Lane::Eed18 : Lane::Eed2000;
        const std::string prefix = original == Lane::Eed2000 ? "from-2000-" : "from-2018-";
        const auto sourcePath = directory.file(prefix + "source.dwg");
        const auto replacementPath = directory.file(prefix + "replacement.dwg");
        const auto savedPath = directory.file(prefix + "saved.dwg");
        std::error_code error;
        writeInput(sourcePath, original, f::raw(3)); writeInput(replacementPath, replacement, f::raw(3));
        RS_Graphic graphic; graphic.initForNewDocument(); ObservedDwgVersionFilter filter; bool swapped = false;
        LC_DwgReadVersionTestAccess::beforeOpen(filter, [&] {
            std::filesystem::rename(sourcePath, savedPath, error); REQUIRE_FALSE(error);
            std::filesystem::rename(replacementPath, sourcePath, error); REQUIRE_FALSE(error);
            swapped = true;
        });
        CHECK_FALSE(filter.fileImport(graphic, QString::fromStdString(sourcePath.string()), RS2::FormatDWG));
        REQUIRE(swapped); REQUIRE(filter.splines > 0);
        CHECK(filter.observed == (original == Lane::Eed2000 ? DRW::AC1015 : DRW::AC1032));
        CHECK(filter.numeric == (original == Lane::Eed2000 ? 1015 : 1032));
        CHECK(filter.lastError().contains(QStringLiteral("changed while it was being read")));
    }
}

TEST_CASE("Direct host import refuses an XREF replaced after it was opened",
          "[lc-offsetcurve][import-session][xref][source-identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-direct-xref-source-change");
    const auto host = directory.file("host.dxf");
    const auto external = directory.file("external.dwg");
    const auto replacement = directory.file("replacement.dwg");
    const auto original = directory.file("opened-original.dwg");
    writeXrefHost(host, {{"REF", "external.dwg"}});
    writeInput(external, Lane::Eed18, f::raw(3));
    writeInput(replacement, Lane::Eed2000, f::raw(3));

    std::error_code error;
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_FilterDXFRW filter;
    LC_DwgReadVersionTestAccess::beforeOpen(filter, [&] {
        std::filesystem::rename(external, original, error); REQUIRE_FALSE(error);
        std::filesystem::rename(replacement, external, error); REQUIRE_FALSE(error);
    });

    CHECK_FALSE(filter.fileImport(graphic, QString::fromStdString(host.string()),
                                  RS2::FormatDXFRW2018));
    CHECK(std::filesystem::exists(original));
    CHECK(filter.lastError().contains(QStringLiteral("changed while it was being read")));
}

TEST_CASE("Direct host import embeds an unchanged XREF from its opened source",
          "[lc-offsetcurve][import-session][xref][source-identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-direct-xref-stable");
    const auto host = directory.file("host.dxf");
    const auto external = directory.file("external.dwg");
    writeXrefHost(host, {{"REF", "external.dwg"}});
    writeInput(external, Lane::Eed18, f::raw(3));

    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileImport(graphic, QString::fromStdString(host.string()),
                              RS2::FormatDXFRW2018));
    const auto *block = graphic.findBlock("REF");
    REQUIRE(block);
    REQUIRE(block->count() == 1);
    CHECK(dynamic_cast<const LC_OffsetCurve *>(block->entityAt(0)) != nullptr);
}

TEST_CASE("Direct host import revalidates earlier XREFs after later dependencies",
          "[lc-offsetcurve][import-session][xref][source-identity]") {
    Setup setup; lc::test::OutputDirectory directory("offset-direct-xref-cross-change");
    const auto host = directory.file("host.dxf");
    const auto first = directory.file("first.dwg");
    const auto second = directory.file("second.dwg");
    const auto replacement = directory.file("replacement.dwg");
    const auto openedFirst = directory.file("opened-first.dwg");
    writeXrefHost(host, {{"FIRST", "first.dwg"}, {"SECOND", "second.dwg"}});
    writeInput(first, Lane::Eed18, f::raw(3));
    writeInput(second, Lane::Eed18, f::raw(3));
    writeInput(replacement, Lane::Eed2000, f::raw(3));

    std::error_code error;
    int openedXrefs = 0;
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_FilterDXFRW filter;
    LC_DwgReadVersionTestAccess::beforeOpen(filter, [&] {
        if (++openedXrefs == 2) {
            std::filesystem::rename(first, openedFirst, error); REQUIRE_FALSE(error);
            std::filesystem::rename(replacement, first, error); REQUIRE_FALSE(error);
        }
    });

    CHECK_FALSE(filter.fileImport(graphic, QString::fromStdString(host.string()),
                                  RS2::FormatDXFRW2018));
    CHECK(openedXrefs == 2);
    CHECK(std::filesystem::exists(openedFirst));
    CHECK(filter.lastError().contains(QStringLiteral("changed while it was being read")));
}

#endif
#ifdef DWGSUPPORT
TEST_CASE("DWG source version observer precedes callbacks for files buffers and streams",
          "[lc-offsetcurve][import-session][dwg-version][observer]") {
    Setup setup; lc::test::OutputDirectory directory("offset-dwg-version-observer");
    for (const auto version : {DRW::AC1015, DRW::AC1032}) {
        const auto path = directory.file(version == DRW::AC1015 ? "r2000.dwg" : "r2018.dwg");
        f::dwgFile(path, f::raw(3), version);
        const auto bytes = lc::test::fileBytes(path); REQUIRE_FALSE(bytes.empty());
        for (const int mode : {0, 1, 2}) {
            CAPTURE(static_cast<int>(version), mode);
            struct State {
                DRW::Version observed = DRW::UNKNOWNV;
                unsigned calls = 0, headers = 0, splines = 0;
                bool throwNow = false, attemptedReentry = false, expectObserver = true;
                std::function<void()> reenter;
            } state;
            struct Interface final : lc::test::NullDrwInterface {
                explicit Interface(State& s) : state(s) {}
                State& state;
                void addHeader(const DRW_Header*) override { CHECK(state.calls == (state.expectObserver ? 1u : 0u)); ++state.headers; }
                void addSpline(const DRW_Spline*) override { CHECK(state.calls == (state.expectObserver ? 1u : 0u)); ++state.splines; }
            } sink(state);
            dwgRW reader(path.string().c_str());
            const std::string prefix("prefix\0", 7);
            std::istringstream stream(prefix + bytes, std::ios::in | std::ios::binary);
            stream.seekg(static_cast<std::streamoff>(prefix.size())); REQUIRE(stream.good());
            state.reenter = [&] {
                state.attemptedReentry = true;
                CHECK_FALSE(reader.read(&sink, false));
                CHECK_FALSE(reader.readBuffer(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), &sink, false));
                CHECK_FALSE(reader.readStream(stream, &sink, false));
                CHECK_FALSE(reader.getPreview()); CHECK_FALSE(reader.testReader());
                CHECK_FALSE(reader.write(&sink, version, false));
                CHECK_FALSE(reader.writeVerified(&sink, version, false, nullptr, nullptr));
            };
            reader.setReadVersionObserver([](DRW::Version value, void* context) {
                auto& target = *static_cast<State*>(context); target.observed = value; ++target.calls;
                if (target.throwNow) throw std::runtime_error("observer failure");
                if (target.reenter) target.reenter();
            }, &state);
            const bool ok = mode == 1
                ? reader.readBuffer(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), &sink, false)
                : mode == 2 ? reader.readStream(stream, &sink, false) : reader.read(&sink, false);
            REQUIRE(ok); CHECK(state.calls == 1); CHECK(state.observed == version); CHECK(state.attemptedReentry);
            CHECK(state.headers == 1); CHECK(state.splines > 0); CHECK(reader.getVersion() == version);
            CHECK(reader.getError() == DRW::BAD_NONE);
            state = {}; state.throwNow = true;
            CHECK_FALSE(reader.readBuffer(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), &sink, false));
            CHECK(state.calls == 1); CHECK(state.headers == 0); CHECK(state.splines == 0);
            CHECK(reader.getError() == DRW::BAD_READ_HEADER);
            state = {};
            CHECK_FALSE(reader.readBuffer(reinterpret_cast<const std::uint8_t*>(bytes.data()), 5, &sink, false));
            CHECK(state.calls == 0); CHECK(state.headers == 0);
            reader.setReadVersionObserver(nullptr, nullptr);
            state = {}; state.expectObserver = false;
            REQUIRE(reader.readBuffer(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), &sink, false));
            CHECK(state.calls == 0); CHECK(state.headers == 1); CHECK(state.splines > 0);
        }
    }
}

TEST_CASE("DWG physical version overrides a conflicting header variable",
          "[lc-offsetcurve][import-session][dwg-version][header]") {
    Setup setup;
    for (const bool dwg : {false, true}) {
        RS_Graphic graphic; graphic.initForNewDocument(); RS_FilterDXFRW filter;
        LC_DwgReadVersionTestAccess::prepareHeader(filter, graphic, dwg);
        DRW_Header header; header.addStr("$ACADVER", "AC1032", 1); filter.addHeader(&header);
        CHECK(LC_DwgReadVersionTestAccess::numericVersion(filter) == (dwg ? 1015 : 1032));
        CHECK(LC_DwgReadVersionTestAccess::inputVersion(filter) == (dwg ? DRW::AC1015 : DRW::AC1032));
    }
}

TEST_CASE("DWG stream reader rejects nonseekable and truncated input",
          "[lc-offsetcurve][import-session][dwg-version][stream]") {
    Setup setup;
    struct ForwardOnly final : std::stringbuf {
        explicit ForwardOnly(const std::string& data) : std::stringbuf(data) {}
        pos_type seekoff(off_type, std::ios_base::seekdir, std::ios_base::openmode) override { return pos_type(off_type(-1)); }
        pos_type seekpos(pos_type, std::ios_base::openmode) override { return pos_type(off_type(-1)); }
    } buffer("AC1032");
    std::istream input(&buffer); dwgRW reader(""); f::Capture sink;
    CHECK_FALSE(reader.readStream(input, &sink, false)); CHECK(reader.getError() == DRW::BAD_OPEN);
    struct NoEndSeek final : std::stringbuf {
        explicit NoEndSeek(const std::string& data) : std::stringbuf(data) {}
        pos_type seekoff(off_type offset, std::ios_base::seekdir direction, std::ios_base::openmode mode) override {
            if (direction == std::ios_base::end) return pos_type(off_type(-1));
            return std::stringbuf::seekoff(offset, direction, mode);
        }
    } noEndBuffer("AC1032");
    std::istream noEndInput(&noEndBuffer);
    CHECK(noEndInput.tellg() == std::streampos(0));
    CHECK_FALSE(reader.readStream(noEndInput, &sink, false)); CHECK(reader.getError() == DRW::BAD_OPEN);
    std::istringstream shortInput("AC10", std::ios::in | std::ios::binary);
    CHECK_FALSE(reader.readStream(shortInput, &sink, false)); CHECK(reader.getError() == DRW::BAD_VERSION);
    CHECK(sink.splines.empty());
}

#endif
TEST_CASE("G hostile malformed then valid candidate never promotes the valid suffix", "[lc-offsetcurve][g-hostile-file][duplicate]") {
    Setup setup; auto bad = f::owned(); bad[10] = std::make_shared<DRW_Variant>(1040, 1.);
    f::append(bad, f::owned()); allFiles(bad, false);
}

TEST_CASE("G hostile valid then malformed candidate never promotes the valid prefix", "[lc-offsetcurve][g-hostile-file][duplicate]") {
    Setup setup; auto bad = f::owned(); bad[3] = text(1000, "NOT_ELLIPSE");
    auto payload = f::owned(); f::append(payload, bad); allFiles(payload, false);
}

TEST_CASE("G hostile malformed duplicate strips only known candidates beside an opaque future subtree", "[lc-offsetcurve][g-hostile-file][duplicate]") {
    Setup setup; auto future = f::owned(0x40, false, 2);
    const auto nested = f::owned(); future.insert(future.end() - 1, nested.begin(), nested.end());
    auto malformed = f::owned(); malformed[2] = text(1000, "1");
    auto payload = malformed; f::append(payload, future); f::append(payload, f::owned());
    allFiles(payload, false, future);
}

TEST_CASE("G hostile marker with another string group code remains foreign-looking ordinary metadata", "[lc-offsetcurve][g-hostile-file][marker]") {
    Setup setup; auto payload = f::owned(); payload[0] = text(1003, "LC_OFFSET_CURVE");
    for (auto lane : {Lane::Ascii, Lane::Binary14, Lane::Binary18}) fileCase(lane, payload, false, payload);
}

TEST_CASE("G hostile numeric marker cannot be mistaken for the owned string marker", "[lc-offsetcurve][g-hostile-file][marker]") {
    Setup setup; auto payload = f::owned(); payload[0] = integer(1071, 1); allFiles(payload, false, payload);
}

TEST_CASE("G hostile marker spelling is case sensitive even in an owned APPID", "[lc-offsetcurve][g-hostile-file][marker]") {
    Setup setup; auto payload = f::owned(); payload[0] = text(1000, "lc_offset_curve"); allFiles(payload, false, payload);
}

TEST_CASE("G hostile brace-looking strings do not authorize an owned candidate", "[lc-offsetcurve][g-hostile-file][marker]") {
    Setup setup; auto payload = f::owned(); payload[1] = text(1000, "{"); payload.back() = text(1000, "}");
    allFiles(payload, false, payload);
}

TEST_CASE("G hostile schema INTEGER32 code cannot substitute for INTEGER16 schema one", "[lc-offsetcurve][g-hostile-file][schema]") {
    Setup setup; auto payload = f::owned(); payload[2] = integer(1071, 1); allFiles(payload, false);
}

TEST_CASE("G hostile schema DOUBLE cannot substitute for INTEGER16 schema one", "[lc-offsetcurve][g-hostile-file][schema]") {
    Setup setup; auto payload = f::owned(); payload[2] = std::make_shared<DRW_Variant>(1040, 1.); allFiles(payload, false);
}

TEST_CASE("G hostile schema decimal text cannot substitute for INTEGER16 schema one", "[lc-offsetcurve][g-hostile-file][schema]") {
    Setup setup; auto payload = f::owned(); payload[2] = text(1000, "1"); allFiles(payload, false);
}

TEST_CASE("G hostile numeric kind cannot substitute for the exact ELLIPSE string", "[lc-offsetcurve][g-hostile-file][schema]") {
    Setup setup; auto payload = f::owned(); payload[3] = integer(1070, 1); allFiles(payload, false);
}

TEST_CASE("G hostile exact tail item budget retains 64 and drops 65 items", "[lc-offsetcurve][g-hostile-file][tail][boundary]") {
    Setup setup; const unsigned count = GENERATE(64u, 65u);
    const auto tail = repeatedItems(count); allFiles(withTail(tail), true, {}, count == 64 ? tail : f::Tags{});
}

TEST_CASE("G hostile unsupported tail records still debit the raw 64 item limit", "[lc-offsetcurve][g-hostile-file][tail][boundary]") {
    Setup setup; const unsigned count = GENERATE(63u, 64u);
    const auto safe = repeatedItems(count); auto tail = safe; tail.push_back(text(1005, "1234"));
    allFiles(withTail(tail), true, {}, count == 63 ? safe : f::Tags{});
}

TEST_CASE("G hostile tail depth eight is retained and depth nine is dropped whole", "[lc-offsetcurve][g-hostile-file][tail][boundary]") {
    Setup setup; const unsigned depth = GENERATE(8u, 9u);
    const auto tail = nestedItems(depth); allFiles(withTail(tail), true, {}, depth == 8 ? tail : f::Tags{});
}

TEST_CASE("G hostile tail finite signed integer endpoints and three dimensional extension points remain exact", "[lc-offsetcurve][g-hostile-file][tail]") {
    Setup setup;
    const f::Tags tail{integer(1070, -32768), integer(1070, 32767), integer(1071, std::numeric_limits<std::int32_t>::min()),
        integer(1071, std::numeric_limits<std::int32_t>::max()), std::make_shared<DRW_Variant>(1010, DRW_Coord(1, -2, 3)),
        std::make_shared<DRW_Variant>(1042, -0.)};
    allFiles(withTail(tail), true, {}, tail);
}

TEST_CASE("G hostile unsigned INTEGER16 tail cannot be retained as a signed owned extension", "[lc-offsetcurve][g-hostile-file][tail]") {
    Setup setup; const f::Tags tail{text(1000, "valid prefix"), integer(1070, 32768), integer(1071, 9)};
    fileCase(Lane::Ascii, withTail(tail), true);
}

TEST_CASE("G hostile malformed tail brace token invalidates the known definition rather than truncating it", "[lc-offsetcurve][g-hostile-file][tail]") {
    Setup setup; const auto payload = withTail({text(1000, "before"), text(1002, "not a brace"), integer(1071, 7)});
    // DXF permits the string record; DWG's EED encoder correctly refuses it before a file exists.
    for (auto lane : {Lane::Ascii, Lane::Binary14, Lane::Binary18}) fileCase(lane, payload, false);
}

TEST_CASE("G hostile tail NUL CR and LF decoded from actual ASCII caret records drop the whole tail", "[lc-offsetcurve][g-hostile-file][tail]") {
    Setup setup;
    for (char control : {'\0', '\r', '\n'}) {
        CAPTURE(static_cast<unsigned>(control));
        const std::string escaped = std::string("bad^") + static_cast<char>(control + 0x40) + "text";
        const auto encoded = withTail({text(1000, "valid prefix"), text(1000, escaped), integer(1071, 9)});
        const auto decoded = withTail({text(1000, "valid prefix"), text(1000, std::string("bad") + control + "text"), integer(1071, 9)});
        fileCase(Lane::Ascii, encoded, true, {}, {}, &decoded);
    }
}

TEST_CASE("G hostile binary DXF CR and LF strings drop the tail without erasing the definition", "[lc-offsetcurve][g-hostile-file][tail][binary]") {
    Setup setup;
    for (auto lane : {Lane::Binary14, Lane::Binary18}) for (char control : {'\r', '\n'})
        fileCase(lane, withTail({integer(1071, 1), text(1000, std::string("bad") + control + "text"), integer(1071, 2)}), true);
}

TEST_CASE("G hostile unsupported handle and layer tail items are omitted individually in real files", "[lc-offsetcurve][g-hostile-file][tail]") {
    Setup setup;
    const f::Tags safe{text(1000, "safe before"), integer(1071, 41), text(1000, "safe after")};
    const f::Tags tail{safe[0], text(1003, "FixtureOffsets"), safe[1], text(1005, "1234"), safe[2]};
    allFiles(withTail(tail), true, {}, safe);
}

TEST_CASE("G hostile unsupported binary tail drops only that item in DXF and EED files", "[lc-offsetcurve][g-hostile-file][tail][binary]") {
    Setup setup; const f::Tags safe{text(1000, "before binary"), integer(1071, 91)};
    const auto payload = withTail({safe[0], text(1004, "00017FFF"), safe[1]});
    for (auto lane : lanes()) {
        const auto decoded = isDwg(lane)
            ? withTail({safe[0], std::make_shared<DRW_Variant>(1004, std::vector<std::uint8_t>{0, 1, 127, 255}), safe[1]})
            : payload;
        fileCase(lane, payload, true, {}, safe, &decoded);
    }
}

TEST_CASE("G hostile actual DXF nonfinite tail scalar is a codec refusal not adapter fallback", "[lc-offsetcurve][g-hostile-file][tail][codec-refusal]") {
    Setup setup; lc::test::OutputDirectory directory("offset-hostile-nonfinite-ascii");
    auto bytes = f::ascii(f::raw(3, f::metadata(withTail({std::make_shared<DRW_Variant>(1042, 17.25)}))));
    replaceUnique(bytes, "1042\n17.25\n", "1042\nnan\n");
    const auto input = directory.file("nan.dxf"); f::put(input, bytes); codecRefuses(input);
}

TEST_CASE("G hostile actual DXF nonfinite tail coordinate is a codec refusal not a sanitized extension", "[lc-offsetcurve][g-hostile-file][tail][codec-refusal]") {
    Setup setup; lc::test::OutputDirectory directory("offset-hostile-nonfinite-point");
    auto bytes = f::ascii(f::raw(3, f::metadata(withTail({std::make_shared<DRW_Variant>(1010, DRW_Coord(17.25, 18.5, 19.75))}))));
    replaceUnique(bytes, "1030\n19.75\n", "1030\ninf\n");
    const auto input = directory.file("inf.dxf"); f::put(input, bytes); codecRefuses(input);
}

TEST_CASE("G hostile actual DXF INTEGER16 overflow fails the codec before candidate admission", "[lc-offsetcurve][g-hostile-file][tail][codec-refusal]") {
    Setup setup; lc::test::OutputDirectory directory("offset-hostile-int16-overflow");
    const auto invalid = GENERATE(std::string("65536"), std::string("-32769"));
    auto bytes = f::ascii(f::raw(3, f::metadata(withTail({integer(1070, 12345)}))));
    replaceUnique(bytes, "1070\n12345\n", "1070\n" + invalid + "\n");
    const auto input = directory.file("overflow.dxf"); f::put(input, bytes); codecRefuses(input);
}

TEST_CASE("G hostile actual DXF INTEGER32 overflow fails the codec before candidate admission", "[lc-offsetcurve][g-hostile-file][tail][codec-refusal]") {
    Setup setup; lc::test::OutputDirectory directory("offset-hostile-int32-overflow");
    const auto invalid = GENERATE(std::string("2147483648"), std::string("-2147483649"));
    auto bytes = f::ascii(f::raw(3, f::metadata(withTail({integer(1071, 12345)}))));
    replaceUnique(bytes, "1071\n12345\n", "1071\n" + invalid + "\n");
    const auto input = directory.file("overflow.dxf"); f::put(input, bytes); codecRefuses(input);
}

TEST_CASE("G hostile nonfinite binary DXF tail bytes fail the real codec", "[lc-offsetcurve][g-hostile-file][tail][binary][codec-refusal]") {
    Setup setup;
    for (auto lane : {Lane::Binary14, Lane::Binary18}) {
        lc::test::OutputDirectory directory("offset-hostile-nonfinite-binary");
        const auto input = directory.file("nonfinite.dxf");
        writeInput(input, lane, f::raw(3, f::metadata(withTail({std::make_shared<DRW_Variant>(1042, 17.25)}))));
        auto bytes = lc::test::fileBytes(input);
        const auto record = [](std::uint64_t value) {
            std::string result{"\x12\x04", 2}; // Binary DXF group 1042, little endian.
            for (unsigned i = 0; i < 8; ++i) result.push_back(static_cast<char>((value >> (8*i)) & 255));
            return result;
        };
        replaceUnique(bytes, record(f::bits(17.25)), record(0x7ff0000000000000ULL));
        f::put(input, bytes); codecRefuses(input);
    }
}

#ifdef DWGSUPPORT
TEST_CASE("G hostile actual EED embedded NUL CR and LF drop the entire owned tail", "[lc-offsetcurve][g-hostile-file][tail][dwg]") {
    Setup setup;
    for (auto lane : {Lane::Eed2000, Lane::Eed18}) for (char control : {'\0', '\r', '\n'})
        fileCase(lane, withTail({integer(1071, 1), text(1000, std::string("bad") + control + "text"), integer(1071, 2)}), true);
}

TEST_CASE("G hostile actual DWG tail byte budget includes legacy or Unicode framing", "[lc-offsetcurve][g-hostile-file][tail][dwg][boundary]") {
    Setup setup; const bool unicode = GENERATE(false, true); const bool over = GENERATE(false, true);
    f::Tags tail;
    for (unsigned i = 0; i < 15; ++i) tail.push_back(text(1000, std::string(unicode ? 120 : 255, 'x')));
    tail.push_back(text(1000, std::string((unicode ? 224 : 207) + (over ? 1 : 0), 'y')));
    // Unicode: 15*243+451=4096 (then 4098); legacy: 15*259+211=4096 (then 4097).
    fileCase(unicode ? Lane::Eed18 : Lane::Eed2000, withTail(tail), true, {}, over ? f::Tags{} : tail);
}

TEST_CASE("G hostile exact 65535 byte EED braced unit publishes and reopens with native schema", "[lc-offsetcurve][g-hostile-file][dwg][boundary]") {
    Setup setup; const bool unicode = GENERATE(false, true);
    lc::test::OutputDirectory directory("offset-hostile-eed-unit-positive");
    const auto input = directory.file("input.dxf"); f::put(input, f::ascii(f::raw(3)));
    RS_Graphic graphic; REQUIRE(lc::test::importDrawing(graphic, input, RS2::FormatDXFRW2018));
    auto* curve = f::native(graphic, 3); addForeignUnit(*curve, eedUnit(unicode, false));
    const auto expected = f::tagsState(f::application(curve->getDrwExtData(), "FOREIGN_A")); Snapshot before(graphic);
    const auto target = directory.file("exact.dwg"); const auto targetFormat = unicode ? RS2::FormatDWG2018 : RS2::FormatDWG;
    REQUIRE(lc::test::exportDrawing(graphic, target, targetFormat)); before.check();
    const auto raw = f::readCodec(target, true); REQUIRE(raw.splines.size() == 1);
    CHECK(f::tagsState(f::application(raw.splines.front().extData, "FOREIGN_A")) == expected);
    CHECK(f::markerCount(raw.splines.front().extData) == 1);
    RS_Graphic reopened; REQUIRE(lc::test::importDrawing(reopened, target, targetFormat));
    auto* again = f::native(reopened, 3);
    CHECK(f::tagsState(f::application(again->getDrwExtData(), "FOREIGN_A")) == expected); before.check();
}

TEST_CASE("G hostile indivisible EED unit over 65535 never publishes and retains real redo history", "[lc-offsetcurve][g-hostile-file][dwg][save-refusal]") {
    Setup setup; const bool unicode = GENERATE(false, true);
    for (bool existing : {false, true}) {
        CAPTURE(existing, unicode); lc::test::OutputDirectory directory("offset-hostile-eed-unit-refusal");
        const auto input = directory.file("input.dxf"); f::put(input, f::ascii(f::raw(3)));
        lc::test::EditableDrawing drawing; auto& graphic = drawing.m_graphic;
        REQUIRE(lc::test::importDrawing(graphic, input, RS2::FormatDXFRW2018));
        auto* curve = f::native(graphic, 3); addForeignUnit(*curve, eedUnit(unicode, true)); seedHistory(drawing);
        const Snapshot before(graphic); const auto target = directory.file("target.dwg");
        const std::string sentinel("prior drawing\0keep every byte", 28); if (existing) f::put(target, sentinel);
        const auto entries = directory.entries(); const auto targetFormat = unicode ? RS2::FormatDWG2018 : RS2::FormatDWG;
        RS_FilterDXFRW writer; REQUIRE_FALSE(writer.fileExport(graphic, lc::test::toQString(target), targetFormat));
        before.check(); CHECK(writer.dimStyleTargetVersion() == DRW::UNKNOWNV); CHECK(directory.entries() == entries);
        if (existing) CHECK(lc::test::fileBytes(target) == sentinel); else CHECK_FALSE(std::filesystem::exists(target));
        RS_Graphic retry; REQUIRE(lc::test::importDrawing(retry, input, RS2::FormatDXFRW2018));
        const auto retryPath = directory.file("retry.dwg"); REQUIRE(writer.fileExport(retry, lc::test::toQString(retryPath), targetFormat));
        RS_Graphic reopened; REQUIRE(lc::test::importDrawing(reopened, retryPath, targetFormat)); f::native(reopened, 3); before.check();
        REQUIRE(graphic.redo()); CHECK(f::live(graphic).size() == 2); REQUIRE(graphic.undo()); before.check();
    }
}

#endif
TEST_CASE("G hostile actual native writer callback failure cannot publish a completed prefix", "[lc-offsetcurve][g-hostile-file][save-refusal][callback]") {
    Setup setup;
    std::vector<RS2::FormatType> formats{RS2::FormatDXFRW2018};
#ifdef DWGSUPPORT
    formats.push_back(RS2::FormatDWG2018);
#endif
    for (auto targetFormat : formats) for (bool existing : {false, true}) {
        CAPTURE(targetFormat, existing); lc::test::OutputDirectory directory("offset-hostile-callback-failure");
        const auto input = directory.file("input.dxf"); f::put(input, f::ascii(f::raw(3)));
        lc::test::EditableDrawing drawing; auto& graphic = drawing.m_graphic;
        REQUIRE(lc::test::importDrawing(graphic, input, RS2::FormatDXFRW2018)); f::native(graphic, 3); seedHistory(drawing);
        const Snapshot before(graphic);
        const auto suffix = targetFormat == RS2::FormatDXFRW2018 ? ".dxf" : ".dwg";
        const auto target = directory.file(std::string("target") + suffix);
        const std::string sentinel = "old target must survive"; if (existing) f::put(target, sentinel);
        const auto entries = directory.entries(); ThrowAfterEntities writer;
        REQUIRE_FALSE(writer.fileExport(graphic, lc::test::toQString(target), targetFormat)); REQUIRE(writer.visits == 1);
        CHECK(writer.dimStyleTargetVersion() == DRW::UNKNOWNV); before.check(); CHECK(directory.entries() == entries);
        if (existing) CHECK(lc::test::fileBytes(target) == sentinel); else CHECK_FALSE(std::filesystem::exists(target));
        const auto retry = directory.file(std::string("retry") + suffix); REQUIRE(writer.fileExport(graphic, lc::test::toQString(retry), targetFormat));
        CHECK(writer.visits == 2); CHECK(writer.dimStyleTargetVersion() == DRW::UNKNOWNV); before.check();
        RS_Graphic reopened; REQUIRE(lc::test::importDrawing(reopened, retry, targetFormat)); f::native(reopened, 3);
    }
}

TEST_CASE("G hostile existing publisher stream failure cannot publish real native drawing bytes", "[lc-offsetcurve][g-hostile-file][save-refusal][stream]") {
    Setup setup;
    std::vector<Lane> outputLanes{Lane::Ascii};
#ifdef DWGSUPPORT
    outputLanes.push_back(Lane::Eed18);
#endif
    for (auto lane : outputLanes) for (bool existing : {false, true}) {
        CAPTURE(static_cast<int>(lane), existing); lc::test::OutputDirectory directory("offset-hostile-stream-failure");
        const auto input = directory.file("input.dxf"); f::put(input, f::ascii(f::raw(3)));
        RS_Graphic graphic; REQUIRE(lc::test::importDrawing(graphic, input, RS2::FormatDXFRW2018)); f::native(graphic, 3);
        const auto complete = directory.file(isDwg(lane) ? "complete.dwg" : "complete.dxf");
        REQUIRE(lc::test::exportDrawing(graphic, complete, format(lane)));
        RS_Graphic reopened; REQUIRE(lc::test::importDrawing(reopened, complete, format(lane))); f::native(reopened, 3);
        const auto bytes = lc::test::fileBytes(complete); REQUIRE_FALSE(bytes.empty()); const Snapshot before(graphic);
        const auto target = directory.file("target.drawing"); const std::string sentinel = "prior drawing bytes";
        if (existing) f::put(target, sentinel); const auto entries = directory.entries();
        DwgDxfOutputTransaction output(target.string(), std::ios::binary); REQUIRE(output.open());
        output.stream().write(bytes.data(), static_cast<std::streamsize>(bytes.size())); REQUIRE(output.stream().good());
        // Existing public publisher seam, not an invented filter I/O hook or a simulated C result.
        output.stream().setstate(std::ios::badbit); output.stream().put('!'); REQUIRE(output.stream().fail());
        Verification verification;
        REQUIRE_FALSE(output.commitVerified(&Verification::visit, &verification)); CHECK(verification.calls == 0);
        CHECK_FALSE(output.isOpen()); CHECK_FALSE(output.commit()); CHECK(directory.entries() == entries); before.check();
        if (existing) CHECK(lc::test::fileBytes(target) == sentinel); else CHECK_FALSE(std::filesystem::exists(target));
    }
}

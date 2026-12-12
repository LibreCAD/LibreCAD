/****************************************************************************
** This file is part of LibreCAD, a 2D CAD program.
** Copyright (C) 2026 LibreCAD.org
** Copyright (C) 2026 Dongxu Li
** SPDX-License-Identifier: GPL-2.0-or-later
****************************************************************************/
#include "lc_textentitystate.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <memory>
#include <array>
#include <cfenv>
#include <limits>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#ifndef LC_TEXT_STATE_ONLY
#include "rs_text.h"
#include "rs_mtext.h"
#include "rs_dimaligned.h"
#include "rs_dimlinear.h"
#include "rs_graphic.h"
#include "lc_dimarrowblock.h"
#include "lc_arrow_headclosed.h"
#include "rs_solid.h"
#include "rs_insert.h"
#include "rs_block.h"
#include "rs_blocklist.h"
#include "rs_blocklistlistener.h"
#include "rs_line.h"
#include "rs_arc.h"
#include "rs_point.h"
#include "rs_layer.h"
#include "rs_filterdxfrw.h"
#include "lc_filtertestsupport.h"
#include "lc_sourcefonts.h"
#endif

namespace {
using State = LC_TextEntityState;
using Profile = LC_TextProfile;
using Syntax = State::Syntax;
using Authority = LC_TextProfileBinding::Authority;
State::Import imported(Syntax syntax, const QString &source = QStringLiteral("raw")) {
    State::Import result;
    result.source = source;
    result.convention = {syntax, true, true};
    result.origin = State::SourceOrigin::Dxf;
    result.style = QStringLiteral("Original STYLE");
    result.compatibilityStyle = QStringLiteral("legacy-alias");
    return result;
}
Profile::Value profile(Profile::Scope scope = Profile::Scope::EntityOverride) {
    return {scope, Profile::Selection{}, QByteArray("ar"), Profile::Direction::RightToLeft};
}
Profile::Block encoded(const Profile::Value &value) {
    const auto result = Profile::encode(value);
    REQUIRE(result);
    return result.block;
}
void initial(State &state, Syntax syntax, const QString &input, const QString &finalText) {
    REQUIRE_FALSE(state.acceptLegacyText(input, finalText, syntax, true));
    CHECK(state.initialized());
    CHECK_FALSE(state.textEdited());
    CHECK(state.compatibilityInput() == input);
    CHECK(state.compatibilityText() == finalText);
}
} // namespace

TEST_CASE("Entity source state separates canonical source and legacy alignment baseline", "[text-source][state][headless]") {
    for (const auto syntax : {Syntax::Plain, Syntax::MText}) {
        State state;
        const auto raw = QStringLiteral("\\A1;\\A2;ب\u200d\u00a0\ufe8f");
        const auto legacy = raw.mid(4);
        initial(state, syntax, raw, legacy);
        CHECK(state.source() == raw);
        CHECK(state.convention() == State::Convention{syntax, false, false});
        CHECK(state.origin() == State::SourceOrigin::Native);
        CHECK_FALSE(state.imported());
        State rawAware = state;
        REQUIRE_FALSE(rawAware.editSource(raw, raw, rawAware.convention()));
        CHECK(rawAware.source() == raw);
        CHECK(rawAware.compatibilityText() == legacy);
        CHECK_FALSE(rawAware.textEdited());
        REQUIRE_FALSE(rawAware.editSource(QStringLiteral("raw-only edit"), raw, rawAware.convention()));
        CHECK(rawAware.source() == QStringLiteral("raw-only edit"));
        CHECK(rawAware.compatibilityText() == legacy);
        CHECK(rawAware.textEdited());
        const auto copy = state;
        REQUIRE_FALSE(state.acceptLegacyText(legacy, legacy, syntax, false));
        REQUIRE_FALSE(state.acceptLegacyText(legacy, legacy, syntax, true));
        CHECK(state.source() == raw);
        CHECK_FALSE(state.textEdited());
        REQUIRE_FALSE(state.acceptLegacyText(QStringLiteral("edited"), QStringLiteral("edited"), syntax, true));
        CHECK(state.source() == QStringLiteral("edited"));
        CHECK(state.textEdited());
        CHECK(copy.source() == raw);
        State moved(std::move(state));
        CHECK(moved.source() == state.source());
        REQUIRE_FALSE(state.editSource(raw, raw, {syntax, false, false}));
        CHECK(state.compatibilityText() == legacy);
        CHECK(moved.source() == QStringLiteral("edited"));
    }
}

TEST_CASE("Imported source text style and profile retain independent immutable authority", "[text-source][state][headless]") {
    for (const auto syntax : {Syntax::Plain, Syntax::MText}) {
        State state;
        auto input = imported(syntax, QStringLiteral("\\A2;{\\H2x;ب}\\P\\U+062A"));
        input.profile = encoded(profile());
        const auto compatibility = QStringLiteral("\\A2;ب\nت");
        REQUIRE_FALSE(state.initializeImport(input, compatibility));
        const auto original = state.imported();
        const auto rawProfile = state.profile().imported().raw;
        REQUIRE(original);
        REQUIRE(rawProfile);
        REQUIRE_FALSE(state.acceptLegacyText(compatibility, compatibility.mid(4), syntax, true));
        CHECK_FALSE(state.textEdited());
        CHECK_FALSE(state.styleEdited(QStringLiteral("legacy-alias")));
        CHECK(state.styleEdited(QStringLiteral("new-font")));
        CHECK(original->style == QStringLiteral("Original STYLE"));
        CHECK(original->compatibilityInput == compatibility);
        CHECK(original->compatibilityText == compatibility.mid(4));
        REQUIRE_FALSE(state.acceptLegacyText(compatibility.mid(4), compatibility.mid(4), syntax, false));
        CHECK(state.source() == input.source);
        REQUIRE_FALSE(state.editSource(QStringLiteral("raw-only edit"), compatibility, input.convention));
        CHECK(state.textEdited());
        CHECK(state.compatibilityText() == original->compatibilityText);
        CHECK(state.origin() == State::SourceOrigin::Native);
        CHECK(state.imported() == original);
        REQUIRE_FALSE(state.replaceProfile(profile()));
        CHECK(state.profile().authority() == Authority::Replace);
        CHECK(state.profile().imported().raw == rawProfile);
        CHECK(state.imported() == original);
        REQUIRE_FALSE(state.removeProfile());
        CHECK(state.profile().authority() == Authority::Remove);
        state.resetProfile();
        CHECK(state.profile().authority() == Authority::Untouched);
        CHECK(state.profile().imported().raw == rawProfile);
        REQUIRE_FALSE(state.editSource(input.source, compatibility, input.convention));
        CHECK_FALSE(state.textEdited()); // Restored exact imported semantics, not reimported.
        CHECK(state.initializeImport(input, compatibility).code == State::ErrorCode::AlreadyImported);
    }
}

TEST_CASE("Entity state deeply owns import buffers including borrowed and QVariant payload storage", "[text-source][state][headless][alias]") {
    QString source = QStringLiteral("ب\u200d\u00a0\ufe8f");
    QString style = QStringLiteral("Original STYLE");
    QString alias = QStringLiteral("legacy-alias");
    QString compatibility = QStringLiteral("\\A1;legacy");
    QByteArray bytes = source.toUtf8();
    auto *sourcePointer = source.data();
    auto *stylePointer = style.data();
    auto *aliasPointer = alias.data();
    auto *compatibilityPointer = compatibility.data();
    auto *bytePointer = bytes.data();
    auto input = imported(Syntax::MText);
    input.source = QString::fromRawData(source.constData(), source.size());
    input.style = QString::fromRawData(style.constData(), style.size());
    input.compatibilityStyle = QString::fromRawData(alias.constData(), alias.size());
    input.utf8 = QByteArray::fromRawData(bytes.constData(), bytes.size());
    input.profile = encoded(profile());
    auto *profilePointer = static_cast<QString *>(input.profile->front().value.data())->data();
    State state;
    REQUIRE_FALSE(state.initializeImport(input, QString::fromRawData(compatibility.constData(), compatibility.size())));
    const auto original = state.imported();
    const auto originalSource = state.source();
    const auto originalBytes = *original->utf8;
    const auto originalProfile = *state.profile().imported().raw;
    sourcePointer[0] = 'X'; stylePointer[0] = 'X'; aliasPointer[0] = 'X';
    compatibilityPointer[0] = 'X'; bytePointer[0] = 'X'; profilePointer[0] = 'X';
    CHECK(state.source() == originalSource);
    CHECK(original->source == originalSource);
    CHECK(*original->utf8 == originalBytes);
    CHECK(original->style == QStringLiteral("Original STYLE"));
    CHECK(original->compatibilityStyle == QStringLiteral("legacy-alias"));
    CHECK(original->compatibilityInput == QStringLiteral("\\A1;legacy"));
    CHECK(original->compatibilityText == QStringLiteral("legacy"));
    CHECK(*state.profile().imported().raw == originalProfile);
    input = {};
    CHECK(state.source() == originalSource);
    CHECK(state.profile().current().known());
}

TEST_CASE("Explicit-length UTF8 retains NUL and invalid sequences or rejects mismatch atomically", "[text-source][state][headless][utf8]") {
    for (const auto &bytes : {QByteArray("A\0B", 3), QByteArray("A\xFF\xC0\0B", 5), QByteArray{}}) {
        auto input = imported(Syntax::Plain, QString::fromUtf8(bytes.constData(), bytes.size()));
        input.utf8 = bytes;
        State state;
        REQUIRE_FALSE(state.initializeImport(input, input.source));
        REQUIRE(state.imported()->utf8);
        CHECK(*state.imported()->utf8 == bytes);
        CHECK(state.source() == input.source);
    }
    State state;
    initial(state, Syntax::Plain, QStringLiteral("before"), QStringLiteral("before"));
    auto input = imported(Syntax::Plain, QStringLiteral("A"));
    input.utf8 = QByteArray("A\0B", 3);
    CHECK(state.initializeImport(input, QStringLiteral("A")).code == State::ErrorCode::Utf8Mismatch);
    CHECK(state.source() == QStringLiteral("before"));
    CHECK_FALSE(state.imported());
    QString malformed;
    for (const auto unit : {0xD800, 0x0628, 0xDC00, 0x200D, 0x00A0, 0xFE8F, 0x0000}) malformed += QChar(unit);
    REQUIRE_FALSE(state.editSource(malformed, malformed, {Syntax::Plain, false, false}));
    CHECK(state.source() == malformed);
    CHECK(state.source().size() == 7);
}

TEST_CASE("Marker and payload provenance validation does not merge old and logical RTL authority", "[text-source][state][headless][negative]") {
    for (const auto marker : {Profile::RtlMarker::LegacyReversed, Profile::RtlMarker::LogicalRtl}) {
        for (const auto payload : {State::PayloadOrigin::Standalone, State::PayloadOrigin::AttributeText, State::PayloadOrigin::EmbeddedMText}) {
            auto input = imported(Syntax::MText);
            input.marker = marker;
            input.payload = payload;
            input.markerOrigin = State::MarkerOrigin::Entity;
            State state;
            REQUIRE_FALSE(state.initializeImport(input, QStringLiteral("legacy")));
            CHECK(state.imported()->marker == marker);
            CHECK(state.imported()->payload == payload);
            CHECK(state.imported()->markerOrigin == State::MarkerOrigin::Entity);
            input.markerOrigin = State::MarkerOrigin::AttributeOuter;
            State outer;
            const auto result = outer.initializeImport(input, QStringLiteral("legacy"));
            CHECK(static_cast<bool>(result) == (payload != State::PayloadOrigin::EmbeddedMText));
            CHECK(outer.initialized() == (payload == State::PayloadOrigin::EmbeddedMText));
        }
    }
    for (const auto bad : {State::MarkerOrigin::Entity, State::MarkerOrigin::AttributeOuter, static_cast<State::MarkerOrigin>(99)}) {
        State state;
        auto input = imported(Syntax::Plain);
        input.markerOrigin = bad;
        CHECK(state.initializeImport(input, QStringLiteral("legacy")).code == State::ErrorCode::InvalidProvenance);
        CHECK_FALSE(state.initialized());
    }
    auto badOrigin = imported(Syntax::Plain);
    auto badPayload = badOrigin;
    auto badMarker = badOrigin;
    auto badSyntax = badOrigin;
    badOrigin.origin = static_cast<State::SourceOrigin>(99);
    badPayload.payload = static_cast<State::PayloadOrigin>(99);
    badMarker.marker = static_cast<Profile::RtlMarker>(99);
    badSyntax.convention.syntax = static_cast<Syntax>(99);
    for (const auto &input : {badOrigin, badPayload, badMarker, badSyntax}) {
        State state;
        initial(state, Syntax::Plain, QStringLiteral("before"), QStringLiteral("before"));
        CHECK(state.initializeImport(input, QStringLiteral("legacy")));
        CHECK(state.source() == QStringLiteral("before"));
        CHECK(state.compatibilityText() == QStringLiteral("before"));
        CHECK_FALSE(state.imported());
        CHECK_FALSE(state.textEdited());
    }
}

TEST_CASE("Invalid scope and unsupported raw types cannot partially replace entity state", "[text-source][state][headless][negative]") {
    State state;
    auto input = imported(Syntax::Plain);
    input.profile = encoded(profile(Profile::Scope::StyleDefaults));
    REQUIRE_FALSE(state.initializeImport(input, QStringLiteral("legacy")));
    CHECK(state.profile().imported().status == Profile::DecodeStatus::Invalid);
    const auto snapshot = state.imported();
    const auto raw = state.profile().imported().raw;
    REQUIRE_FALSE(state.replaceProfile(profile()));
    const auto pending = state.profile().pendingEncoding();
    REQUIRE(pending);
    CHECK(state.replaceProfile(profile(Profile::Scope::StyleDefaults)).code == Profile::ErrorCode::InvalidScope);
    CHECK(state.profile().pendingEncoding() == pending);
    CHECK(state.profile().imported().raw == raw);
    CHECK(state.imported() == snapshot);
    CHECK(state.source() == input.source);
    State unsupported;
    input.profile->push_back({1004, QVariantList{QStringLiteral("borrowed?"), 7}});
    CHECK(unsupported.initializeImport(input, QStringLiteral("legacy")).code == State::ErrorCode::UnsupportedProfileType);
    CHECK_FALSE(unsupported.initialized());
    CHECK_FALSE(unsupported.imported());
    REQUIRE(input.profile);
    CHECK(input.profile->back().value.toList().size() == 2);
    input = imported(Syntax::Plain);
    input.compatibilityStyle.reset();
    CHECK(unsupported.initializeImport(input, QStringLiteral("legacy")).code == State::ErrorCode::InvalidProvenance);
    initial(unsupported, Syntax::Plain, QStringLiteral("native"), QStringLiteral("native"));
    REQUIRE_FALSE(unsupported.acceptLegacyText(QStringLiteral("edit"), QStringLiteral("edit"), Syntax::Plain, false));
    input.compatibilityStyle = QStringLiteral("legacy-alias");
    CHECK(unsupported.initializeImport(input, QStringLiteral("legacy")).code == State::ErrorCode::AlreadyEdited);
    CHECK(unsupported.source() == QStringLiteral("edit"));
    CHECK(unsupported.editSource(QStringLiteral("wrong"), QStringLiteral("wrong"), {Syntax::MText, false, false}).code == State::ErrorCode::InvalidConvention);
    CHECK(unsupported.source() == QStringLiteral("edit"));
}

TEST_CASE("Unavailable transport profiles never masquerade as absent inherited metadata", "[text-source][state][headless][transport]") {
    State absent;
    REQUIRE(absent.currentProfile().available());
    REQUIRE(absent.currentProfile().metadata);
    CHECK(absent.currentProfile().metadata->status == Profile::DecodeStatus::Absent);
    for (const auto transport : {State::ProfileTransport::DuplicateNamespace, State::ProfileTransport::UnrepresentableNamespace}) {
        auto input = imported(Syntax::MText);
        input.profileTransport = transport;
        QString diagnostic = QStringLiteral("Original raw retained in DRW sidecar");
        auto *pointer = diagnostic.data();
        input.profileDiagnostic = QString::fromRawData(diagnostic.constData(), diagnostic.size());
        State state;
        REQUIRE_FALSE(state.initializeImport(input, QStringLiteral("legacy")));
        const auto snapshot = state.imported();
        pointer[0] = 'X';
        CHECK(snapshot->profileTransport == transport);
        CHECK(snapshot->profileDiagnostic == QStringLiteral("Original raw retained in DRW sidecar"));
        CHECK_FALSE(state.currentProfile().available());
        CHECK_FALSE(state.currentProfile().metadata);
        CHECK(state.currentProfile().transport == transport);
        CHECK(state.currentProfile().diagnostic == snapshot->profileDiagnostic);
        REQUIRE_FALSE(state.editSource(QStringLiteral("edited"), QStringLiteral("edited"), {Syntax::MText, false, false}));
        CHECK_FALSE(state.currentProfile().available());
        CHECK(state.replaceProfile(profile(Profile::Scope::StyleDefaults)));
        CHECK_FALSE(state.currentProfile().available());
        REQUIRE_FALSE(state.replaceProfile(profile()));
        REQUIRE(state.currentProfile().available());
        CHECK(state.currentProfile().metadata->known());
        CHECK(state.currentProfile().diagnostic.isEmpty());
        CHECK(state.imported() == snapshot);
        state.resetProfile();
        CHECK_FALSE(state.currentProfile().available());
        CHECK(state.currentProfile().diagnostic == snapshot->profileDiagnostic);
        REQUIRE_FALSE(state.removeProfile());
        REQUIRE(state.currentProfile().available());
        CHECK(state.currentProfile().metadata->status == Profile::DecodeStatus::Absent);
        CHECK(state.imported()->profileTransport == transport);
        State copy = state;
        copy.resetProfile();
        CHECK_FALSE(copy.currentProfile().available());
        CHECK(state.currentProfile().available());
        state.resetProfile();
        CHECK_FALSE(state.currentProfile().available());
        CHECK(state.imported() == snapshot);
        State invalid;
        input.profile = encoded(profile());
        CHECK(invalid.initializeImport(input, QStringLiteral("legacy")).code == State::ErrorCode::InvalidProvenance);
        CHECK_FALSE(invalid.initialized());
        input.profile.reset(); input.profileDiagnostic.clear();
        CHECK(invalid.initializeImport(input, QStringLiteral("legacy")).code == State::ErrorCode::InvalidProvenance);
        CHECK_FALSE(invalid.initialized());
    }
    for (const auto transport : {State::ProfileTransport::Representable, static_cast<State::ProfileTransport>(99)}) {
        State state;
        auto input = imported(Syntax::Plain);
        input.profileTransport = transport;
        input.profileDiagnostic = QStringLiteral("inconsistent diagnostic");
        CHECK(state.initializeImport(input, QStringLiteral("legacy")).code == State::ErrorCode::InvalidProvenance);
        CHECK_FALSE(state.initialized());
        CHECK(state.currentProfile().available());
    }
}

TEST_CASE("Compatibility-input edits cannot disappear behind identical final legacy text", "[text-source][state][headless][compatibility-input]") {
    for (const auto syntax : {Syntax::Plain, Syntax::MText}) {
        State state;
        const auto input = imported(syntax);
        const auto before = QStringLiteral("\\A1;legacy");
        const auto after = QStringLiteral("\\A2;legacy");
        REQUIRE_FALSE(state.initializeImport(input, before));
        const auto original = state.imported();
        REQUIRE_FALSE(state.editSource(input.source, after, input.convention));
        CHECK(state.textEdited());
        CHECK(state.origin() == State::SourceOrigin::Native);
        CHECK(state.compatibilityInput() == after);
        CHECK(state.compatibilityText() == QStringLiteral("legacy"));
        CHECK(state.source() == input.source);
        CHECK(state.imported() == original);
        CHECK(original->compatibilityInput == before);
        CHECK(state.profile().authority() == Authority::Untouched);
        REQUIRE_FALSE(state.acceptLegacyText(state.compatibilityText(), state.compatibilityText(), syntax, true));
        CHECK(state.compatibilityInput() == after);
        CHECK(state.textEdited());
        REQUIRE_FALSE(state.editSource(input.source, before, input.convention));
        CHECK(state.compatibilityInput() == before);
        CHECK_FALSE(state.textEdited());
    }
}

TEST_CASE("Current compatibility input owns exact buffers independently of immutable import history", "[text-source][state][headless][compatibility-input][alias]") {
    for (const auto syntax : {Syntax::Plain, Syntax::MText}) {
        State state;
        auto input = imported(syntax);
        const auto before = QStringLiteral("\\A1;\\A2;A");
        REQUIRE_FALSE(state.initializeImport(input, before));
        CHECK(state.compatibilityInput() == before);
        State copy = state;
        QString buffer = QStringLiteral("\\A0;\\A2;B");
        buffer += QChar(0); buffer += QLatin1Char('C');
        const QString expected(buffer.constData(), buffer.size());
        auto *borrowed = buffer.data();
        REQUIRE_FALSE(state.editSource(input.source, QString::fromRawData(buffer.constData(), buffer.size()), input.convention));
        borrowed[0] = QLatin1Char('X');
        CHECK(state.compatibilityInput() == expected);
        CHECK(state.compatibilityText() == expected.mid(4));
        CHECK(state.compatibilityInput().at(state.compatibilityInput().size() - 2).unicode() == 0);
        CHECK(copy.compatibilityInput() == before);
        CHECK(state.imported() == copy.imported());
        CHECK(state.imported()->compatibilityInput == before);
        State moved(std::move(state));
        CHECK(moved.compatibilityInput() == expected);
        CHECK(state.compatibilityInput() == expected);
        REQUIRE_FALSE(state.acceptLegacyText(state.compatibilityText(), state.compatibilityText(), syntax, true));
        CHECK(state.compatibilityInput() == expected);
        REQUIRE_FALSE(state.replaceProfile(profile()));
        REQUIRE_FALSE(state.removeProfile());
        state.resetProfile();
        CHECK(state.compatibilityInput() == expected);
        auto wrong = input.convention;
        wrong.syntax = syntax == Syntax::Plain ? Syntax::MText : Syntax::Plain;
        CHECK(state.editSource(input.source, before, wrong).code == State::ErrorCode::InvalidConvention);
        CHECK(state.compatibilityInput() == expected);
        REQUIRE_FALSE(state.editSource(input.source, before, input.convention));
        CHECK(state.compatibilityInput() == before);
        CHECK(moved.compatibilityInput() == expected);
        CHECK_FALSE(state.textEdited());
        CHECK(moved.textEdited());
        State nullInput;
        REQUIRE_FALSE(nullInput.initializeImport(input, QString{}));
        CHECK(nullInput.compatibilityInput().isNull());
        REQUIRE_FALSE(nullInput.editSource(input.source, QStringLiteral(""), input.convention));
        CHECK_FALSE(nullInput.compatibilityInput().isNull());
        CHECK(nullInput.textEdited());
        CHECK(nullInput.imported()->compatibilityInput.isNull());
    }
}

#ifndef LC_TEXT_STATE_ONLY
namespace {
RS_TextData textData(const QString &text) {
    return {RS_Vector(1, 2), RS_Vector(1, 2), 9, 1, RS_TextData::VABaseline, RS_TextData::HALeft,
            RS_TextData::None, text, QString{}, 0, RS2::NoUpdate};
}
RS_MTextData mtextData(const QString &text) {
    return {RS_Vector(1, 2), 9, 100, RS_MTextData::VATop, RS_MTextData::HALeft,
            RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1, text, QString{}, 0, RS2::NoUpdate};
}
template<typename Entity> void unchanged(Entity &entity) {
    const auto raw = entity.getCanonicalText();
    const auto compatibility = entity.getText();
    const auto compatibilityInput = entity.getTextState().compatibilityInput();
    const auto provenance = entity.getTextState().imported();
    const auto profileRaw = entity.getTextProfile().imported().raw;
    const auto alignment = entity.getVAlign();
    for (int i = 0; i != 3; ++i) {
        entity.setText(entity.getText());
        entity.update(); // Empty legacy style: no font resource or GUI dependency.
        CHECK(entity.getCanonicalText() == raw);
        CHECK(entity.getText() == compatibility);
        CHECK(entity.getTextState().compatibilityInput() == compatibilityInput);
        CHECK(entity.getVAlign() == alignment);
        CHECK(entity.getTextState().imported() == provenance);
        CHECK(entity.getTextProfile().imported().raw == profileRaw);
        CHECK_FALSE(entity.getTextStateError());
    }
    std::unique_ptr<RS_Entity> clone(entity.clone());
    const auto *typed = dynamic_cast<const Entity *>(clone.get());
    REQUIRE(typed);
    CHECK(typed->getCanonicalText() == raw);
    CHECK(typed->getTextState().compatibilityInput() == compatibilityInput);
    CHECK(typed->getTextState().imported() == provenance);
    Entity reconstructed(nullptr, entity.getData());
    CHECK(reconstructed.getCanonicalText() == raw);
    CHECK(reconstructed.getText() == compatibility);
    CHECK(reconstructed.getTextState().compatibilityInput() == compatibilityInput);
    CHECK(reconstructed.getVAlign() == alignment);
    CHECK(reconstructed.getTextState().imported() == provenance);
}
template<typename Entity> void importedEntity(Entity &entity, Syntax syntax, State::PayloadOrigin payload, Profile::RtlMarker marker) {
    auto input = imported(syntax, QStringLiteral("\\A1;{\\H2x;ب}\\U+062A"));
    input.compatibilityStyle.reset(); // Host captures the actual resolved legacy style.
    input.payload = payload;
    input.marker = marker;
    input.markerOrigin = payload == State::PayloadOrigin::EmbeddedMText ? State::MarkerOrigin::AttributeOuter : State::MarkerOrigin::Entity;
    input.profile = encoded(profile());
    const auto compatibility = QStringLiteral("\\A1;بت");
    REQUIRE_FALSE(entity.importText(input, compatibility));
    CHECK(entity.getCanonicalText() == input.source);
    CHECK(entity.getText() == compatibility.mid(4));
    CHECK_FALSE(entity.getTextState().textEdited());
    CHECK_FALSE(entity.getTextState().styleEdited(entity.getStyle()));
    CHECK(entity.getTextState().imported()->style == input.style);
    CHECK(entity.getTextState().imported()->payload == payload);
    CHECK(entity.getTextState().imported()->marker == marker);
    CHECK(entity.getTextProfile().current().known());
    CHECK(entity.getTextProfile().authority() == Authority::Untouched);
    unchanged(entity);
    const auto original = entity.getTextState().imported();
    entity.setStyle(QStringLiteral("new-style"));
    CHECK(entity.getTextState().styleEdited(entity.getStyle()));
    CHECK(original->style == input.style);
    auto data = entity.getData();
    data.text = QStringLiteral("copied data edit");
    Entity edited(nullptr, data);
    CHECK(edited.getCanonicalText() == data.text);
    CHECK(edited.getTextState().textEdited());
    CHECK(edited.getTextState().origin() == State::SourceOrigin::Native);
    CHECK(edited.getTextState().imported() == original);
    CHECK(entity.getCanonicalText() == input.source);
    REQUIRE_FALSE(entity.setCanonicalText(QStringLiteral("raw-only"), compatibility, input.convention));
    CHECK(entity.getText() == compatibility.mid(4));
    CHECK(entity.getCanonicalText() == QStringLiteral("raw-only"));
    CHECK(entity.getTextState().textEdited());
    CHECK(entity.getTextState().imported() == original);
    const auto before = entity.getData();
    auto wrong = input.convention;
    wrong.syntax = syntax == Syntax::Plain ? Syntax::MText : Syntax::Plain;
    CHECK(entity.setCanonicalText(QStringLiteral("wrong"), QStringLiteral("wrong"), wrong).code == State::ErrorCode::InvalidConvention);
    CHECK(entity.getText() == before.text);
    CHECK(entity.getCanonicalText() == before.textState.source());
    CHECK(entity.getTextState().imported() == original);
    CHECK(entity.replaceTextProfile(profile(Profile::Scope::StyleDefaults)).code == Profile::ErrorCode::InvalidScope);
    CHECK(entity.getTextProfile().authority() == Authority::Untouched);
    CHECK(entity.importText(input, compatibility).code == State::ErrorCode::AlreadyImported);
}
} // namespace

TEST_CASE("TEXT and MTEXT native constructors preserve alignment raw source through no-op and copied-data edits", "[text-source][entity]") {
    const auto raw = QStringLiteral("\\A1;\\A2;ب\u200d\u00a0\ufe8f");
    RS_Text text(nullptr, textData(raw));
    CHECK(text.getVAlign() == RS_TextData::VAMiddle);
    CHECK(text.getCanonicalText() == raw);
    CHECK(text.getText() == raw.mid(4));
    unchanged(text);
    RS_MText mtext(nullptr, mtextData(raw));
    CHECK(mtext.getVAlign() == RS_MTextData::VAMiddle);
    CHECK(mtext.getCanonicalText() == raw);
    CHECK(mtext.getText() == raw.mid(4));
    unchanged(mtext);
    auto data = text.getData(); data.text = QStringLiteral("new");
    RS_Text changed(nullptr, data);
    CHECK(changed.getCanonicalText() == QStringLiteral("new"));
    CHECK(changed.getTextState().textEdited());
    CHECK(text.getCanonicalText() == raw);
}

TEST_CASE("Entity import APIs retain standalone attribute and embedded source provenance without activating profiles", "[text-source][entity]") {
    for (const auto marker : {Profile::RtlMarker::LegacyReversed, Profile::RtlMarker::LogicalRtl}) {
        RS_Text text(nullptr, textData(QStringLiteral("before")));
        importedEntity(text, Syntax::Plain, State::PayloadOrigin::Standalone, marker);
        RS_Text attribute(nullptr, textData(QStringLiteral("before")));
        importedEntity(attribute, Syntax::Plain, State::PayloadOrigin::AttributeText, marker);
        RS_MText mtext(nullptr, mtextData(QStringLiteral("before")));
        importedEntity(mtext, Syntax::MText, State::PayloadOrigin::Standalone, marker);
        RS_MText embedded(nullptr, mtextData(QStringLiteral("before")));
        importedEntity(embedded, Syntax::MText, State::PayloadOrigin::EmbeddedMText, marker);
    }
}

TEST_CASE("Raw-aware entity edits consume the explicit pre-alignment input stage once", "[text-source][entity][alignment]") {
    const auto raw = QStringLiteral("\\A1;\\A2;ب");
    auto check = [&](auto &entity, Syntax syntax, auto middle) {
        const State::Convention convention{syntax, false, false};
        REQUIRE_FALSE(entity.setCanonicalText(raw, raw, convention));
        CHECK(entity.getCanonicalText() == raw);
        CHECK(entity.getText() == raw.mid(4));
        CHECK(entity.getVAlign() == middle);
        CHECK_FALSE(entity.getTextState().textEdited());
        REQUIRE_FALSE(entity.setCanonicalText(QStringLiteral("raw-only edit"), raw, convention));
        CHECK(entity.getCanonicalText() == QStringLiteral("raw-only edit"));
        CHECK(entity.getText() == raw.mid(4));
        CHECK(entity.getVAlign() == middle);
        CHECK(entity.getTextState().textEdited());
    };
    RS_Text text(nullptr, textData(raw));
    check(text, Syntax::Plain, RS_TextData::VAMiddle);
    RS_MText mtext(nullptr, mtextData(raw));
    check(mtext, Syntax::MText, RS_MTextData::VAMiddle);
}

TEST_CASE("Preconstructed data import consumes initial alignment exactly once and owns public text buffers", "[text-source][entity][alias]") {
    auto input = imported(Syntax::MText, QStringLiteral("raw\\U+0628"));
    QString compatibility = QStringLiteral("\\A0;ب");
    auto *pointer = compatibility.data();
    auto data = mtextData(QString::fromRawData(compatibility.constData(), compatibility.size()));
    REQUIRE_FALSE(data.textState.initializeImport(input, data.text));
    RS_MText entity(nullptr, data);
    pointer[4] = 'X';
    CHECK(entity.getText() == QStringLiteral("ب"));
    CHECK(entity.getVAlign() == RS_MTextData::VABottom);
    CHECK(entity.getCanonicalText() == input.source);
    CHECK_FALSE(entity.getTextState().textEdited());
    unchanged(entity);
    QString native = QStringLiteral("native");
    auto *nativePointer = native.data();
    RS_Text text(nullptr, textData(QString::fromRawData(native.constData(), native.size())));
    nativePointer[0] = 'X';
    CHECK(text.getText() == QStringLiteral("native"));
    CHECK(text.getCanonicalText() == QStringLiteral("native"));
    QString next = QStringLiteral("edited");
    auto *nextPointer = next.data();
    text.setText(QString::fromRawData(next.constData(), next.size()));
    nextPointer[0] = 'X';
    CHECK(text.getText() == QStringLiteral("edited"));
    CHECK(text.getCanonicalText() == QStringLiteral("edited"));
    auto changedData = data;
    changedData.text = QStringLiteral("modified before constructor");
    RS_MText changed(nullptr, changedData);
    CHECK(changed.getCanonicalText() == changedData.text);
    CHECK(changed.getTextState().textEdited());
    CHECK(changed.getTextState().imported() == data.textState.imported());
}

TEST_CASE("Entity accessors distinguish unavailable transport profiles and explicit edit authority", "[text-source][entity][transport]") {
    RS_Text text(nullptr, textData(QStringLiteral("before")));
    RS_MText mtext(nullptr, mtextData(QStringLiteral("before")));
    auto check = [](auto &entity, Syntax syntax) {
        auto input = imported(syntax);
        input.compatibilityStyle.reset();
        input.profileTransport = State::ProfileTransport::DuplicateNamespace;
        input.profileDiagnostic = QStringLiteral("Duplicate namespace retained in transport");
        REQUIRE_FALSE(entity.importText(input, QStringLiteral("legacy")));
        const auto original = entity.getTextState().imported();
        CHECK_FALSE(entity.getCurrentTextProfile().available());
        CHECK_FALSE(entity.getCurrentTextProfile().metadata);
        entity.setText(entity.getText());
        CHECK_FALSE(entity.getCurrentTextProfile().available());
        CHECK(entity.replaceTextProfile(profile(Profile::Scope::StyleDefaults)));
        CHECK_FALSE(entity.getCurrentTextProfile().available());
        REQUIRE_FALSE(entity.replaceTextProfile(profile()));
        REQUIRE(entity.getCurrentTextProfile().available());
        CHECK(entity.getCurrentTextProfile().metadata->known());
        entity.resetTextProfile();
        CHECK_FALSE(entity.getCurrentTextProfile().available());
        REQUIRE_FALSE(entity.removeTextProfile());
        REQUIRE(entity.getCurrentTextProfile().available());
        CHECK(entity.getCurrentTextProfile().metadata->status == Profile::DecodeStatus::Absent);
        entity.resetTextProfile();
        CHECK_FALSE(entity.getCurrentTextProfile().available());
        CHECK(entity.getTextState().imported() == original);
        CHECK(original->profileTransport == State::ProfileTransport::DuplicateNamespace);
        CHECK(original->profileDiagnostic == input.profileDiagnostic);
    };
    check(text, Syntax::Plain);
    check(mtext, Syntax::MText);
}

TEST_CASE("Container and block clones release partial children on failure",
          "[text-source][clone][exception-safety]") {
    struct CloneLine final : RS_Line {
        CloneLine(RS_EntityContainer* parent, int& made, int& destroyed, bool fail = false)
            : RS_Line(parent, {0,0}, {1,1}), made(made), destroyed(destroyed), fail(fail) {}
        ~CloneLine() override { if (isCopy) ++destroyed; }
        RS_Entity* clone() const override {
            if (fail) throw std::bad_alloc();
            auto copy = std::make_unique<CloneLine>(*this);
            copy->isCopy = true;
            ++made;
            return copy.release();
        }
        int& made;
        int& destroyed;
        bool fail;
        bool isCopy = false;
    };
    struct FailingDerived final : RS_EntityContainer {
        explicit FailingDerived(RS_EntityContainer* parent) : RS_EntityContainer(parent) {}
        FailingDerived(const FailingDerived& other) : RS_EntityContainer(other) { throw std::bad_alloc(); }
        RS_Entity* clone() const override { return new FailingDerived(*this); }
    };
    int made = 0, destroyed = 0;
    SECTION("derived copy fails after its base has cloned children") {
        RS_EntityContainer source;
        source.addEntity(new CloneLine(&source, made, destroyed));
        auto nested = std::make_unique<FailingDerived>(&source);
        nested->addEntity(new CloneLine(nested.get(), made, destroyed));
        source.addEntity(nested.get()); nested.release();
        CHECK_THROWS_AS(source.clone(), std::bad_alloc);
        CHECK(made == 2);
        CHECK(destroyed == 2);
        CHECK(source.count() == 2);
    }
    SECTION("borrowed children remain borrowed") {
        CloneLine child(nullptr, made, destroyed);
        RS_EntityContainer source(nullptr, false);
        source.addEntity(&child);
        auto copy = std::unique_ptr<RS_EntityContainer>(static_cast<RS_EntityContainer*>(source.clone()));
        REQUIRE(copy);
        CHECK(copy->entityAt(0) == &child);
        CHECK(child.getParent() == nullptr);
        CHECK(made == 0);
        CHECK(destroyed == 0);
    }
    SECTION("owning container copy") {
        RS_EntityContainer source;
        source.addEntity(new CloneLine(&source, made, destroyed));
        source.addEntity(new CloneLine(&source, made, destroyed, true));
        CHECK_THROWS_AS(source.clone(), std::bad_alloc);
        CHECK(made == 1);
        CHECK(destroyed == 1);
        CHECK(source.count() == 2);
    }
    SECTION("block copy") {
        RS_Block source{nullptr, RS_BlockData{QStringLiteral("test"), {0,0}, false}};
        source.addEntity(new CloneLine(&source, made, destroyed));
        source.addEntity(new CloneLine(&source, made, destroyed, true));
        CHECK_THROWS_AS(source.clone(), std::bad_alloc);
        CHECK(made == 1);
        CHECK(destroyed == 1);
        CHECK(source.count() == 2);
    }
}

TEST_CASE("Retained glyph snapshots share a transactional work budget",
          "[text-source][mtext][owned-glyph-source][budget]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    RS_MTextData data{{2,3}, 9., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
        RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
        QStringLiteral("AB\\P\\S1^2;C"), QStringLiteral("standard"), 0., RS2::Update};
    RS_MText source(nullptr, data);
    using Budget=RS_MText::RetainedGlyphBudget;
    const Budget initial;
    Budget probe=initial;
    REQUIRE(source.cloneWithOwnedGlyphSourcesTranslated({1,2},1.,probe));
    const Budget cost{initial.nodes-probe.nodes, initial.textUnits-probe.textUnits,
                      initial.previewBytes-probe.previewBytes, initial.lookupWork-probe.lookupWork};
    REQUIRE(cost.nodes>0); REQUIRE(cost.textUnits>0); REQUIRE(cost.lookupWork>0);
    Budget exact=cost;
    REQUIRE(source.cloneWithOwnedGlyphSourcesTranslated({1,2},1.,exact));
    CHECK(exact.nodes==0); CHECK(exact.textUnits==0);
    CHECK(exact.previewBytes==0); CHECK(exact.lookupWork==0);
    for (int field=0; field<4; ++field) {
        Budget insufficient=cost;
        std::size_t* values[]{&insufficient.nodes,&insufficient.textUnits,
                              &insufficient.previewBytes,&insufficient.lookupWork};
        if (!*values[field]) continue;
        --*values[field];
        const Budget before=insufficient;
        CHECK_FALSE(source.cloneWithOwnedGlyphSourcesTranslated({1,2},1.,insufficient));
        CHECK(insufficient.nodes==before.nodes); CHECK(insufficient.textUnits==before.textUnits);
        CHECK(insufficient.previewBytes==before.previewBytes); CHECK(insufficient.lookupWork==before.lookupWork);
    }
    Budget two{cost.nodes*2,cost.textUnits*2,cost.previewBytes*2,cost.lookupWork*2};
    REQUIRE(source.cloneWithOwnedGlyphSourcesTranslated({1,2},1.,two));
    REQUIRE(source.cloneWithOwnedGlyphSourcesTranslated({1,2},1.,two));
    CHECK(two.nodes==0); CHECK(two.textUnits==0); CHECK(two.lookupWork==0);
    Budget rollback=cost;
    CHECK_FALSE(source.cloneWithOwnedGlyphSourcesTranslated({1e308,1e308},1.,rollback));
    CHECK(rollback.nodes==cost.nodes); CHECK(rollback.textUnits==cost.textUnits);
    CHECK(rollback.previewBytes==cost.previewBytes); CHECK(rollback.lookupWork==cost.lookupWork);
}

TEST_CASE("Aligned retained dimensions stage multiple independently owned labels",
          "[text-source][dimension][aligned][retained-translation][multiple-labels]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    std::unique_ptr<RS_DimAligned> staged;
    std::vector<RS_Vector> originalPositions;
    {
        lc::test::SourceFonts fonts;
        RS_Graphic graphic; graphic.initForNewDocument();
        RS_DimensionData data;
        data.definitionPoint={0,3}; data.middleOfText={5,3};
        data.style=QStringLiteral("Standard"); data.text=QStringLiteral("AB");
        RS_DimAligned source(&graphic,data,{{0,0},{10,0}});
        source.setLayer(static_cast<RS_Layer*>(nullptr));
        source.update();
        RS_MTextData extraData{{15,4}, 3., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
            RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
            QStringLiteral("C\\S1^2;D"), QStringLiteral("standard"), 0., RS2::Update};
        auto* extra=new RS_MText(&source,extraData);
        extra->setLayer(static_cast<RS_Layer*>(nullptr));
        source.addEntity(extra);
        for (const auto* child:source)
            if (const auto* text=dynamic_cast<const RS_MText*>(child))
                originalPositions.push_back(text->getInsertionPoint());
        REQUIRE(originalPositions.size()==2);
        staged=source.cloneRetainedTranslated({4,8}); REQUIRE(staged);
        std::size_t index=0;
        for (const auto* child:*staged) if (const auto* text=dynamic_cast<const RS_MText*>(child)) {
            REQUIRE(index<originalPositions.size());
            CHECK(text->getInsertionPoint()==originalPositions[index++]+RS_Vector(4,8));
            CHECK(text->getParent()==staged.get());
        }
        CHECK(index==2);
        // Malformed owners can alias the same direct child. Replace one slot
        // temporarily, then restore it before destruction to avoid double-delete.
        auto firstSlot=source.end(), secondSlot=source.end();
        for (auto it=source.begin();it!=source.end();++it) if (dynamic_cast<RS_MText*>(*it)) {
            if (firstSlot==source.end()) firstSlot=it; else { secondSlot=it; break; }
        }
        REQUIRE(firstSlot!=source.end()); REQUIRE(secondSlot!=source.end());
        auto*& aliased=*secondSlot;
        struct RestoreSlot { RS_Entity*& slot; RS_Entity* saved; ~RestoreSlot() { slot=saved; } } restore{aliased,aliased};
        aliased=*firstSlot;
        CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
        CHECK(*firstSlot==aliased);
    }
    std::size_t labels=0, glyphs=0;
    for (auto* child:*staged) if (auto* text=dynamic_cast<RS_MText*>(child)) {
        ++labels;
        std::vector<RS_Entity*> pending{text};
        while (!pending.empty()) {
            auto* entity=pending.back(); pending.pop_back();
            if (auto* glyph=dynamic_cast<RS_Insert*>(entity)) {
                REQUIRE(glyph->getData().blockSource);
                REQUIRE(glyph->getBlockForInsert());
                ++glyphs;
            }
            if (auto* container=dynamic_cast<RS_EntityContainer*>(entity))
                for (auto* nested:*container) if (nested) pending.push_back(nested);
        }
    }
    CHECK(labels==2); CHECK(glyphs>=3);
}

TEST_CASE("Aligned dimensions share transactional staging work across a batch",
          "[text-source][dimension][aligned][retained-translation][batch-budget]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    RS_Graphic graphic; graphic.initForNewDocument();
    RS_DimensionData data;
    data.definitionPoint={0,3}; data.middleOfText={5,3};
    data.style=QStringLiteral("Standard"); data.text=QStringLiteral("AB\\P\\S1^2;C");
    data.m_dimStyleOverride=std::make_unique<LC_DimStyle>();
    data.m_dimStyleOverride->extensionLine()->setLineTypeFirst("Dash");
    RS_DimAligned source(&graphic,data,{{0,0},{10,0}});
    source.setLayer(static_cast<RS_Layer*>(nullptr)); source.update();
    REQUIRE(source.count()>0);
    using Budget=RS_DimAligned::RetainedDimensionBudget;
    const Budget initial;
    Budget remaining=initial;
    auto first=source.cloneRetainedTranslated({4,8},remaining); REQUIRE(first);
    const Budget cost{initial.dimensions-remaining.dimensions, initial.nodes-remaining.nodes,
        initial.arrowVertices-remaining.arrowVertices, initial.styleUnits-remaining.styleUnits,
        initial.glyphNodes-remaining.glyphNodes, initial.glyphTextUnits-remaining.glyphTextUnits,
        initial.glyphPreviewBytes-remaining.glyphPreviewBytes, initial.glyphLookupWork-remaining.glyphLookupWork};
    CHECK(cost.dimensions==1); REQUIRE(cost.nodes>0); REQUIRE(cost.arrowVertices>0);
    REQUIRE(cost.styleUnits>0); REQUIRE(cost.glyphNodes>0); REQUIRE(cost.glyphTextUnits>0);
    REQUIRE(cost.glyphLookupWork>0);
    Budget exact=cost;
    REQUIRE(source.cloneRetainedTranslated({4,8},exact));
    CHECK(exact.dimensions==0); CHECK(exact.nodes==0); CHECK(exact.arrowVertices==0);
    CHECK(exact.styleUnits==0); CHECK(exact.glyphNodes==0); CHECK(exact.glyphTextUnits==0);
    CHECK(exact.glyphPreviewBytes==0); CHECK(exact.glyphLookupWork==0);
    for (int field=0; field<8; ++field) {
        Budget insufficient=cost;
        std::size_t* values[]{&insufficient.dimensions,&insufficient.nodes,&insufficient.arrowVertices,
            &insufficient.styleUnits,&insufficient.glyphNodes,&insufficient.glyphTextUnits,
            &insufficient.glyphPreviewBytes,&insufficient.glyphLookupWork};
        if (!*values[field]) continue;
        --*values[field];
        const auto before=insufficient;
        CHECK_FALSE(source.cloneRetainedTranslated({4,8},insufficient));
        CHECK(insufficient.dimensions==before.dimensions); CHECK(insufficient.nodes==before.nodes);
        CHECK(insufficient.arrowVertices==before.arrowVertices); CHECK(insufficient.styleUnits==before.styleUnits);
        CHECK(insufficient.glyphNodes==before.glyphNodes); CHECK(insufficient.glyphTextUnits==before.glyphTextUnits);
        CHECK(insufficient.glyphPreviewBytes==before.glyphPreviewBytes); CHECK(insufficient.glyphLookupWork==before.glyphLookupWork);
    }
    RS_DimAligned second(&graphic,data,{{0,0},{10,0}});
    second.setLayer(static_cast<RS_Layer*>(nullptr)); second.update();
    const std::array<std::size_t Budget::*,8> fields{
        &Budget::dimensions,&Budget::nodes,&Budget::arrowVertices,&Budget::styleUnits,
        &Budget::glyphNodes,&Budget::glyphTextUnits,&Budget::glyphPreviewBytes,&Budget::glyphLookupWork};
    Budget secondRemaining=initial;
    REQUIRE(second.cloneRetainedTranslated({4,8},secondRemaining));
    for (auto field:fields) CHECK(initial.*field-secondRemaining.*field==cost.*field);
    Budget shared{2,cost.nodes*2,cost.arrowVertices*2,cost.styleUnits*2,cost.glyphNodes*2,
        cost.glyphTextUnits*2,cost.glyphPreviewBytes*2,cost.glyphLookupWork*2};
    REQUIRE(source.cloneRetainedTranslated({4,8},shared));
    REQUIRE(second.cloneRetainedTranslated({4,8},shared));
    for (auto field:fields) CHECK(shared.*field==0);
    for (auto exhausted:fields) {
        if (!(cost.*exhausted)) continue;
        Budget limited{2,cost.nodes*2,cost.arrowVertices*2,cost.styleUnits*2,cost.glyphNodes*2,
            cost.glyphTextUnits*2,cost.glyphPreviewBytes*2,cost.glyphLookupWork*2};
        --(limited.*exhausted);
        auto accepted=source.cloneRetainedTranslated({4,8},limited); REQUIRE(accepted);
        const auto before=limited;
        CHECK_FALSE(second.cloneRetainedTranslated({4,8},limited));
        for (auto field:fields) CHECK(limited.*field==before.*field);
        CHECK(accepted->getDefinitionPoint()==RS_Vector(4,11));
    }
    CHECK(source.getDefinitionPoint()==RS_Vector(0,3));
    CHECK(second.getDefinitionPoint()==RS_Vector(0,3));
    CHECK(first->getDefinitionPoint()==RS_Vector(4,11));
}

TEST_CASE("Aligned dimension staging charges no absent glyph or arrow work",
          "[text-source][dimension][aligned][retained-translation][batch-budget][empty]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    RS_DimensionData data;
    data.definitionPoint={0,3}; data.middleOfText={5,3};
    data.style=QStringLiteral("Standard");
    for (const bool empty : {false,true}) {
        CAPTURE(empty);
        RS_DimAligned source(nullptr,data,{{0,0},{10,0}});
        source.setLayer(static_cast<RS_Layer*>(nullptr));
        auto* line=new RS_Line(&source, RS_Vector{0,0}, RS_Vector{10,0});
        line->setLayer(static_cast<RS_Layer*>(nullptr));
        source.addEntity(line);
        REQUIRE(source.hasValidBorders());
        if (empty) {
            // Retained stale borders are permitted independently of the
            // visible child tree; removing the child must not recompute them.
            source.setAutoUpdateBorders(false);
            REQUIRE(source.removeEntity(line));
            REQUIRE(source.hasValidBorders());
        }
        const auto oldMin=source.getMin(), oldMax=source.getMax();
        RS_DimAligned::RetainedDimensionBudget budget;
        budget.dimensions=1;
        budget.nodes=empty ? 0 : 1;
        budget.arrowVertices=0;
        budget.styleUnits=static_cast<std::size_t>(data.style.size()+data.text.size());
        budget.glyphNodes=budget.glyphTextUnits=budget.glyphPreviewBytes=budget.glyphLookupWork=0;
        auto result=source.cloneRetainedTranslated({4,8},budget);
        REQUIRE(result);
        CHECK(result->count()==(empty ? 0u : 1u));
        CHECK(result->getMin()==oldMin+RS_Vector(4,8));
        CHECK(result->getMax()==oldMax+RS_Vector(4,8));
        CHECK(source.getMin()==oldMin); CHECK(source.getMax()==oldMax);
        CHECK(budget.dimensions==0); CHECK(budget.nodes==0); CHECK(budget.arrowVertices==0);
        CHECK(budget.styleUnits==0); CHECK(budget.glyphNodes==0); CHECK(budget.glyphTextUnits==0);
        CHECK(budget.glyphPreviewBytes==0); CHECK(budget.glyphLookupWork==0);
        CHECK_FALSE(source.cloneRetainedTranslated({4,8},budget));
        CHECK(budget.dimensions==0); CHECK(budget.nodes==0);
    }
}

TEST_CASE("Aligned labels share preview work and refuse the combined excess atomically",
          "[text-source][dimension][aligned][retained-translation][budget]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    RS_BlockList firstFont(true), secondFont(true);
    RS_Graphic graphic; graphic.initForNewDocument();
    RS_DimensionData data;
    data.definitionPoint={0,3}; data.middleOfText={5,3};
    data.style=QStringLiteral("Standard"); data.text=QStringLiteral("A");
    RS_DimAligned source(&graphic,data,{{0,0},{10,0}});
    source.setLayer(static_cast<RS_Layer*>(nullptr)); source.update();
    RS_MText* first=nullptr;
    for (auto* child:source) if ((first=dynamic_cast<RS_MText*>(child))) break;
    REQUIRE(first);
    auto* second=static_cast<RS_MText*>(first->clone());
    second->setParent(&source); source.addEntity(second);
    const auto attachPreview=[](RS_MText& text,RS_BlockList& list) {
        std::vector<RS_Entity*> pending{&text};
        while (!pending.empty()) {
            auto* entity=pending.back(); pending.pop_back();
            if (auto* glyph=dynamic_cast<RS_Insert*>(entity)) {
                const auto* original=glyph->getBlockForInsert();
                if (!original) return false;
                std::unique_ptr<RS_Entity> clone(original->clone());
                auto* block=dynamic_cast<RS_Block*>(clone.get());
                if (!block) return false;
                block->setParent(nullptr); block->setGraphicView(nullptr);
                block->setPreviewData(std::vector<std::uint8_t>(4 * 1024 * 1024 + 1,42));
                if (!list.add(block,false)) { clone.release(); return false; }
                clone.release(); glyph->rebindExplicitBlockSource(list);
                return glyph->getBlockForInsert()==block;
            }
            if (auto* container=dynamic_cast<RS_EntityContainer*>(entity))
                for (auto* child:*container) if (child) pending.push_back(child);
        }
        return false;
    };
    REQUIRE(attachPreview(*first,firstFont)); REQUIRE(attachPreview(*second,secondFont));
    using Budget=RS_MText::RetainedGlyphBudget;
    Budget probe;
    REQUIRE(first->cloneWithOwnedGlyphSourcesTranslated({4,8},1.,probe));
    const std::size_t bytes=Budget{}.previewBytes-probe.previewBytes;
    REQUIRE(bytes>4 * 1024 * 1024);
    Budget exact; exact.previewBytes=bytes;
    REQUIRE(first->cloneWithOwnedGlyphSourcesTranslated({4,8},1.,exact));
    CHECK(exact.previewBytes==0);
    Budget tooSmall; tooSmall.previewBytes=bytes-1;
    CHECK_FALSE(first->cloneWithOwnedGlyphSourcesTranslated({4,8},1.,tooSmall));
    CHECK(tooSmall.previewBytes==bytes-1);
    Budget combined;
    REQUIRE(first->cloneWithOwnedGlyphSourcesTranslated({4,8},1.,combined));
    const auto afterFirst=combined;
    CHECK_FALSE(second->cloneWithOwnedGlyphSourcesTranslated({4,8},1.,combined));
    CHECK(combined.nodes==afterFirst.nodes); CHECK(combined.textUnits==afterFirst.textUnits);
    CHECK(combined.previewBytes==afterFirst.previewBytes); CHECK(combined.lookupWork==afterFirst.lookupWork);
    // A batch of separate dimensions must share the same preview-byte cap.
    RS_BlockList leftFont(true), rightFont(true);
    RS_DimAligned left(&graphic,data,{{0,0},{10,0}}), right(&graphic,data,{{0,0},{10,0}});
    left.setLayer(static_cast<RS_Layer*>(nullptr)); right.setLayer(static_cast<RS_Layer*>(nullptr));
    left.update(); right.update();
    RS_MText *leftText=nullptr, *rightText=nullptr;
    for (auto* child:left) if ((leftText=dynamic_cast<RS_MText*>(child))) break;
    for (auto* child:right) if ((rightText=dynamic_cast<RS_MText*>(child))) break;
    REQUIRE(leftText); REQUIRE(rightText);
    REQUIRE(attachPreview(*leftText,leftFont)); REQUIRE(attachPreview(*rightText,rightFont));
    RS_DimAligned::RetainedDimensionBudget batch;
    auto leftCopy=left.cloneRetainedTranslated({4,8},batch); REQUIRE(leftCopy);
    const auto afterLeft=batch;
    CHECK_FALSE(right.cloneRetainedTranslated({4,8},batch));
    CHECK(batch.dimensions==afterLeft.dimensions); CHECK(batch.nodes==afterLeft.nodes);
    CHECK(batch.arrowVertices==afterLeft.arrowVertices); CHECK(batch.styleUnits==afterLeft.styleUnits);
    CHECK(batch.glyphNodes==afterLeft.glyphNodes); CHECK(batch.glyphTextUnits==afterLeft.glyphTextUnits);
    CHECK(batch.glyphPreviewBytes==afterLeft.glyphPreviewBytes); CHECK(batch.glyphLookupWork==afterLeft.glyphLookupWork);
    CHECK(leftCopy->getDefinitionPoint()==left.getDefinitionPoint()+RS_Vector(4,8));
    REQUIRE(right.cloneRetainedTranslated({4,8}));
    const auto oldCount=source.count(); const auto oldMin=source.getMin(),oldMax=source.getMax();
    const auto oldFirst=first->getInsertionPoint(),oldSecond=second->getInsertionPoint();
    const auto oldDefinition=source.getDefinitionPoint();
    CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
    CHECK(source.count()==oldCount); CHECK(source.getMin()==oldMin); CHECK(source.getMax()==oldMax);
    CHECK(source.getDefinitionPoint()==oldDefinition);
    CHECK(first->getInsertionPoint()==oldFirst); CHECK(second->getInsertionPoint()==oldSecond);
    REQUIRE(first->cloneWithOwnedGlyphSourcesTranslated({4,8},1.));
    REQUIRE(second->cloneWithOwnedGlyphSourcesTranslated({4,8},1.));
    REQUIRE(firstFont.at(0)); REQUIRE(secondFont.at(0));
    firstFont.at(0)->setPreviewData({}); secondFont.at(0)->setPreviewData({});
    auto accepted=source.cloneRetainedTranslated({4,8}); REQUIRE(accepted);
    CHECK(accepted->count()==oldCount);
    CHECK(accepted->getDefinitionPoint()==oldDefinition+RS_Vector(4,8));
}

TEST_CASE("MText retained glyph snapshots outlive their original font sources",
          "[text-source][mtext][owned-glyph-source]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    std::unique_ptr<RS_MText> frozen;
    std::unique_ptr<RS_Entity> extracted;
    RS_BlockList* oldSource = nullptr;
    {
        RS_BlockList local(true);
        RS_EntityContainer sourceParent;
        RS_MTextData data{{2,3}, 9., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
            RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
            QStringLiteral("AB\\P\\S1^2;C"), QStringLiteral("standard"), 0., RS2::Update};
        RS_MText original{&sourceParent, data};
        std::vector<RS_Entity*> pending{&original};
        std::size_t glyphCount = 0;
        while (!pending.empty()) {
            auto* entity = pending.back(); pending.pop_back();
            if (auto* glyph = dynamic_cast<RS_Insert*>(entity)) {
                auto* block = glyph->getBlockForInsert(); REQUIRE(block);
                if (!local.find(block->getName())) {
                    auto copy = std::unique_ptr<RS_Entity>(block->clone());
                    auto* cloned = dynamic_cast<RS_Block*>(copy.get()); REQUIRE(cloned);
                    cloned->setParent(nullptr); cloned->setGraphicView(nullptr);
                    REQUIRE(local.add(cloned, false)); copy.release();
                }
                glyph->rebindExplicitBlockSource(local);
                REQUIRE(glyph->getBlockForInsert() != nullptr);
                ++glyphCount;
            }
            if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
                for (auto* child : *container) if (child) pending.push_back(child);
        }
        REQUIRE(glyphCount >= 5);
        original.setInsertionPoint({200,300}); // retain the old rendered display
        frozen = original.cloneWithOwnedGlyphSources();
        REQUIRE(frozen);
        CHECK(frozen->getParent() == nullptr);
        CHECK(frozen->getInsertionPoint() == RS_Vector(200,300));
        CHECK(frozen->getMin() == original.getMin());
        CHECK(frozen->getMax() == original.getMax());
        oldSource = &local;
    }
    std::vector<RS_Entity*> pending{frozen.get()};
    std::size_t glyphCount = 0;
    while (!pending.empty()) {
        auto* entity = pending.back(); pending.pop_back();
        if (auto* glyph = dynamic_cast<RS_Insert*>(entity)) {
            REQUIRE(glyph->getData().blockSource);
            CHECK(glyph->getData().blockSource != oldSource);
            REQUIRE(glyph->getBlockForInsert());
            if (!extracted) { extracted.reset(glyph->clone()); extracted->setParent(nullptr); }
            ++glyphCount;
        }
        if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
            for (auto* child : *container) if (child) pending.push_back(child);
    }
    REQUIRE(glyphCount >= 5);
    auto independent = std::unique_ptr<RS_MText>(static_cast<RS_MText*>(frozen->clone()));
    frozen.reset();
    auto* extractedGlyph = dynamic_cast<RS_Insert*>(extracted.get()); REQUIRE(extractedGlyph);
    REQUIRE(extractedGlyph->getBlockForInsert());
    CHECK(extractedGlyph->tryRefresh());
    independent.reset();
    REQUIRE(extractedGlyph->getBlockForInsert());
    CHECK(extractedGlyph->tryRefresh());
    // The cache-free clone must also keep its source alive. Rebinding to the
    // same list retains ownership; changing lists releases the old source.
    auto shell = extractedGlyph->cloneWithoutCache();
    extracted.reset();
    auto* owned = shell->getData().blockSource; REQUIRE(owned);
    struct Observer final : RS_BlockListListener {
        bool destroyed = false;
        void blockListDestroyed() override { destroyed = true; }
    } observer;
    owned->addListener(&observer);
    RS_Line unrelated{nullptr, {0,0}, {1,1}};
    static_cast<RS_Entity&>(unrelated) = static_cast<const RS_Entity&>(*shell);
    static_cast<RS_Entity&>(*shell) = static_cast<const RS_Entity&>(unrelated);
    CHECK_FALSE(observer.destroyed);
    REQUIRE(shell->getBlockForInsert());
    shell->rebindExplicitBlockSource(*owned);
    CHECK_FALSE(observer.destroyed);
    auto* originalBlock = shell->getBlockForInsert(); REQUIRE(originalBlock);
    RS_BlockList destination(true);
    auto blockCopy = std::unique_ptr<RS_Entity>(originalBlock->clone());
    auto* replacement = dynamic_cast<RS_Block*>(blockCopy.get()); REQUIRE(replacement);
    replacement->setParent(nullptr); replacement->setGraphicView(nullptr);
    REQUIRE(destination.add(replacement, false)); blockCopy.release();
    shell->rebindExplicitBlockSource(destination);
    CHECK(observer.destroyed);
    CHECK(shell->getBlockForInsert() == replacement);
    shell.reset();
}

TEST_CASE("Glyph source rebinding tolerates deletion by a source-list observer",
          "[text-source][mtext][owned-glyph-source][observer]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    std::unique_ptr<RS_Insert> glyph;
    {
        RS_MTextData data{{0,0}, 9., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
            RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
            QStringLiteral("A"), QStringLiteral("standard"), 0., RS2::Update};
        RS_MText original(nullptr, data);
        auto frozen = original.cloneWithOwnedGlyphSources(); REQUIRE(frozen);
        std::vector<RS_Entity*> pending{frozen.get()};
        while (!pending.empty() && !glyph) {
            auto* entity = pending.back(); pending.pop_back();
            if (auto* insert = dynamic_cast<RS_Insert*>(entity)) glyph = insert->cloneWithoutCache();
            if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
                for (auto* child : *container) if (child) pending.push_back(child);
        }
        REQUIRE(glyph);
    }
    auto* oldSource = glyph->getData().blockSource; REQUIRE(oldSource);
    REQUIRE(glyph->getBlockForInsert()); // populate the old-source cache
    RS_BlockList destination(true);
    struct DeleteGlyph final : RS_BlockListListener {
        std::unique_ptr<RS_Insert>& glyph;
        RS_BlockList& destination;
        bool called = false, rebound = false, cacheCleared = false;
        DeleteGlyph(std::unique_ptr<RS_Insert>& g, RS_BlockList& d) : glyph(g), destination(d) {}
        void blockListDestroyed() override {
            called = true;
            rebound = glyph && glyph->getData().blockSource == &destination;
            cacheCleared = glyph && glyph->getBlockForInsert() == nullptr;
            glyph.reset();
        }
    } listener(glyph, destination);
    oldSource->addListener(&listener);
    glyph->rebindExplicitBlockSource(destination);
    CHECK(listener.called);
    CHECK(listener.rebound);
    CHECK(listener.cacheCleared);
    CHECK_FALSE(glyph);
}

TEST_CASE("Retained glyph snapshots bound aggregate block lookup work",
          "[text-source][mtext][owned-glyph-source][work-limit]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    RS_BlockList local(true);
    auto makeText = [](int count) {
        RS_MTextData data{{0,0}, 9., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
            RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
            QString(count, QLatin1Char('A')), QStringLiteral("standard"), 0., RS2::Update};
        return std::make_unique<RS_MText>(nullptr, data);
    };
    auto small = makeText(2);
    auto large = makeText(48);
    auto glyphsOf = [](RS_MText& text) {
        std::vector<RS_Insert*> glyphs;
        std::vector<RS_Entity*> pending{&text};
        while (!pending.empty()) {
            auto* entity = pending.back(); pending.pop_back();
            if (auto* glyph = dynamic_cast<RS_Insert*>(entity)) glyphs.push_back(glyph);
            if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
                for (auto* child : *container) if (child) pending.push_back(child);
        }
        return glyphs;
    };
    const auto smallGlyphs = glyphsOf(*small);
    const auto largeGlyphs = glyphsOf(*large);
    REQUIRE(smallGlyphs.size() == 2);
    REQUIRE(largeGlyphs.size() == 48);
    auto* fontBlock = smallGlyphs.front()->getBlockForInsert(); REQUIRE(fontBlock);
    auto block = std::unique_ptr<RS_Entity>(fontBlock->clone());
    auto* copied = dynamic_cast<RS_Block*>(block.get()); REQUIRE(copied);
    copied->setParent(nullptr); copied->setGraphicView(nullptr);
    REQUIRE(local.add(copied, false)); block.release();
    // find() normalizes every name it examines. A shared work budget must
    // account for all names and all glyphs, including cache hits.
    for (int i = 0; i < 128; ++i) {
        const QString name = QString(3900, QLatin1Char('x')) + QString::number(i);
        auto dummy = std::make_unique<RS_Block>(nullptr, RS_BlockData{name, {0,0}, false});
        REQUIRE(local.add(dummy.get(), false));
        dummy.release();
    }
    for (auto* glyph : smallGlyphs) glyph->rebindExplicitBlockSource(local);
    for (auto* glyph : largeGlyphs) glyph->rebindExplicitBlockSource(local);
    CHECK(small->cloneWithOwnedGlyphSources());
    CHECK_FALSE(large->cloneWithOwnedGlyphSources());
    for (const auto* glyph : largeGlyphs) CHECK(glyph->getData().blockSource == &local);
    CHECK(large->count() > 0);
}

TEST_CASE("Retained glyph snapshot refuses borrowed and unknown display nodes",
          "[text-source][mtext][owned-glyph-source]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    RS_MTextData data{{0,0}, 9., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
        RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
        QStringLiteral("AA"), QStringLiteral("standard"), 0., RS2::Update};
    RS_MText original{nullptr, data};
    REQUIRE(original.count() > 0);
    auto* line = dynamic_cast<RS_EntityContainer*>(original.entityAt(0)); REQUIRE(line);
    const auto before = original.count();
    SECTION("an alien glyph parent is refused without mutation") {
        auto* glyph = dynamic_cast<RS_Insert*>(line->entityAt(0)); REQUIRE(glyph);
        REQUIRE(glyph->getParent() == &original);
        RS_EntityContainer alien;
        const auto* source = glyph->getData().blockSource;
        glyph->setParent(&alien);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(glyph->getParent() == &alien);
        CHECK(glyph->getData().blockSource == source);
        CHECK(original.count() == before);
        glyph->setParent(&original);
    }
    SECTION("an alien retained glyph child parent is refused") {
        auto* glyph = dynamic_cast<RS_Insert*>(line->entityAt(0)); REQUIRE(glyph);
        REQUIRE(glyph->count() > 0);
        auto* child = glyph->first(); REQUIRE(child);
        REQUIRE(child->getParent() == glyph);
        RS_EntityContainer alien;
        child->setParent(&alien);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(child->getParent() == &alien);
        CHECK(glyph->first() == child);
        child->setParent(glyph);
    }
    SECTION("a nested line cannot borrow the outer MText parent for its glyphs") {
        auto clonedLine = std::unique_ptr<RS_Entity>(line->clone());
        auto* inner = dynamic_cast<RS_EntityContainer*>(clonedLine.get()); REQUIRE(inner);
        auto* glyph = dynamic_cast<RS_Insert*>(inner->entityAt(0)); REQUIRE(glyph);
        inner->setParent(&original);
        glyph->setParent(&original);
        line->addEntity(inner);
        clonedLine.release();
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(inner->getParent() == &original);
        CHECK(glyph->getParent() == &original);
    }
    SECTION("an alien text-line parent is refused without mutation") {
        RS_EntityContainer alien;
        REQUIRE(line->getParent() == &original);
        line->setParent(&alien);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(line->getParent() == &alien);
        CHECK(original.count() == before);
        line->setParent(&original);
    }
    SECTION("a glyph parented to its owning line is preserved") {
        auto* glyph = dynamic_cast<RS_Insert*>(line->entityAt(0)); REQUIRE(glyph);
        REQUIRE(glyph->getParent() == &original);
        glyph->setParent(line);
        auto copy = original.cloneWithOwnedGlyphSources();
        REQUIRE(copy);
        auto* copiedLine = dynamic_cast<RS_EntityContainer*>(copy->entityAt(0)); REQUIRE(copiedLine);
        auto* copiedGlyph = dynamic_cast<RS_Insert*>(copiedLine->entityAt(0)); REQUIRE(copiedGlyph);
        CHECK(copiedGlyph->getParent() == copiedLine);
        glyph->setParent(&original);
    }
    SECTION("a cached block with an external view is refused") {
        auto block = std::make_unique<RS_Block>(line, RS_BlockData{QStringLiteral("cached"), {0,0}, false});
        auto* raw = block.get();
        line->addEntity(raw); block.release();
        // A non-null pointer is enough for preflight; it is never dereferenced.
        raw->setGraphicView(reinterpret_cast<RS_GraphicView*>(&original));
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(raw->getGraphicView() != nullptr);
        raw->setGraphicView(nullptr);
    }
    SECTION("cached block previews share the snapshot byte budget") {
        auto block = std::make_unique<RS_Block>(line, RS_BlockData{QStringLiteral("cached"), {0,0}, false});
        auto* raw = block.get();
        raw->setPreviewData(std::vector<std::uint8_t>(8 * 1024 * 1024 + 1, 42));
        line->addEntity(raw); block.release();
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(raw->getPreviewData().size() == 8 * 1024 * 1024 + 1);
    }
    SECTION("unresolved source-resource handles are refused") {
        auto* glyph = dynamic_cast<RS_Insert*>(line->entityAt(0)); REQUIRE(glyph);
        glyph->setMaterialHandle(42);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(glyph->materialHandle() == 42);
        glyph->setMaterialHandle(0);
        glyph->setPlotStyleHandle(9);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        glyph->setPlotStyleHandle(0);
        glyph->setShadowHandle(10);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        glyph->setShadowHandle(0);
        glyph->setVisualStyleHandles(11,12,13);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        glyph->setVisualStyleHandles(0,0,0);
        glyph->setXDictHandle(14);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        glyph->setXDictHandle(0);
        glyph->setSourceHandle(7);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(glyph->sourceHandle() == 7);
        glyph->setSourceHandle(0);
        glyph->setOwnerLineage(8);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(glyph->ownerLineage() == 8);
        glyph->setOwnerLineage(0);
    }
    SECTION("explicit root layer is refused") {
        RS_Layer layer{QStringLiteral("source layer")};
        original.setLayer(&layer);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        original.setLayer(static_cast<RS_Layer*>(nullptr));
    }
    SECTION("borrowed text tree") {
        original.setOwner(false);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        original.setOwner(true);
        CHECK(original.count() == before);
    }
    SECTION("one source block aliased by different lists is refused") {
        std::vector<RS_Insert*> glyphs;
        std::vector<RS_Entity*> pending{line};
        while (!pending.empty()) {
            auto* entity = pending.back(); pending.pop_back();
            if (auto* glyph = dynamic_cast<RS_Insert*>(entity)) glyphs.push_back(glyph);
            if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
                for (auto* child : *container) if (child) pending.push_back(child);
        }
        REQUIRE(glyphs.size() == 2);
        auto* previous = glyphs[0]->getData().blockSource; REQUIRE(previous);
        REQUIRE(glyphs[1]->getData().blockSource == previous);
        auto* block = glyphs[0]->getBlockForInsert(); REQUIRE(block);
        RS_BlockList first(false), second(false);
        REQUIRE(first.add(block, false)); REQUIRE(second.add(block, false));
        glyphs[0]->rebindExplicitBlockSource(first);
        glyphs[1]->rebindExplicitBlockSource(second);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        glyphs[0]->rebindExplicitBlockSource(*previous);
        glyphs[1]->rebindExplicitBlockSource(*previous);
    }
    SECTION("nested glyph source insert is refused before cloning") {
        RS_Insert* glyph = nullptr;
        std::vector<RS_Entity*> pending{line};
        while (!pending.empty() && !glyph) {
            auto* entity = pending.back(); pending.pop_back();
            glyph = dynamic_cast<RS_Insert*>(entity);
            if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
                for (auto* child : *container) if (child) pending.push_back(child);
        }
        REQUIRE(glyph);
        auto* previous = glyph->getData().blockSource; REQUIRE(previous);
        auto* originalBlock = glyph->getBlockForInsert(); REQUIRE(originalBlock);
        RS_BlockList local(true);
        auto copy = std::unique_ptr<RS_Entity>(originalBlock->clone());
        auto* block = dynamic_cast<RS_Block*>(copy.get()); REQUIRE(block);
        block->setParent(nullptr); block->setGraphicView(nullptr);
        RS_InsertData nestedData{block->getName(), {0,0}, {1,1}, 0., 1, 1,
                                 {0,0}, &local, RS2::NoUpdate};
        block->addEntity(new RS_Insert(block, nestedData));
        REQUIRE(local.add(block, false)); copy.release();
        glyph->rebindExplicitBlockSource(local);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(glyph->getBlockForInsert() == block);
        glyph->rebindExplicitBlockSource(*previous);
    }
    SECTION("unknown child is not cloned") {
        struct DerivedLine final : RS_Line {
            DerivedLine(RS_EntityContainer* p, int& count) : RS_Line(p, {0,0}, {1,1}), calls(count) {}
            RS_Entity* clone() const override { ++calls; return new DerivedLine(*this); }
            int& calls;
        };
        int cloneCalls = 0;
        auto* extra = new DerivedLine(line, cloneCalls);
        line->addEntity(extra);
        CHECK_FALSE(original.cloneWithOwnedGlyphSources());
        CHECK(cloneCalls == 0);
        CHECK(line->entityAt(line->count() - 1) == extra);
    }
}

TEST_CASE("Retained glyph snapshots check nested parentage and document detached root inheritance",
          "[text-source][mtext][owned-glyph-source][parentage]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    RS_Layer inheritedLayer{QStringLiteral("inherited")};
    RS_EntityContainer sourceParent;
    const RS_Pen inheritedPen{RS_Color(12,34,56), RS2::Width01, RS2::SolidLine};
    sourceParent.setPen(inheritedPen);
    sourceParent.setLayer(&inheritedLayer);
    RS_MTextData data{{0,0}, 9., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
        RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
        QStringLiteral("A\\S1^2;B"), QStringLiteral("standard"), 0., RS2::Update};
    RS_MText original{&sourceParent, data};
    original.setLayer(static_cast<RS_Layer*>(nullptr));
    original.setPen(RS_Pen(RS2::FlagInvalid));
    REQUIRE(original.getLayer(true) == &inheritedLayer);
    REQUIRE(original.getPen(true) == inheritedPen);
    sourceParent.setFlag(RS2::FlagDeleted);
    CHECK_FALSE(original.cloneWithOwnedGlyphSources());
    CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({1,2}));
    sourceParent.delFlag(RS2::FlagDeleted);
    original.setParent(&original);
    CHECK_FALSE(original.cloneWithOwnedGlyphSources());
    CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({1,2}));
    original.setParent(&sourceParent);
    std::vector<std::unique_ptr<RS_EntityContainer>> chain;
    for (int i=0;i<255;++i) {
        RS_EntityContainer* parent=chain.empty()?nullptr:chain.back().get();
        chain.push_back(std::make_unique<RS_EntityContainer>(parent));
    }
    original.setParent(chain.back().get());
    CHECK(original.cloneWithOwnedGlyphSources()); // root plus 255 ancestors
    auto extra=std::make_unique<RS_EntityContainer>(chain.back().get());
    original.setParent(extra.get());
    CHECK_FALSE(original.cloneWithOwnedGlyphSources());
    original.setParent(&sourceParent);
    auto accepted = original.cloneWithOwnedGlyphSources();
    REQUIRE(accepted);
    CHECK(accepted->getParent() == nullptr);
    CHECK(accepted->getLayer(false) == nullptr);
    CHECK(accepted->getLayer(true) == nullptr);
    CHECK_FALSE(accepted->getPen(false).isValid());
    CHECK_FALSE(accepted->getPen(true).isValid());
    RS_MText* copiedNested = nullptr;
    std::vector<RS_Entity*> copiedPending{accepted.get()};
    while (!copiedPending.empty() && !copiedNested) {
        auto* entity = copiedPending.back(); copiedPending.pop_back();
        if (entity != accepted.get()) copiedNested = dynamic_cast<RS_MText*>(entity);
        if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
            for (auto* child : *container) if (child) copiedPending.push_back(child);
    }
    REQUIRE(copiedNested);
    auto* copiedLine = dynamic_cast<RS_EntityContainer*>(copiedNested->entityAt(0)); REQUIRE(copiedLine);
    auto* copiedGlyph = dynamic_cast<RS_Insert*>(copiedLine->entityAt(0)); REQUIRE(copiedGlyph);
    CHECK(copiedLine->getParent() == copiedNested);
    CHECK(copiedGlyph->getParent() == copiedNested);
    RS_MText* nested = nullptr;
    std::vector<RS_Entity*> pending{&original};
    while (!pending.empty() && !nested) {
        auto* entity = pending.back(); pending.pop_back();
        if (entity != &original) nested = dynamic_cast<RS_MText*>(entity);
        if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
            for (auto* child : *container) if (child) pending.push_back(child);
    }
    REQUIRE(nested);
    auto* nestedLine = dynamic_cast<RS_EntityContainer*>(nested->entityAt(0)); REQUIRE(nestedLine);
    auto* nestedGlyph = dynamic_cast<RS_Insert*>(nestedLine->entityAt(0)); REQUIRE(nestedGlyph);
    REQUIRE(nestedGlyph->getParent() == nested);
    RS_EntityContainer alien;
    nestedGlyph->setParent(&alien);
    CHECK_FALSE(original.cloneWithOwnedGlyphSources());
    CHECK(nestedGlyph->getParent() == &alien);
    CHECK(original.getLayer(true) == &inheritedLayer);
    CHECK(original.getPen(true) == inheritedPen);
    nestedGlyph->setParent(nested);
}

TEST_CASE("Retained snapshots preserve composite block entity state",
          "[text-source][mtext][owned-glyph-source][composite]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    const RS_Pen pen{RS_Color(27,81,149), RS2::Width01, RS2::SolidLine};
    auto configure = [&](RS_Block& block) {
        block.setPen(pen);
        block.setActivePen(pen);
        block.setVisible(false);
        block.setFlag(RS2::FlagSelected);
        block.setUpdateEnabled(false);
        block.setAutoUpdateBorders(false);
        block.setModified(true);
        block.moveBorders({100,20}); // intentionally stale
    };
    const auto compare = [&](const RS_Block& before, const RS_Block& after) {
        CHECK(after.getPen(false) == before.getPen(false));
        CHECK(after.getActivePen() == before.getActivePen());
        CHECK(after.getFlag(RS2::FlagVisible) == before.getFlag(RS2::FlagVisible));
        CHECK_FALSE(after.getFlag(RS2::FlagSelected));
        CHECK(after.isUpdateEnabled() == before.isUpdateEnabled());
        CHECK(after.getAutoUpdateBorders() == before.getAutoUpdateBorders());
        CHECK(after.isModified() == before.isModified());
        CHECK(after.getMin() == before.getMin());
        CHECK(after.getMax() == before.getMax());
    };
    RS_MTextData data{{0,0}, 9., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
        RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
        QStringLiteral("A"), QStringLiteral("standard"), 0., RS2::Update};
    RS_MText original{nullptr, data};
    auto* line = dynamic_cast<RS_EntityContainer*>(original.entityAt(0)); REQUIRE(line);
    auto* glyph = dynamic_cast<RS_Insert*>(line->entityAt(0)); REQUIRE(glyph);
    SECTION("a nested cached block keeps persistent state") {
        auto* outer = new RS_Block(line, RS_BlockData{QStringLiteral("outer"), {0,0}, false});
        auto* inner = new RS_Block(outer, RS_BlockData{QStringLiteral("inner"), {0,0}, false});
        inner->addEntity(new RS_Line(inner, {0,0}, {2,3}));
        inner->calculateBorders();
        outer->addEntity(inner); outer->calculateBorders();
        configure(*outer); configure(*inner);
        line->addEntity(outer);
        auto copy = original.cloneWithOwnedGlyphSources(); REQUIRE(copy);
        auto* copiedLine = dynamic_cast<RS_EntityContainer*>(copy->entityAt(0)); REQUIRE(copiedLine);
        auto* copiedOuter = dynamic_cast<RS_Block*>(copiedLine->entityAt(copiedLine->count()-1)); REQUIRE(copiedOuter);
        auto* copiedInner = dynamic_cast<RS_Block*>(copiedOuter->entityAt(0)); REQUIRE(copiedInner);
        compare(*outer, *copiedOuter); compare(*inner, *copiedInner);
        CHECK(copiedOuter->getParent() == copiedLine);
        CHECK(copiedInner->getParent() == copiedOuter);
    }
    SECTION("a nested frozen source block keeps persistent state after source closure") {
        std::unique_ptr<RS_MText> copy;
        RS_Pen expectedPen;
        RS_Vector expectedMin, expectedMax;
        {
            RS_BlockList local(true);
            auto* previous = glyph->getData().blockSource; REQUIRE(previous);
            auto* fontBlock = glyph->getBlockForInsert(); REQUIRE(fontBlock);
            auto entity = std::unique_ptr<RS_Entity>(fontBlock->clone());
            auto* block = dynamic_cast<RS_Block*>(entity.get()); REQUIRE(block);
            block->setParent(nullptr); block->setGraphicView(nullptr);
            auto* inner = new RS_Block(block, RS_BlockData{QStringLiteral("inner"), {0,0}, false});
            inner->addEntity(new RS_Line(inner, {0,0}, {2,3})); inner->calculateBorders();
            configure(*inner);
            block->addEntity(inner);
            REQUIRE(local.add(block, false)); entity.release();
            glyph->rebindExplicitBlockSource(local);
            copy = original.cloneWithOwnedGlyphSources(); REQUIRE(copy);
            expectedPen = inner->getPen(false); expectedMin = inner->getMin(); expectedMax = inner->getMax();
            glyph->rebindExplicitBlockSource(*previous);
        }
        auto* copiedLine = dynamic_cast<RS_EntityContainer*>(copy->entityAt(0)); REQUIRE(copiedLine);
        auto* copiedGlyph = dynamic_cast<RS_Insert*>(copiedLine->entityAt(0)); REQUIRE(copiedGlyph);
        auto* frozen = copiedGlyph->getBlockForInsert(); REQUIRE(frozen);
        auto* inner = dynamic_cast<RS_Block*>(frozen->entityAt(frozen->count()-1)); REQUIRE(inner);
        CHECK(inner->getPen(false) == expectedPen);
        CHECK_FALSE(inner->getFlag(RS2::FlagVisible));
        CHECK_FALSE(inner->getFlag(RS2::FlagSelected));
        CHECK_FALSE(inner->isUpdateEnabled());
        CHECK_FALSE(inner->getAutoUpdateBorders());
        CHECK(inner->isModified());
        CHECK(inner->getMin() == expectedMin); CHECK(inner->getMax() == expectedMax);
    }
}

TEST_CASE("Retained MText translation preserves stale glyph display and line metadata",
          "[text-source][mtext][owned-glyph-source][translation]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    struct TextAccess : RS_MText { using RS_MText::LC_TextLine; };
    std::unique_ptr<RS_MText> translated;
    {
        lc::test::SourceFonts fonts;
        RS_MTextData data{{2,3}, 9., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
            RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
            QStringLiteral("AB\\P\\S1^2;C"), QStringLiteral("standard"), 0., RS2::Update};
        RS_MText original{nullptr, data};
        auto* firstLine = dynamic_cast<RS_EntityContainer*>(original.entityAt(0)); REQUIRE(firstLine);
        auto* glyph = dynamic_cast<RS_Insert*>(firstLine->entityAt(0)); REQUIRE(glyph);
        auto* disabledGlyph = dynamic_cast<RS_Insert*>(firstLine->entityAt(1)); REQUIRE(disabledGlyph);
        disabledGlyph->setUpdateEnabled(false);
        glyph->setFlag(RS2::FlagSelected);
        RS_Line* stale = nullptr;
        std::vector<RS_Entity*> search{glyph};
        while (!search.empty() && !stale) {
            auto* entity = search.back(); search.pop_back();
            stale = dynamic_cast<RS_Line*>(entity);
            if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
                for (auto* child : *container) if (child) search.push_back(child);
        }
        REQUIRE(stale);
        stale->move({.25,.5}); // glyph source and retained cache intentionally disagree
        stale->updateLength();
        const auto staleStart = stale->getStartpoint();
        original.setInsertionPoint({200,300}); // text definition also differs from its display
        const RS_Vector offset{8.,-4.};
        translated = original.cloneWithOwnedGlyphSourcesTranslated(offset);
        REQUIRE(translated);
        CHECK(original.cloneWithOwnedGlyphSourcesTranslated({.1,.2}));
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated(offset,0.));
        CHECK(original.cloneWithOwnedGlyphSourcesTranslated({0,0},0.));
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated(offset,-1.));
        CHECK(original.getInsertionPoint() == RS_Vector(200,300));
        CHECK(stale->getStartpoint() == staleStart);
        CHECK(translated->getInsertionPoint() == RS_Vector(208,296));
        CHECK(translated->getText() == original.getText());
        CHECK(translated->getStyle() == original.getStyle());
        std::vector<std::pair<const RS_Entity*, const RS_Entity*>> pairs{{&original,translated.get()}};
        std::unordered_map<const RS_Entity*, const RS_Entity*> counterparts;
        int glyphs = 0, lines = 0, textLines = 0, nested = 0;
        while (!pairs.empty()) {
            const auto [before, after] = pairs.back(); pairs.pop_back();
            REQUIRE(before); REQUIRE(after);
            counterparts.emplace(before, after);
            CHECK(before != after);
            CHECK(typeid(*before) == typeid(*after));
            if (before->getMin().valid && before->getMax().valid) {
                CHECK(after->getMin().x == Catch::Approx(before->getMin().x + offset.x));
                CHECK(after->getMin().y == Catch::Approx(before->getMin().y + offset.y));
                CHECK(after->getMax().x == Catch::Approx(before->getMax().x + offset.x));
                CHECK(after->getMax().y == Catch::Approx(before->getMax().y + offset.y));
            }
            if (const auto* oldText = dynamic_cast<const RS_MText*>(before)) {
                const auto* newText = dynamic_cast<const RS_MText*>(after); REQUIRE(newText);
                CHECK(newText->getInsertionPoint().x == Catch::Approx(oldText->getInsertionPoint().x + offset.x));
                CHECK(newText->getInsertionPoint().y == Catch::Approx(oldText->getInsertionPoint().y + offset.y));
                if (oldText != &original) ++nested;
            }
            if (const auto* oldLine = dynamic_cast<const TextAccess::LC_TextLine*>(before)) {
                const auto* newLine = dynamic_cast<const TextAccess::LC_TextLine*>(after); REQUIRE(newLine);
                CHECK(newLine->getTextSize() == oldLine->getTextSize());
                const auto checkReference = [&](const RS_Vector& before, const RS_Vector& after) {
                    CHECK(after.valid == before.valid);
                    if (before.valid) {
                        CHECK(after.x == Catch::Approx(before.x + offset.x));
                        CHECK(after.y == Catch::Approx(before.y + offset.y));
                    } else {
                        CHECK(after.x == before.x); CHECK(after.y == before.y); CHECK(after.z == before.z);
                    }
                };
                checkReference(oldLine->getBaselineStart(), newLine->getBaselineStart());
                checkReference(oldLine->getBaselineEnd(), newLine->getBaselineEnd());
                checkReference(oldLine->getLeftBottomCorner(), newLine->getLeftBottomCorner());
                ++textLines;
            }
            if (const auto* oldGlyph = dynamic_cast<const RS_Insert*>(before)) {
                const auto* newGlyph = dynamic_cast<const RS_Insert*>(after); REQUIRE(newGlyph);
                CHECK(newGlyph->getInsertionPoint().x == Catch::Approx(oldGlyph->getInsertionPoint().x + offset.x));
                CHECK(newGlyph->getInsertionPoint().y == Catch::Approx(oldGlyph->getInsertionPoint().y + offset.y));
                CHECK(newGlyph->isUpdateEnabled() == oldGlyph->isUpdateEnabled());
                CHECK_FALSE(newGlyph->getFlag(RS2::FlagSelected));
                REQUIRE(newGlyph->getData().blockSource);
                CHECK(newGlyph->getData().blockSource != oldGlyph->getData().blockSource);
                ++glyphs;
            }
            if (const auto* oldLine = dynamic_cast<const RS_Line*>(before)) {
                const auto* newLine = dynamic_cast<const RS_Line*>(after); REQUIRE(newLine);
                CHECK(newLine->getStartpoint().x == Catch::Approx(oldLine->getStartpoint().x + offset.x));
                CHECK(newLine->getStartpoint().y == Catch::Approx(oldLine->getStartpoint().y + offset.y));
                CHECK(newLine->getEndpoint().x == Catch::Approx(oldLine->getEndpoint().x + offset.x));
                CHECK(newLine->getEndpoint().y == Catch::Approx(oldLine->getEndpoint().y + offset.y));
                ++lines;
            }
            if (const auto* oldContainer = dynamic_cast<const RS_EntityContainer*>(before)) {
                const auto* newContainer = dynamic_cast<const RS_EntityContainer*>(after); REQUIRE(newContainer);
                REQUIRE(newContainer->count() == oldContainer->count());
                for (int i = 0; i < oldContainer->count(); ++i)
                    pairs.emplace_back(oldContainer->entityAt(i), newContainer->entityAt(i));
            }
        }
        CHECK(glyphs >= 5); CHECK(lines > 0); CHECK(textLines >= 3); CHECK(nested >= 2);
        for (const auto& [before, after] : counterparts) {
            if (before == &original) { CHECK(after->getParent() == nullptr); continue; }
            auto found = counterparts.find(before->getParent()); REQUIRE(found != counterparts.end());
            CHECK(after->getParent() == found->second);
        }
    }
    // After font and source destruction, a retained glyph remains independently refreshable.
    REQUIRE(translated);
    RS_Insert* found = nullptr;
    std::vector<RS_Entity*> pending{translated.get()};
    while (!pending.empty() && !found) {
        auto* entity = pending.back(); pending.pop_back();
        found = dynamic_cast<RS_Insert*>(entity);
        if (auto* container = dynamic_cast<RS_EntityContainer*>(entity))
            for (auto* child : *container) if (child) pending.push_back(child);
    }
    REQUIRE(found); REQUIRE(found->getBlockForInsert());
    found->setUpdateEnabled(true); CHECK(found->tryRefresh());
}

TEST_CASE("Retained MText translation rejects unrepresentable and stale unsupported state",
          "[text-source][mtext][owned-glyph-source][translation]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    RS_MTextData data{{2,3}, 9., 100., RS_MTextData::VATop, RS_MTextData::HALeft,
        RS_MTextData::LeftToRight, RS_MTextData::AtLeast, 1.,
        QStringLiteral("A"), QStringLiteral("standard"), 0., RS2::Update};
    RS_MText original{nullptr, data};
    auto* line = dynamic_cast<RS_EntityContainer*>(original.entityAt(0)); REQUIRE(line);
    auto* glyph = dynamic_cast<RS_Insert*>(line->entityAt(0)); REQUIRE(glyph);
    const auto before = original.getInsertionPoint();
    SECTION("invalid offset and unrepresentable coordinate shift") {
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({NAN,0}));
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({0,0,1}));
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({1e308,1e308}));
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({1e16,0}));
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({-1e16,0}));
        CHECK(original.cloneWithOwnedGlyphSourcesTranslated({0,0}));
    }
    SECTION("rounding preserves both current and stale cached lengths") {
        auto* segment = new RS_Line(glyph, {.1,0}, {.3,0}); glyph->addEntity(segment);
        const auto originalLength = segment->getLength();
        REQUIRE(originalLength == segment->getStartpoint().distanceTo(segment->getEndpoint()));
        auto copy = original.cloneWithOwnedGlyphSourcesTranslated({.2,0}); REQUIRE(copy);
        auto* copyLine = dynamic_cast<RS_EntityContainer*>(copy->entityAt(0)); REQUIRE(copyLine);
        auto* copyGlyph = dynamic_cast<RS_Insert*>(copyLine->entityAt(0)); REQUIRE(copyGlyph);
        auto* moved = dynamic_cast<RS_Line*>(copyGlyph->entityAt(copyGlyph->count()-1)); REQUIRE(moved);
        CHECK(moved->getLength() == originalLength);
        CHECK(moved->getLength() != moved->getStartpoint().distanceTo(moved->getEndpoint()));
        CHECK(segment->getLength() == originalLength);
        segment->move({.2,0}); // moves endpoints, but deliberately does not rebuild the length cache
        REQUIRE(segment->getLength() != segment->getStartpoint().distanceTo(segment->getEndpoint()));
        auto staleCopy = original.cloneWithOwnedGlyphSourcesTranslated({8,0}); REQUIRE(staleCopy);
        auto* staleLine = dynamic_cast<RS_EntityContainer*>(staleCopy->entityAt(0)); REQUIRE(staleLine);
        auto* staleGlyph = dynamic_cast<RS_Insert*>(staleLine->entityAt(0)); REQUIRE(staleGlyph);
        auto* staleSegment = dynamic_cast<RS_Line*>(staleGlyph->entityAt(staleGlyph->count()-1)); REQUIRE(staleSegment);
        CHECK(staleSegment->getLength() == originalLength);
        CHECK(segment->getLength() == originalLength);
    }
    SECTION("directed rounding refuses without changing the source") {
#if defined(FE_TONEAREST) && defined(FE_DOWNWARD)
        struct RestoreRounding {
            int previous = std::fegetround();
            ~RestoreRounding() { if (previous != -1) std::fesetround(previous); }
        } restore;
        if (restore.previous != -1 && std::fesetround(FE_DOWNWARD) == 0) {
            CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({.1,.2}));
            CHECK(original.getInsertionPoint() == before);
        }
#endif
    }
    SECTION("point with stale stored bounds") {
        auto* point = new RS_Point(glyph, {2,3}); glyph->addEntity(point);
        point->moveBorders({100,0});
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({1,2}));
        CHECK(point->getPos() == RS_Vector(2,3));
        CHECK(point->getMin() == RS_Vector(102,3));
    }
    SECTION("arc retains stale private caches and bounds") {
        auto* arc = new RS_Arc(glyph, RS_ArcData{{0,0}, 2., 0., 1., false}); glyph->addEntity(arc);
        const auto start = arc->getStartpoint(), end = arc->getEndpoint(), middle = arc->getMiddlePoint();
        arc->getData().center += RS_Vector{.25,.5}; // source and endpoint cache differ
        arc->moveBorders({100,0});
        const auto lo = arc->getMin(), hi = arc->getMax(), center = arc->getCenter();
        auto copy = original.cloneWithOwnedGlyphSourcesTranslated({1,2}); REQUIRE(copy);
        auto* copyLine = dynamic_cast<RS_EntityContainer*>(copy->entityAt(0)); REQUIRE(copyLine);
        auto* copyGlyph = dynamic_cast<RS_Insert*>(copyLine->entityAt(0)); REQUIRE(copyGlyph);
        auto* copied = dynamic_cast<RS_Arc*>(copyGlyph->entityAt(copyGlyph->count()-1)); REQUIRE(copied);
        CHECK(copied->getStartpoint() == start + RS_Vector(1,2));
        CHECK(copied->getEndpoint() == end + RS_Vector(1,2));
        CHECK(copied->getMiddlePoint() == middle + RS_Vector(1,2));
        CHECK(copied->getCenter() == center + RS_Vector(1,2));
        CHECK(copied->getMin() == lo + RS_Vector(1,2));
        CHECK(copied->getMax() == hi + RS_Vector(1,2));
        CHECK(arc->getStartpoint() == start);
    }
    SECTION("near-duplicate disconnected anchors may merge within the error budget") {
        REQUIRE(8. + 1e-16 == 8.);
        auto* first = new RS_Line(glyph, {0,0}, {1,0});
        auto* second = new RS_Line(glyph, {1e-16,0}, {1,1});
        glyph->addEntity(first); glyph->addEntity(second);
        auto copy = original.cloneWithOwnedGlyphSourcesTranslated({8,0}); REQUIRE(copy);
        auto* copyLine = dynamic_cast<RS_EntityContainer*>(copy->entityAt(0)); REQUIRE(copyLine);
        auto* copyGlyph = dynamic_cast<RS_Insert*>(copyLine->entityAt(0)); REQUIRE(copyGlyph);
        auto* movedFirst = dynamic_cast<RS_Line*>(copyGlyph->entityAt(copyGlyph->count()-2)); REQUIRE(movedFirst);
        auto* movedSecond = dynamic_cast<RS_Line*>(copyGlyph->entityAt(copyGlyph->count()-1)); REQUIRE(movedSecond);
        CHECK(movedFirst->getStartpoint() == movedSecond->getStartpoint());
        CHECK(first->getStartpoint().x == 0.);
        CHECK(second->getStartpoint().x == 1e-16);
    }
    SECTION("tiny disconnected feature constrains rounding even with stale large bounds") {
        auto* tiny = new RS_Line(glyph, {0,0}, {1e-200,0}); glyph->addEntity(tiny);
        original.moveBorders({1e100,0}); // retained bounds are intentionally stale
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({.1,0}));
        CHECK(tiny->getStartpoint() == RS_Vector(0,0));
        CHECK(tiny->getEndpoint() == RS_Vector(1e-200,0));
    }
    SECTION("nested document cache is not an ordinary display group") {
        auto* block = new RS_Block(glyph, RS_BlockData{QStringLiteral("cached"), {0,0}, false});
        glyph->addEntity(block);
        CHECK(original.cloneWithOwnedGlyphSources());
        CHECK_FALSE(original.cloneWithOwnedGlyphSourcesTranslated({1,2}));
    }
    CHECK(original.getInsertionPoint() == before);
}

TEST_CASE("Raw dimension style resource inventory is bounded and independent",
          "[text-source][dimension][style][resources]") {
    std::optional<LC_DimStyle::RawResourceNames> captured;
    {
        LC_DimStyle style(QStringLiteral("Styled"));
        style.text()->setStyle(QStringLiteral("Text Ω"));
        style.dimensionLine()->setLineType(QStringLiteral("ByLayer"));
        style.extensionLine()->setLineTypeFirst(QStringLiteral("ByBlock"));
        style.extensionLine()->setLineTypeSecond(QStringLiteral("Dash"));
        style.arrowhead()->setSameBlockName(QStringLiteral("Arrow"));
        style.arrowhead()->setArrowHeadBlockNameFirst(QStringLiteral("First"));
        style.arrowhead()->setArrowHeadBlockNameSecond(QStringLiteral("Second"));
        style.leader()->setArrowBlockName(QStringLiteral("Leader"));
        style.linearFormat()->setAltPrefixOrSuffix(QStringLiteral("alt<>"));
        style.linearFormat()->setPrefixOrSuffix(QStringLiteral("<>mm"));
        style.text()->setModifyCheckMode(LC_DimStyle::ModificationAware::UNSET);
        const std::size_t units = 6+6+7+7+4+5+5+6+6+5+4;
        auto insufficient = units-1;
        CHECK_FALSE(style.trySnapshotRawResourceNames(insufficient));
        CHECK(insufficient == units-1);
        auto exact = units;
        captured=style.trySnapshotRawResourceNames(exact);
        REQUIRE(captured); CHECK(exact == 0);
        CHECK(captured->textFlags==style.text()->getFlags());
        CHECK(captured->dimensionLineFlags==style.dimensionLine()->getFlags());
        CHECK(captured->extensionLineFlags==style.extensionLine()->getFlags());
        CHECK(captured->arrowheadFlags==style.arrowhead()->getFlags());
        CHECK(captured->leaderFlags==style.leader()->getFlags());
        CHECK(captured->linearFormatFlags==style.linearFormat()->getFlags());
        CHECK(captured->textMode==LC_DimStyle::ModificationAware::UNSET);
        style.text()->setStyle(QStringLiteral("changed"));
    }
    REQUIRE(captured);
    CHECK(captured->styleName==QStringLiteral("Styled"));
    CHECK(captured->textStyle==QStringLiteral("Text Ω"));
    CHECK(captured->dimensionLineType==QStringLiteral("ByLayer"));
    CHECK(captured->firstExtensionLineType==QStringLiteral("ByBlock"));
    CHECK(captured->secondExtensionLineType==QStringLiteral("Dash"));
    CHECK(captured->sameArrowBlock==QStringLiteral("Arrow"));
    CHECK(captured->firstArrowBlock==QStringLiteral("First"));
    CHECK(captured->secondArrowBlock==QStringLiteral("Second"));
    CHECK(captured->leaderArrowBlock==QStringLiteral("Leader"));
    CHECK(captured->alternatePrefixSuffix==QStringLiteral("alt<>"));
    CHECK(captured->prefixSuffix==QStringLiteral("<>mm"));
}

TEST_CASE("Imported aligned dimension with drawing identity stays refused by retained staging",
          "[text-source][dimension][aligned][import]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    RS_Graphic graphic; graphic.initForNewDocument();
    RS_FilterDXFRW filter;
    REQUIRE(filter.fileImport(graphic, QStringLiteral(LIBRECAD_SOURCE_DIR "/librecad/res/dxf/dim_sample.dxf"), RS2::FormatDXFRW));
    RS_DimAligned* aligned=nullptr;
    for (auto* entity:graphic) {
        if (auto* candidate=dynamic_cast<RS_DimAligned*>(entity)) {
            if (candidate->sourceHandle()!=0) { aligned=candidate; break; }
        }
    }
    REQUIRE(aligned);
    const auto handle=aligned->sourceHandle();
    const auto definition=aligned->getDefinitionPoint();
    const auto* layer=aligned->getLayer(false);
    REQUIRE(layer);
    CHECK_FALSE(aligned->cloneRetainedTranslated({1,2}));
    CHECK(aligned->sourceHandle()==handle);
    CHECK(aligned->getDefinitionPoint()==definition);
    CHECK(aligned->getLayer(false)==layer);
}

TEST_CASE("Aligned dimension stages stale definition and visible cache separately",
          "[text-source][dimension][aligned][retained-translation]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    std::unique_ptr<RS_DimAligned> result;
    double retainedMeasurement=0.;
    {
        lc::test::SourceFonts fonts;
        RS_Graphic graphic; graphic.initForNewDocument();
        RS_DimensionData data;
        data.definitionPoint={0,3}; data.middleOfText={5,3};
        data.style=QStringLiteral("Standard"); data.text=QStringLiteral("AB\\P\\S1^2;C");
        data.m_dimStyleOverride=std::make_unique<LC_DimStyle>();
        data.m_dimStyleOverride->extensionLine()->setLineTypeFirst("OverrideDash");
        RS_DimAligned source(&graphic,data,{{0,0},{10,0}});
        source.setLayer(static_cast<RS_Layer*>(nullptr));
        source.update();
        REQUIRE(source.count()>0);
        const double measure=source.getMeasurement(); retainedMeasurement=measure;
        REQUIRE(measure>0.);
        RS_MText* text=nullptr; LC_DimArrow* arrow=nullptr;
        for (auto* child:source) {
            if (!text) text=dynamic_cast<RS_MText*>(child);
            if (!arrow) arrow=dynamic_cast<LC_DimArrow*>(child);
        }
        REQUIRE(text); REQUIRE(arrow);
        auto* customArrow=new LC_ArrowHeadClosed(&source,{1,2},.4,2.,M_PI/12.,true);
        customArrow->setLayer(static_cast<RS_Layer*>(nullptr));
        customArrow->scale({0,0},{2.,.5});
        source.addEntity(customArrow);
        const auto customPrimitives=customArrow->exportPrimitives(); REQUIRE(customPrimitives.size()==1);
        const auto* customSolid=dynamic_cast<const RS_Solid*>(customPrimitives.front().get()); REQUIRE(customSolid);
        const auto textPosition=text->getInsertionPoint();
        const auto arrowPosition=arrow->getPosition(), arrowEnd=arrow->getDimLinePoint();
        arrow->moveBorders({100,50}); // retained arrow bounds intentionally stale
        const auto arrowMin=arrow->getMin(), arrowMax=arrow->getMax();
        const auto oldMin=source.getMin(),oldMax=source.getMax();
        source.setDefinitionPoint({100,200}); source.setExtensionPoint1({-4,9});
        auto* sourceStyle=source.getDimStyleOverride(); REQUIRE(sourceStyle);
        sourceStyle->text()->setStyle(QStringLiteral("RetainedFace"));
        sourceStyle->text()->setModifyCheckMode(LC_DimStyle::ModificationAware::UNSET);
        sourceStyle->arc()->setModifyCheckMode(LC_DimStyle::ModificationAware::ALL);
        sourceStyle->fractions()->setModifyCheckMode(LC_DimStyle::ModificationAware::UNSET);
        sourceStyle->leader()->setModifyCheckMode(LC_DimStyle::ModificationAware::ALL);
        const auto childCount=source.count();
        result=source.cloneRetainedTranslated({4,8}); REQUIRE(result);
        CHECK(result->getParent()==nullptr);
        CHECK(result->getDefinitionPoint()==RS_Vector(104,208));
        CHECK(result->getMiddleOfText()==source.getMiddleOfText()+RS_Vector(4,8));
        CHECK(result->getExtensionPoint1()==RS_Vector(0,17));
        CHECK(result->getExtensionPoint2()==source.getExtensionPoint2()+RS_Vector(4,8));
        CHECK(result->getMeasurement()==measure);
        CHECK(result->getStyle()==source.getStyle()); CHECK(result->getText()==source.getText());
        REQUIRE(result->getDimStyleOverride()); REQUIRE(source.getDimStyleOverride());
        CHECK(result->getDimStyleOverride()!=source.getDimStyleOverride());
        CHECK(result->getDimStyleOverride()->extensionLine()->lineTypeFirstRaw()=="OverrideDash");
        const auto groups=[](LC_DimStyle* style) {
            return std::array<LC_DimStyle::ModificationAware*,15>{
                style->angularFormat(),style->arrowhead(),style->arc(),style->dimensionLine(),
                style->extensionLine(),style->leader(),style->latteralTolerance(),style->mleader(),
                style->radial(),style->roundOff(),style->scaling(),style->text(),
                style->linearFormat(),style->fractions(),style->zerosSuppression()};
        };
        const auto beforeGroups=groups(sourceStyle), afterGroups=groups(result->getDimStyleOverride());
        for (std::size_t i=0;i<beforeGroups.size();++i)
            CHECK(afterGroups[i]->getModifyCheckMode()==beforeGroups[i]->getModifyCheckMode());
        std::unique_ptr<LC_DimStyle> effectiveSource(graphic.getEffectiveDimStyle(
            source.getStyle(), RS2::EntityDimAligned, sourceStyle));
        std::unique_ptr<LC_DimStyle> effectiveCopy(graphic.getEffectiveDimStyle(
            result->getStyle(), RS2::EntityDimAligned, result->getDimStyleOverride()));
        REQUIRE(effectiveSource); REQUIRE(effectiveCopy);
        CHECK(effectiveSource->text()->style()==effectiveCopy->text()->style());
        CHECK(effectiveSource->extensionLine()->lineTypeFirstRaw()==
              effectiveCopy->extensionLine()->lineTypeFirstRaw());
        LC_DimStyle parentStyle; parentStyle.text()->setStyle(QStringLiteral("ParentFace"));
        result->getDimStyleOverride()->text()->merge(parentStyle.text());
        CHECK(result->getDimStyleOverride()->text()->style()==QStringLiteral("RetainedFace"));
        CHECK(sourceStyle->text()->style()==QStringLiteral("RetainedFace"));
        REQUIRE(result->count()==childCount);
        CHECK(result->getMin()==oldMin+RS_Vector(4,8)); CHECK(result->getMax()==oldMax+RS_Vector(4,8));
        RS_MText* copiedText=nullptr; LC_DimArrow* copiedArrow=nullptr;
        for (int i=0;i<source.count();++i) {
            auto* before=source.entityAt(i); auto* after=result->entityAt(i);
            REQUIRE(before); REQUIRE(after);
            CHECK(typeid(*before)==typeid(*after));
            CHECK(after->getParent()==result.get());
            CHECK(after->getPen(false)==before->getPen(false));
            if (!copiedText) copiedText=dynamic_cast<RS_MText*>(after);
            if (!copiedArrow) copiedArrow=dynamic_cast<LC_DimArrow*>(after);
        }
        REQUIRE(copiedText); REQUIRE(copiedArrow);
        auto* copiedCustom=dynamic_cast<LC_ArrowHeadClosed*>(result->entityAt(result->count()-1)); REQUIRE(copiedCustom);
        const auto copiedPrimitives=copiedCustom->exportPrimitives(); REQUIRE(copiedPrimitives.size()==1);
        const auto* copiedSolid=dynamic_cast<const RS_Solid*>(copiedPrimitives.front().get()); REQUIRE(copiedSolid);
        for (int i=0;i<3;++i) CHECK(copiedSolid->getCorner(i)==customSolid->getCorner(i)+RS_Vector(4,8));
        CHECK(copiedText->getInsertionPoint()==textPosition+RS_Vector(4,8));
        CHECK(copiedArrow->getPosition()==arrowPosition+RS_Vector(4,8));
        CHECK(copiedArrow->getDimLinePoint()==arrowEnd+RS_Vector(4,8));
        CHECK(copiedArrow->getMin()==arrowMin+RS_Vector(4,8));
        CHECK(copiedArrow->getMax()==arrowMax+RS_Vector(4,8));
        CHECK(source.getDefinitionPoint()==RS_Vector(100,200));
        CHECK(text->getInsertionPoint()==textPosition);
        CHECK(arrow->getPosition()==arrowPosition);
        CHECK(source.cloneRetainedTranslated({0,0}));
        auto* activeLayer=graphic.getActiveLayer(); REQUIRE(activeLayer);
        source.setLayer(activeLayer);
        CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
        CHECK(source.getLayer(false)==activeLayer);
        RS_Layer namedLayer(QStringLiteral("Dimension layer"));
        source.setLayer(&namedLayer);
        CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
        CHECK(source.getLayer(false)==&namedLayer);
        source.setLayer(static_cast<RS_Layer*>(nullptr));
        source.setSourceHandle(0xDF);
        CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
        CHECK(source.sourceHandle()==0xDF);
        source.setSourceHandle(0);
        graphic.setFlag(RS2::FlagDeleted);
        CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
        CHECK_FALSE(source.getFlag(RS2::FlagDeleted));
        graphic.delFlag(RS2::FlagDeleted);
        auto* savedParent=source.getParent(); source.setParent(&source);
        CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
        source.setParent(savedParent);
#if defined(FE_TONEAREST) && defined(FE_DOWNWARD)
        {
            struct Restore { int mode=std::fegetround(); ~Restore() { if (mode!=-1) std::fesetround(mode); } } restore;
            if (restore.mode!=-1 && std::fesetround(FE_DOWNWARD)==0) {
                CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
                CHECK(source.getDefinitionPoint()==RS_Vector(100,200));
            }
        }
#endif
        auto* tinyArrow=static_cast<LC_ArrowHeadClosed*>(customArrow->clone());
        tinyArrow->setParent(&source); tinyArrow->scale({0,0},{1.,1e-12}); source.addEntity(tinyArrow);
        CHECK(source.cloneRetainedTranslated({0,0}));
        CHECK_FALSE(source.cloneRetainedTranslated({0,.1}));
        CHECK(source.removeEntity(tinyArrow));
        auto* invalidLine=new RS_Line(&source,{1,1},{2,2});
        RS_Insert empty(nullptr, RS_InsertData{}); empty.calculateBorders();
        REQUIRE_FALSE(empty.getMin().valid); REQUIRE_FALSE(empty.getMax().valid);
        static_cast<RS_Entity&>(*invalidLine)=static_cast<const RS_Entity&>(empty);
        invalidLine->setParent(&source); invalidLine->setLayer(static_cast<RS_Layer*>(nullptr));
        source.addEntity(invalidLine);
        CHECK_FALSE(source.cloneRetainedTranslated({0,0}));
        CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
        CHECK_FALSE(invalidLine->getMin().valid); CHECK_FALSE(invalidLine->getMax().valid);
        CHECK(invalidLine->getStartpoint()==RS_Vector(1,1));
        CHECK(source.removeEntity(invalidLine));
        auto* style=source.getDimStyleOverride(); REQUIRE(style);
        const auto oldStyleName=style->extensionLine()->lineTypeFirstRaw();
        style->extensionLine()->setLineTypeFirst(QString(1048577, QLatin1Char('x')));
        CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
        CHECK(style->extensionLine()->lineTypeFirstRaw().size()==1048577);
        style->extensionLine()->setLineTypeFirst(oldStyleName);
        RS_Insert* sourceGlyph=nullptr;
        std::vector<RS_Entity*> glyphPending{text};
        while (!glyphPending.empty()&&!sourceGlyph) {
            auto* entity=glyphPending.back(); glyphPending.pop_back();
            sourceGlyph=dynamic_cast<RS_Insert*>(entity);
            if (auto* c=dynamic_cast<RS_EntityContainer*>(entity))
                for (auto* nested:*c) if (nested) glyphPending.push_back(nested);
        }
        REQUIRE(sourceGlyph);
        auto* tiny=new RS_Line(sourceGlyph,{0,0},{1e-200,0}); sourceGlyph->addEntity(tiny);
        CHECK_FALSE(source.cloneRetainedTranslated({.1,0}));
        CHECK(tiny->getEndpoint()==RS_Vector(1e-200,0));
        CHECK(sourceGlyph->removeEntity(tiny));
        CHECK_FALSE(source.cloneRetainedTranslated({0,0,1}));
        CHECK_FALSE(source.cloneRetainedTranslated({1e308,0}));
        const auto savedFirst=source.getExtensionPoint1(), savedSecond=source.getExtensionPoint2();
        source.setExtensionPoint1({1,0}); source.setExtensionPoint2({1.+1e-12,0});
        const auto tinyMeasurement=source.getMeasuredValue(); REQUIRE(tinyMeasurement);
        CHECK_FALSE(source.cloneRetainedTranslated({1e4,0}));
        REQUIRE(source.getMeasuredValue()); CHECK(*source.getMeasuredValue()==*tinyMeasurement);
        CHECK(source.getMeasurement()==measure);
        source.setExtensionPoint1(savedFirst); source.setExtensionPoint2(savedSecond);
        auto* secondLabel=static_cast<RS_MText*>(text->clone());
        secondLabel->setParent(&source); source.addEntity(secondLabel);
        CHECK(source.cloneRetainedTranslated({4,8})); // labels share the retained-glyph budget
        CHECK(source.removeEntity(secondLabel));
        auto* unknown=new RS_Insert(&source,RS_InsertData{}); source.addEntity(unknown);
        CHECK_FALSE(source.cloneRetainedTranslated({4,8}));
        CHECK(source.entityAt(source.count()-1)==unknown);
    }
    REQUIRE(result);
    REQUIRE(result->getDimStyleOverride());
    CHECK(result->getDimStyleOverride()->extensionLine()->lineTypeFirstRaw()=="OverrideDash");
    CHECK(result->getMeasurement()==retainedMeasurement);
    CHECK(result->getDefinitionPoint()==RS_Vector(104,208));
    RS_Insert* glyph=nullptr;
    std::vector<RS_Entity*> pending{result.get()};
    while (!pending.empty()&&!glyph) {
        auto* entity=pending.back(); pending.pop_back();
        glyph=dynamic_cast<RS_Insert*>(entity);
        if (auto* container=dynamic_cast<RS_EntityContainer*>(entity))
            for (auto* child:*container) if (child) pending.push_back(child);
    }
    REQUIRE(glyph); REQUIRE(glyph->getBlockForInsert()); CHECK(glyph->tryRefresh());
}

TEST_CASE("Linear dimension stages stale definition and retained cache independently",
          "[text-source][dimension][linear][retained-translation]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    std::unique_ptr<RS_DimLinear> copied;
    {
        lc::test::SourceFonts fonts;
        RS_Graphic graphic; graphic.initForNewDocument();
        RS_DimensionData data;
        data.definitionPoint={0,3}; data.middleOfText={5,3};
        data.style=QStringLiteral("Standard"); data.text=QStringLiteral("<>");
        data.m_dimStyleOverride=std::make_unique<LC_DimStyle>();
        data.m_dimStyleOverride->extensionLine()->setLineTypeFirst("OverrideDash");
        RS_DimLinear source(&graphic,data,{{0,0},{10,0},.3,.1});
        source.setLayer(static_cast<RS_Layer*>(nullptr)); source.update();
        source.getDimStyleOverride()->text()->setModifyCheckMode(LC_DimStyle::ModificationAware::UNSET);
        source.getDimStyleOverride()->arc()->setModifyCheckMode(LC_DimStyle::ModificationAware::ALL);
        REQUIRE(source.count()>0);
        RS_MText* label=nullptr;
        for (auto* child:source) if (!label) label=dynamic_cast<RS_MText*>(child);
        REQUIRE(label); label->setText(QStringLiteral("AB\\P\\S1^2;C")); label->update();
        source.calculateBorders();
        const auto measurement=source.getMeasurement(); REQUIRE(measurement>0.);
        const auto beforeLow=source.getMin(), beforeHigh=source.getMax();
        source.setDefinitionPoint({100,200}); source.setExtensionPoint1({-4,9});
        const auto first=source.getExtensionPoint1(), second=source.getExtensionPoint2();
        const auto middle=source.getMiddleOfText();
        const auto offset=RS_Vector{.25,.5};
        copied=source.cloneRetainedTranslated(offset); REQUIRE(copied);
        const auto exactPoint=[](const RS_Vector& actual, const RS_Vector& expected) {
            CHECK(actual.valid == expected.valid);
            CHECK(actual.x == expected.x); CHECK(actual.y == expected.y); CHECK(actual.z == expected.z);
        };
        CHECK(copied->getParent()==nullptr);
        exactPoint(copied->getDefinitionPoint(), RS_Vector(100.25,200.5));
        exactPoint(copied->getMiddleOfText(), middle+offset);
        exactPoint(copied->getExtensionPoint1(), first+offset);
        exactPoint(copied->getExtensionPoint2(), second+offset);
        CHECK(copied->getAngle()==source.getAngle());
        CHECK(copied->getOblique()==source.getOblique());
        CHECK(copied->getMeasurement()==measurement);
        CHECK(copied->getMin()==beforeLow+offset); CHECK(copied->getMax()==beforeHigh+offset);
        REQUIRE(copied->getDimStyleOverride());
        CHECK(copied->getDimStyleOverride()!=source.getDimStyleOverride());
        CHECK(copied->getDimStyleOverride()->extensionLine()->lineTypeFirstRaw()=="OverrideDash");
        CHECK(copied->getDimStyleOverride()->text()->getModifyCheckMode()==LC_DimStyle::ModificationAware::UNSET);
        CHECK(copied->getDimStyleOverride()->arc()->getModifyCheckMode()==LC_DimStyle::ModificationAware::ALL);
        REQUIRE(copied->count()==source.count());
        for (int i=0; i<source.count(); ++i) {
            const auto* before=source.entityAt(i); const auto* after=copied->entityAt(i);
            REQUIRE(before); REQUIRE(after); CHECK(typeid(*before)==typeid(*after));
            CHECK(after->getParent()==copied.get()); CHECK(after->getPen(false)==before->getPen(false));
            if (const auto* line=dynamic_cast<const RS_Line*>(before)) {
                auto* moved=dynamic_cast<const RS_Line*>(after); REQUIRE(moved);
                exactPoint(moved->getStartpoint(),line->getStartpoint()+offset);
                exactPoint(moved->getEndpoint(),line->getEndpoint()+offset);
            }
            if (const auto* text=dynamic_cast<const RS_MText*>(before)) {
                auto* moved=dynamic_cast<const RS_MText*>(after); REQUIRE(moved);
                exactPoint(moved->getInsertionPoint(),text->getInsertionPoint()+offset);
            }
        }
        CHECK(source.getDefinitionPoint()==RS_Vector(100,200));
        CHECK(source.getExtensionPoint1()==first);
        CHECK(source.cloneRetainedTranslated({0,0}));
        CHECK_FALSE(source.cloneRetainedTranslated({0,0,1}));
        // The caller's budget is shared across aligned and linear dimensions.
        RS_DimAligned aligned(&graphic, data, {{0,0},{10,0}});
        aligned.setLayer(static_cast<RS_Layer*>(nullptr)); aligned.update();
        RS_DimLinear::RetainedDimensionBudget shared; shared.dimensions=1;
        auto firstStage=source.cloneRetainedTranslated({0,0}, shared);
        REQUIRE(firstStage); CHECK(shared.dimensions==0);
        const auto nodesLeft=shared.nodes, glyphNodesLeft=shared.glyphNodes;
        CHECK_FALSE(aligned.cloneRetainedTranslated({0,0}, shared));
        CHECK(shared.nodes==nodesLeft); CHECK(shared.glyphNodes==glyphNodesLeft);
        shared.dimensions=1;
        auto alignedStage=aligned.cloneRetainedTranslated({0,0}, shared);
        REQUIRE(alignedStage); CHECK(shared.dimensions==0);
        CHECK_FALSE(source.cloneRetainedTranslated({0,0}, shared));
        RS_DimLinear::RetainedDimensionBudget budget; budget.dimensions=0;
        CHECK_FALSE(source.cloneRetainedTranslated(offset,budget)); CHECK(budget.dimensions==0);
        auto* unknown=new RS_Insert(&source,RS_InsertData{}); source.addEntity(unknown);
        CHECK_FALSE(source.cloneRetainedTranslated(offset));
        CHECK(source.entityAt(source.count()-1)==unknown);
        CHECK(source.removeEntity(unknown));
        struct DerivedLinear : RS_DimLinear { using RS_DimLinear::RS_DimLinear; };
        DerivedLinear derived(&graphic,data,{{0,0},{10,0},.3,.1});
        RS_DimLinear::RetainedDimensionBudget derivedBudget;
        const auto remainingDimensions=derivedBudget.dimensions;
        CHECK_FALSE(derived.cloneRetainedTranslated({0,0},derivedBudget));
        CHECK(derivedBudget.dimensions==remainingDimensions);
        source.setAngle(std::numeric_limits<double>::quiet_NaN());
        CHECK_FALSE(source.cloneRetainedTranslated(offset));
        source.setAngle(.3);
        source.setOblique(std::numeric_limits<double>::infinity());
        CHECK_FALSE(source.cloneRetainedTranslated(offset));
        CHECK(std::isinf(source.getOblique()));
    }
    REQUIRE(copied); CHECK(copied->getDefinitionPoint()==RS_Vector(100.25,200.5));
    RS_Insert* glyph=nullptr; std::vector<RS_Entity*> pending{copied.get()};
    while (!pending.empty()&&!glyph) {
        auto* entity=pending.back(); pending.pop_back();
        glyph=dynamic_cast<RS_Insert*>(entity);
        if (auto* container=dynamic_cast<RS_EntityContainer*>(entity))
            for (auto* child:*container) if (child) pending.push_back(child);
    }
    REQUIRE(glyph); REQUIRE(glyph->getBlockForInsert()); CHECK(glyph->tryRefresh());
}

TEST_CASE("MText clones preserve retained glyph parent relationships",
          "[text-source][mtext][clone][retained-display]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    std::unique_ptr<RS_Entity> ownedCopy;
    RS_Vector originalBoundsMin, originalBoundsMax;
    RS_Vector firstGlyphPosition;
    {
        RS_MTextData data{RS_Vector{2, 3}, 9., 100., RS_MTextData::VATop,
            RS_MTextData::HALeft, RS_MTextData::LeftToRight, RS_MTextData::AtLeast,
            1., QStringLiteral("AB\\P\\S1^2;C"), QStringLiteral("standard"), 0., RS2::Update};
        RS_MText original{nullptr, data};
        REQUIRE(original.count() >= 2);
        const auto* originalLine = dynamic_cast<const RS_EntityContainer*>(original.entityAt(0));
        REQUIRE(originalLine);
        REQUIRE(originalLine->count() >= 2);
        const auto* originalGlyph = dynamic_cast<const RS_Insert*>(originalLine->entityAt(0));
        REQUIRE(originalGlyph);
        REQUIRE(originalGlyph->getParent() == &original);
        REQUIRE(originalGlyph->getData().blockSource);
        firstGlyphPosition = originalGlyph->getInsertionPoint();
        originalBoundsMin = original.getMin();
        originalBoundsMax = original.getMax();
        // Intentionally leave the display at the old location while changing
        // the text definition; cloning must not regenerate its children.
        original.setInsertionPoint({200, 300});
        ownedCopy.reset(original.clone());
        auto* copy = dynamic_cast<RS_MText*>(ownedCopy.get());
        REQUIRE(copy);
        REQUIRE(copy->count() == original.count());
        CHECK(copy->getInsertionPoint() == RS_Vector(200, 300));
        CHECK(copy->getMin() == originalBoundsMin);
        CHECK(copy->getMax() == originalBoundsMax);
        std::size_t glyphCount = 0, nestedCount = 0;
        const auto compare = [&](const auto& self, const RS_MText& before, const RS_MText& after) -> void {
            REQUIRE(before.count() == after.count());
            for (int i = 0; i < before.count(); ++i) {
                const auto* oldLine = dynamic_cast<const RS_EntityContainer*>(before.entityAt(i));
                const auto* newLine = dynamic_cast<const RS_EntityContainer*>(after.entityAt(i));
                REQUIRE(oldLine); REQUIRE(newLine);
                CHECK(oldLine != newLine);
                CHECK(newLine->getParent() == &after);
                REQUIRE(oldLine->count() == newLine->count());
                for (int j = 0; j < oldLine->count(); ++j) {
                    const auto* oldChild = oldLine->entityAt(j);
                    const auto* newChild = newLine->entityAt(j);
                    REQUIRE(oldChild); REQUIRE(newChild);
                    CHECK(oldChild != newChild);
                    if (oldChild->getParent() == &before) CHECK(newChild->getParent() == &after);
                    else if (oldChild->getParent() == oldLine) CHECK(newChild->getParent() == newLine);
                    if (const auto* oldGlyph = dynamic_cast<const RS_Insert*>(oldChild)) {
                        const auto* newGlyph = dynamic_cast<const RS_Insert*>(newChild);
                        REQUIRE(newGlyph);
                        CHECK(newGlyph->getName() == oldGlyph->getName());
                        CHECK(newGlyph->getInsertionPoint() == oldGlyph->getInsertionPoint());
                        CHECK(newGlyph->getData().blockSource == oldGlyph->getData().blockSource);
                        CHECK(newGlyph->count() == oldGlyph->count());
                        ++glyphCount;
                    }
                    if (const auto* oldNested = dynamic_cast<const RS_MText*>(oldChild)) {
                        const auto* newNested = dynamic_cast<const RS_MText*>(newChild);
                        REQUIRE(newNested);
                        ++nestedCount;
                        self(self, *oldNested, *newNested);
                    }
                }
            }
        };
        compare(compare, original, *copy);
        CHECK(glyphCount >= 5);
        CHECK(nestedCount >= 2);
        RS_MText directCopy{original};
        compare(compare, original, directCopy);
        CHECK(directCopy.getInsertionPoint() == RS_Vector(200, 300));
    }
    auto* copy = dynamic_cast<RS_MText*>(ownedCopy.get());
    REQUIRE(copy);
    const auto* line = dynamic_cast<const RS_EntityContainer*>(copy->entityAt(0));
    REQUIRE(line);
    const auto* glyph = dynamic_cast<const RS_Insert*>(line->entityAt(0));
    REQUIRE(glyph);
    CHECK(glyph->getParent() == copy);
    CHECK(glyph->getInsertionPoint() == firstGlyphPosition);
    CHECK(glyph->count() > 0);
    copy->update(); // A later reflow uses the retained text definition.
    CHECK(copy->getInsertionPoint() == RS_Vector(200, 300));
    const auto* reflowedLine = dynamic_cast<const RS_EntityContainer*>(copy->entityAt(0));
    REQUIRE(reflowedLine);
    const auto* reflowedGlyph = dynamic_cast<const RS_Insert*>(reflowedLine->entityAt(0));
    REQUIRE(reflowedGlyph);
    CHECK(reflowedGlyph->getParent() == copy);
}

TEST_CASE("MText copying does not reparent borrowed display children",
          "[text-source][mtext][clone][retained-display]") {
    REQUIRE(lc::test::ensureSettings());
    lc::test::QuietLog quiet;
    lc::test::SourceFonts fonts;
    RS_MTextData data{RS_Vector{0, 0}, 9., 100., RS_MTextData::VATop,
        RS_MTextData::HALeft, RS_MTextData::LeftToRight, RS_MTextData::AtLeast,
        1., QStringLiteral("A"), QStringLiteral("standard"), 0., RS2::Update};
    RS_MText original{nullptr, data};
    REQUIRE(original.count() == 1);
    auto* originalLine = dynamic_cast<RS_EntityContainer*>(original.entityAt(0));
    REQUIRE(originalLine);
    auto* glyph = dynamic_cast<RS_Insert*>(originalLine->entityAt(0));
    REQUIRE(glyph);
    REQUIRE(glyph->getParent() == &original);
    original.setOwner(false);
    {
        RS_MText copy{original};
        CHECK_FALSE(copy.isOwner());
        CHECK(copy.entityAt(0) == originalLine);
        CHECK(glyph->getParent() == &original);
        std::unique_ptr<RS_Entity> cloned{original.clone()};
        const auto* borrowed = dynamic_cast<const RS_MText*>(cloned.get());
        REQUIRE(borrowed);
        CHECK_FALSE(borrowed->isOwner());
        CHECK(borrowed->entityAt(0) == originalLine);
        CHECK(glyph->getParent() == &original);
    }
    original.setOwner(true);
}
#endif

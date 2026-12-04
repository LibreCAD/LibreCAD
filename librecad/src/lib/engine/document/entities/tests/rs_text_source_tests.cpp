/****************************************************************************
** This file is part of LibreCAD, a 2D CAD program.
** Copyright (C) 2026 LibreCAD.org
** Copyright (C) 2026 Dongxu Li
** SPDX-License-Identifier: GPL-2.0-or-later
****************************************************************************/
#include "lc_textentitystate.h"
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <utility>
#ifndef LC_TEXT_STATE_ONLY
#include "rs_text.h"
#include "rs_mtext.h"
#include "rs_insert.h"
#include "rs_block.h"
#include "rs_blocklist.h"
#include "rs_blocklistlistener.h"
#include "rs_line.h"
#include "rs_layer.h"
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

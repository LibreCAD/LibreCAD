// SPDX-License-Identifier: GPL-2.0-or-later
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QFile>
#include <QTemporaryDir>
#include <QTimer>

#include "lc_actiontestsupport.h"
#include "lc_documentsstorage.h"
#include "lc_layernames.h"
#include "lc_settingguard.h"
#include "qg_filedialog.h"
#include "rs_block.h"
#include "rs_filterdxfrw.h"
#include "rs_graphic.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_settings.h"

namespace {
RS_Layer* addLayer(RS_Graphic& graphic, const QString& name) {
    auto* layer = new RS_Layer(name);
    graphic.addLayer(layer);
    REQUIRE(graphic.findLayer(name) == layer);
    return layer;
}

QByteArray contents(const QString& path) {
    QFile file(path);
    REQUIRE(file.open(QIODevice::ReadOnly));
    return file.readAll();
}

class LayerSave : public LC_DocumentsStorage {
public:
    QString destination;
    RS2::FormatType format = RS2::FormatDXFRW;
    QString details;
    int prompts = 0;
    bool accept = false;
    bool blocked = false;

    bool confirmLayerNames(const QString& message, bool collision) override {
        ++prompts;
        details = message;
        blocked = collision;
        return accept;
    }

    LC_FileDialogService::FileDialogResult askSaveFileDetails(const QString&, RS2::FormatType) override {
        LC_FileDialogService::FileDialogResult result;
        result.filePath = destination;
        result.fileType = format;
        return result;
    }
};
} // namespace

TEST_CASE("Layer compatibility follows the destination and extended name mode", "[layers][layernames]") {
    (void)lc::test::application();
    RS_Graphic g;
    g.initForNewDocument();
    auto* layer = addLayer(g, "HVAC/SUPPLY");
    auto warning = [&] { return LC_LayerNames::warnings(g, RS2::FormatDXFRW); };
    CHECK(warning().contains("HVAC/SUPPLY")); // unused layer
    CHECK(LC_LayerNames::warnings(g, RS2::FormatLFF).isEmpty());
    for (QChar ch : QStringLiteral("<>/\\\":;?*|,=`\t\n\x7f\x85")) {
        layer->setName(QStringLiteral("A") + ch + "B");
        CHECK_FALSE(warning().isEmpty());
    }
    layer->setName("Site 1.Wall+O'Brien");
    CHECK(warning().isEmpty());
    CHECK_FALSE(LC_LayerNames::warnings(g, RS2::FormatDXFRW12).isEmpty());
    CHECK_FALSE(LC_LayerNames::warnings(g, RS2::FormatDXFRW14).isEmpty());
    g.addVariable("$EXTNAMES", 0, 290);
    CHECK_FALSE(warning().isEmpty());
    layer->setName(QString(28, 'A') + "$_-");
    CHECK(warning().isEmpty());
    layer->setName(QString(32, 'A'));
    CHECK_FALSE(warning().isEmpty());
    g.addVariable("$EXTNAMES", 1, 290);
    layer->setName(QString(255, 'A'));
    CHECK(warning().isEmpty());
    layer->setName(QString(256, 'A'));
    CHECK_FALSE(warning().isEmpty());
    layer->setName("site|walls");
    CHECK_FALSE(warning().isEmpty());
    DRW_Layer dependent;
    dependent.name = "site|walls";
    const auto ordinaryPipe = warning();
    dependent.flags = 16;
    g.dwgAdvancedMetadata().addLayerTableEntry(dependent);
    CHECK_FALSE(warning().isEmpty());
    CHECK(warning() != ordinaryPipe);
}

TEST_CASE("A destination that folds layer names is protected before writing", "[layers][layernames]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    RS_Graphic g;
    g.initForNewDocument();
    for (const auto& name : QStringList{"A_B", "a_b"}) {
        auto* layer = addLayer(g, name);
        auto* line = new RS_Line(&g, RS_Vector(1, 2), RS_Vector(3, 4));
        line->setLayer(layer);
        g.addEntity(line);
    }
    const auto path = dir.filePath("drawing.dxf");
    RS_FilterDXFRW writer;
    REQUIRE(writer.fileExport(g, path, RS2::FormatDXFRW));
    const auto original = contents(path);
    CHECK(original.contains("A_B"));
    CHECK(original.contains("a_b"));
    CHECK_FALSE(LC_LayerNames::warnings(g, RS2::FormatDXFRW).isEmpty());
    for (auto type : {RS2::FormatDXFRW12, RS2::FormatDWG, RS2::FormatDWG2004, RS2::FormatDWG2007,
                      RS2::FormatDWG2010, RS2::FormatDWG2013, RS2::FormatDWG2018}) {
        CAPTURE(type);
        CHECK_FALSE(writer.fileExport(g, path, type));
        CHECK(writer.exportReport() == LC_LayerNames::blockingError(g, type));
        CHECK(contents(path) == original);
        LayerSave storage;
        storage.destination = path;
        storage.accept = true;
        storage.format = type;
        bool cancelled = false;
        REQUIRE(storage.saveDocumentAs(&g, nullptr, cancelled));
        CHECK(cancelled);
        CHECK(storage.blocked);
        CHECK(storage.details.contains("A_B"));
        CHECK(storage.details.contains("a_b"));
        CHECK(contents(path) == original);
    }
}

TEST_CASE("Manual save can cancel without modifying the drawing or creating a backup", "[layers][layernames]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    LayerSave storage;
    storage.destination = dir.filePath("original.dxf");
    RS_Graphic g;
    g.initForNewDocument();
    addLayer(g, "<Site/A>");
    g.addEntity(new RS_Line(&g, RS_Vector(0, 0), RS_Vector(1, 1)));
    g.setModified(true);
    bool cancelled = false;
    const auto oldName = g.getFilename();
    REQUIRE(storage.saveDocumentAs(&g, nullptr, cancelled));
    CHECK(cancelled);
    CHECK(storage.details.contains("<Site/A>"));
    CHECK(g.isModified());
    CHECK(g.getFilename() == oldName);
    CHECK_FALSE(QFile::exists(storage.destination));
    CHECK_FALSE(storage.saveBlockAs(&g, storage.destination));
    CHECK_FALSE(storage.exportGraphics(&g, storage.destination, RS2::FormatDXFRW));
    CHECK(g.getFilename() == oldName);
    CHECK(storage.prompts == 3);
    storage.accept = true;
    REQUIRE(storage.saveDocumentAs(&g, nullptr, cancelled));
    REQUIRE_FALSE(cancelled);
    const auto original = contents(storage.destination);
    CHECK(original.contains("<Site/A>"));
    storage.accept = false;
    g.setModified(true);
    REQUIRE(storage.saveDocument(&g, nullptr, cancelled));
    CHECK(cancelled);
    CHECK(g.isModified());
    CHECK(contents(storage.destination) == original);
    CHECK(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size() == 1);
    QString autosave;
    REQUIRE(storage.autoSaveDocument(&g, nullptr, autosave));
    CHECK(storage.prompts == 5);
    CHECK(contents(autosave).contains("<Site/A>"));
}

TEST_CASE("Batch layer edits keep typed references and table records with their layers", "[layers][layernames]") {
    (void)lc::test::application();
    RS_Graphic g;
    g.initForNewDocument();
    auto* a = addLayer(g, "A");
    auto* b = addLayer(g, "B");
    DRW_Layer record;
    record.name = "A";
    record.handle = 17;
    auto reference = std::make_unique<DRW_Variant>(1003, std::string("C"), true);
    reference->setDwgRawLayerReference(0xC, DRW::AC1021);
    reference->setLayerRefName("B");
    REQUIRE(record.addExtData(std::move(reference)));
    g.dwgAdvancedMetadata().addLayerTableEntry(record);
    record.name = "B";
    record.handle = 18;
    g.dwgAdvancedMetadata().addLayerTableEntry(record);

    auto* block = new RS_Block(&g, RS_BlockData("test", RS_Vector(0, 0), false));
    REQUIRE(g.addBlock(block));
    auto* line = new RS_Line(block, RS_Vector(1, 2), RS_Vector(3, 4));
    block->addEntity(line);
    auto shared = std::make_shared<DRW_Variant>(1003, std::string("A"));
    auto unresolved = std::make_shared<DRW_Variant>(1003, std::string("B"));
    unresolved->setDwgRawLayerReference(42, DRW::AC1021);
    line->setDrwExtData({shared, unresolved, std::make_shared<DRW_Variant>(1000, std::string("A"))});
    CHECK(LC_LayerNames::warnings(g, RS2::FormatDXFRW).isEmpty());
    REQUIRE(g.getLayerList()->renameLayers({{a, "B"}, {b, "C"}}));
    CHECK(LC_LayerNames::warnings(g, RS2::FormatDXFRW).isEmpty());
    CHECK(g.findLayer("B") == a);
    CHECK(g.findLayer("C") == b);
    CHECK(*shared->content.s == "A");
    const auto& data = line->getDrwExtData();
    REQUIRE(data.size() == 3);
    CHECK(*data[0]->content.s == "B");
    CHECK(data[1]->activeDwgLayerReference().has_value());
    CHECK(*data[2]->content.s == "A");
    const auto& metadata = g.dwgAdvancedMetadata();
    CHECK_FALSE(metadata.findLayerTableEntryByName("A"));
    const auto* renamed = metadata.findLayerTableEntryByName("B");
    REQUIRE(renamed);
    CHECK(renamed->name == "B");
    CHECK(renamed->handle == 17);
    REQUIRE(renamed->extData.size() == 1);
    CHECK(*renamed->extData.front()->content.s == "C");
    CHECK_FALSE(renamed->extData.front()->activeDwgLayerReference().has_value());
    REQUIRE(metadata.findLayerTableEntryByName("C"));
    CHECK(metadata.findLayerTableEntryByName("C")->handle == 18);
}

TEST_CASE("A manual correction preserves 1003 and leaves literal 1000 text alone", "[layers][layernames]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    RS_Graphic g;
    g.initForNewDocument();
    auto* layer = addLayer(g, "A/B");
    auto* line = new RS_Line(&g, RS_Vector(1, 2), RS_Vector(3, 4));
    line->setLayer(g.findLayer("0"));
    g.addEntity(line);
    line->setDrwExtData({std::make_shared<DRW_Variant>(1001, std::string("ACAD")),
                         std::make_shared<DRW_Variant>(1003, std::string("A/B")),
                         std::make_shared<DRW_Variant>(1000, std::string("A/B"))});
    RS_Layer edited(*layer);
    for (const auto& name : QStringList{"temp", "A_B"}) {
        edited.setName(name);
        g.editLayer(layer, edited);
    }
    const auto type = GENERATE(RS2::FormatDXFRW, RS2::FormatDWG2007);
    const auto path = dir.filePath(type == RS2::FormatDXFRW ? "out.dxf" : "out.dwg");
    RS_FilterDXFRW writer, reader;
    REQUIRE(writer.fileExport(g, path, type));
    RS_Graphic reopened;
    REQUIRE(reader.fileImport(reopened, path, type));
    REQUIRE(reopened.findLayer("A_B"));
    REQUIRE(reopened.count() == 1);
    const auto& values = reopened.entityAt(0)->getDrwExtData();
    REQUIRE(values.size() == 3);
    REQUIRE(values[1]->code() == 1003);
    CHECK(*values[1]->content.s == "A_B");
    REQUIRE(values[2]->code() == 1000);
    CHECK(*values[2]->content.s == "A/B");
}

TEST_CASE("DWG naming mode changes only the EXTNAMES header bit", "[layers][layernames][dwg]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto type = GENERATE(RS2::FormatDWG, RS2::FormatDWG2004, RS2::FormatDWG2007,
                               RS2::FormatDWG2010, RS2::FormatDWG2013, RS2::FormatDWG2018);
    RS_Graphic g;
    g.initForNewDocument();
    g.addEntity(new RS_Line(&g, RS_Vector(0, 0), RS_Vector(1, 1)));
    const auto path = dir.filePath("flags.dwg");
    for (int mode : {-1, 0, 1}) {
        CAPTURE(mode, type);
        if (mode != -1) {
            g.dwgAdvancedMetadata().setHeaderFlags(mode ? 0x221d : 0x2a1d);
            g.addVariable("$EXTNAMES", mode, 290);
        }
        RS_FilterDXFRW writer, reader;
        REQUIRE(writer.fileExport(g, path, type));
        RS_Graphic reopened;
        REQUIRE(reader.fileImport(reopened, path, type));
        CHECK(reopened.getVariableInt("$EXTNAMES", -1) == (mode != 0 ? 1 : 0));
        CHECK(reopened.dwgAdvancedMetadata().headerFlags() == (mode == -1 ? 0x0800 : mode ? 0x2a1d : 0x221d));
    }
}

TEST_CASE("Only modern DXF outputs carry EXTNAMES", "[layers][layernames]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    RS_Graphic g;
    g.initForNewDocument();
    g.addVariable("$EXTNAMES", 0, 290);
    const auto path = dir.filePath("flags.dxf");
    for (auto type : {RS2::FormatDXFRW12, RS2::FormatDXFRW14, RS2::FormatDXFRW2000, RS2::FormatDXFRW}) {
        CAPTURE(type);
        RS_FilterDXFRW writer;
        REQUIRE(writer.fileExport(g, path, type));
        const bool modern = type == RS2::FormatDXFRW2000 || type == RS2::FormatDXFRW;
        CHECK(contents(path).contains("$EXTNAMES") == modern);
    }
}

TEST_CASE("Layer references use the drawing's Unicode lookup even inside blocks", "[layers][layernames]") {
    (void)lc::test::application();
    RS_Graphic g;
    g.initForNewDocument();
    auto* block = new RS_Block(&g, RS_BlockData("test", RS_Vector(0, 0), false));
    REQUIRE(g.addBlock(block));
    auto* line = new RS_Line(block, RS_Vector(1, 2), RS_Vector(3, 4));
    block->addEntity(line);
    const QString spelling = QStringLiteral("Cafe\u0301");
    line->setDrwExtData({std::make_shared<DRW_Variant>(1003, spelling.toStdString())});
    CHECK(LC_LayerNames::warnings(g, RS2::FormatDXFRW).contains(spelling));
    line->markDeleted();
    CHECK(LC_LayerNames::warnings(g, RS2::FormatDXFRW).isEmpty());
    auto* layer = addLayer(g, spelling.normalized(QString::NormalizationForm_C));
    CHECK(LC_LayerNames::warnings(g, RS2::FormatDXFRW).isEmpty());
    g.editLayer(layer, RS_Layer("Cafe"));
    line->markLive();
    REQUIRE(line->getDrwExtData().size() == 1);
    CHECK(*line->getDrwExtData().front()->content.s == "Cafe");
    CHECK(LC_LayerNames::warnings(g, RS2::FormatDXFRW).isEmpty());
}

TEST_CASE("A rejected rename preserves every layer and its references", "[layers][layernames]") {
    (void)lc::test::application();
    RS_Graphic g;
    g.initForNewDocument();
    auto* a = addLayer(g, "A");
    auto* b = addLayer(g, "B");
    auto* line = new RS_Line(&g, RS_Vector(0, 0), RS_Vector(1, 2));
    g.addEntity(line);
    line->setDrwExtData({std::make_shared<DRW_Variant>(1003, std::string("A"))});
    DRW_Layer record;
    record.name = "B";
    record.handle = 17;
    g.dwgAdvancedMetadata().addLayerTableEntry(record);
    g.setModified(false);

    SECTION("Single edit onto an occupied layer") {
        g.editLayer(a, RS_Layer("B"));
    }
    SECTION("Two spellings of the same destination") {
        CHECK_FALSE(g.getLayerList()->renameLayers({{a, QStringLiteral("Caf\u00e9")},
                                                    {b, QStringLiteral("Cafe\u0301")}}));
    }
    SECTION("A foreign layer in the batch") {
        RS_Layer other("Other");
        CHECK_FALSE(g.getLayerList()->renameLayers({{a, "C"}, {&other, "D"}}));
    }
    CHECK(g.findLayer("A") == a);
    CHECK(g.findLayer("B") == b);
    const auto* kept = g.dwgAdvancedMetadata().findLayerTableEntryByName("B");
    REQUIRE(kept);
    CHECK(kept->handle == 17);
    CHECK(*line->getDrwExtData().front()->content.s == "A");
    CHECK_FALSE(g.isModified());
}

TEST_CASE("A writer cannot truncate a layer name or split a DXF record", "[layers][layernames]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    RS_Graphic g;
    g.initForNewDocument();
    auto* layer = addLayer(g, "A_B");
    const auto type = GENERATE(RS2::FormatDXFRW, RS2::FormatDXFRW12, RS2::FormatDWG);
    const auto path = dir.filePath(type == RS2::FormatDWG ? "test.dwg" : "test.dxf");
    RS_FilterDXFRW writer;
    REQUIRE(writer.fileExport(g, path, type));
    const auto original = contents(path);
    for (QChar ch : {QChar(0), QChar('\r'), QChar('\n')}) {
        if (type == RS2::FormatDWG && ch != QChar::Null) {
            continue;
        }
        layer->setName(QStringLiteral("A") + ch + "B");
        CHECK_FALSE(writer.fileExport(g, path, type));
        CHECK_FALSE(writer.exportReport().isEmpty());
        LayerSave storage;
        storage.accept = true;
        CHECK_FALSE(storage.saveBlockAs(&g, path, type));
        CHECK(storage.blocked);
        CHECK(contents(path) == original);
    }
    layer->setName("A_B");
    REQUIRE(writer.fileExport(g, path, type));
    CHECK(writer.exportReport().isEmpty());
}

TEST_CASE("Block save checks the selected format and writes that format", "[layers][layernames][block]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    RS_Graphic g;
    g.initForNewDocument();
    addLayer(g, "Site A");
    g.addEntity(new RS_Line(&g, RS_Vector(1, 2), RS_Vector(3, 4)));
    LayerSave storage;
    const auto dxf = dir.filePath("block.dxf");
    CHECK_FALSE(storage.saveBlockAs(&g, dxf, RS2::FormatDXFRW12));
    CHECK(storage.details.contains("Site A"));
    CHECK_FALSE(QFile::exists(dxf));
    storage.accept = true;
    REQUIRE(storage.saveBlockAs(&g, dxf, RS2::FormatDXFRW12));
    CHECK(contents(dxf).contains("AC1009"));

    lc::test::SettingGuard savePath{RS_SETTINGS, "Paths", "Save"};
    savePath.set(dir.path());
    lc::test::SettingGuard qtDialog{RS_SETTINGS, "Defaults", "UseQtFileOpenDialog"};
    qtDialog.set(true);
    QG_FileDialog dialog(nullptr, {}, QG_FileDialog::BlockFile);
    QTimer::singleShot(0, &dialog, [&dialog] {
        const auto filter = dialog.nameFilters().filter("*.dwg").value(0);
        dialog.selectNameFilter(filter);
        dialog.filterSelected(filter);
        dialog.selectFile("sample");
        QMetaObject::invokeMethod(&dialog, "accept");
    });
    QTimer::singleShot(5000, &dialog, &QDialog::reject);
    auto format = RS2::FormatUnknown;
    const auto path = dialog.getSaveFile(&format, "sample");
    REQUIRE(format == RS2::FormatDWG);
    REQUIRE(QFileInfo(path).fileName() == "sample.dwg");
    REQUIRE(QFileInfo(path).absoluteDir().canonicalPath() == QDir(dir.path()).canonicalPath());
    REQUIRE(storage.saveBlockAs(&g, path, format));
    CHECK(contents(path).startsWith("AC1015"));
    CHECK(storage.prompts == 2);
}

TEST_CASE("A resolved DWG layer name can match the original handle", "[layers][layernames][dwg]") {
    (void)lc::test::application();
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    // First rename to the handle spelling after import. Then read a layer
    // already named that way, without assuming a particular handle allocation.
    QString name = "Pipes";
    for (int pass = 0; pass < 2; ++pass) {
        RS_Graphic g;
        g.initForNewDocument();
        addLayer(g, name);
        auto* line = new RS_Line(&g, RS_Vector(1, 2), RS_Vector(3, 4));
        g.addEntity(line);
        line->setDrwExtData({std::make_shared<DRW_Variant>(1001, std::string("ACAD")),
                             std::make_shared<DRW_Variant>(1003, name.toStdString())});
        const auto path = dir.filePath(QString::number(pass) + ".dwg");
        RS_FilterDXFRW writer, reader;
        REQUIRE(writer.fileExport(g, path, RS2::FormatDWG2007));
        RS_Graphic reopened;
        REQUIRE(reader.fileImport(reopened, path, RS2::FormatDWG2007));
        const auto* record = reopened.dwgAdvancedMetadata().findLayerTableEntryByName(name.toStdString());
        REQUIRE(record);
        const auto hex = QString::number(record->handle, 16).toUpper();
        REQUIRE(reopened.count() == 1);
        auto* entity = reopened.entityAt(0);
        REQUIRE(entity->getDrwExtData().size() == 2);
        auto* layer = reopened.findLayer(name);
        REQUIRE(layer);
        if (pass == 0) {
            reopened.editLayer(layer, RS_Layer(hex));
        } else {
            REQUIRE(name == hex);
        }
        CHECK_FALSE(entity->getDrwExtData()[1]->activeDwgLayerReference().has_value());
        reopened.editLayer(layer, RS_Layer("Pipes_New"));
        CHECK(*entity->getDrwExtData()[1]->content.s == "Pipes_New");
        name = hex;
    }
}

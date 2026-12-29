// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreCAD.org
// Copyright (C) 2026 Dongxu Li

#include <limits>
#include <memory>
#include <utility>

#include <QFileInfo>
#include <QLibraryInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>
#include <QTranslator>
#include <QtTest>
#include <QtWidgets>

#include "doc_plugin_interface.h"
#include "dwgreader.h"
#include "lc_actiongroupmanager.h"
#include "widgetcreator.h"
#include "lc_actiondrawrectangle2points.h"
#include "lc_actiondrawrectangle3points.h"
#include "lc_actionmodifylinejoin.h"
#include "lc_hyperbola.h"
#include "lc_layertreemodel.h"
#include "lc_layertreeview.h"
#include "lc_layertreewidget.h"
#include "lc_releasechecker.h"
#include "lc_storepackage.h"
#include "lc_widgetfactory.h"
#include "lc_widgetoptionsdialog.h"
#include "picfile.h"
#include "qc_applicationwindow.h"
#include "qc_mdiwindow.h"
#include "qg_actionhandler.h"
#include "qg_commandedit.h"
#include "qg_commandwidget.h"
#include "qg_colorbox.h"
#include "qg_widthbox.h"
#include "qg_dlghatch.h"
#include "qg_dlgimageoptions.h"
#include "qg_dlginitial.h"
#include "qg_dlgoptionsdrawing.h"
#include "qg_dlgoptionsgeneral.h"
#include "qg_layerwidget.h"
#include "qg_graphicview.h"
#include "rs_actiondimension.h"
#include "rs_actionmodifystretch.h"
#include "rs_block.h"
#include "rs_circle.h"
#include "rs_coordinateevent.h"
#include "rs_commands.h"
#include "rs_creation.h"
#include "rs_debug.h"
#include "rs_fileio.h"
#include "rs_filterdxf1.h"
#include "rs_filterdxfrw.h"
#include "rs_fontlist.h"
#include "rs_graphic.h"
#include "rs_hatch.h"
#include "rs_information.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_line.h"
#include "rs_modification.h"
#include "rs_painterqt.h"
#include "rs_patternlist.h"
#include "rs_selection.h"
#include "rs_settings.h"
#include "rs_staticgraphicview.h"
#include "rs_system.h"

namespace {
struct TrackpadFixture {
    RS_Graphic graphic;
    QG_GraphicView view{nullptr, {}, &graphic};

    explicit TrackpadFixture(bool bars = false) {
        view.move(4000, 4000);
        view.resize(800, 600);
        if (bars) view.addScrollbars();
        view.setDeviceName("Trackpad");
    }
};

void trackpadWheel(QG_GraphicView* view, QPoint pixels, QPoint angles = {}, Qt::ScrollPhase phase = Qt::NoScrollPhase,
                   Qt::KeyboardModifiers modifiers = Qt::NoModifier, QPoint pos = {207, 151}) {
    QWheelEvent wheel(QPointF(pos), QPointF(view->mapToGlobal(pos)), pixels, angles, Qt::NoButton,
                      modifiers, phase, false);
    QApplication::sendEvent(view, &wheel);
}

void pinch(QG_GraphicView* view, double delta, QPoint pos = {207, 151},
           Qt::NativeGestureType type = Qt::ZoomNativeGesture) {
    QTouchDevice pad;
    pad.setType(QTouchDevice::TouchPad);
    QNativeGestureEvent event(type, &pad, pos, pos, view->mapToGlobal(pos), delta, 0, 0);
    QApplication::sendEvent(view, &event);
}


class ImageAutoTranslator : public QTranslator {
public:
    explicit ImageAutoTranslator(QString value) : value(std::move(value)) {}
    bool isEmpty() const override { return false; }
    QString translate(const char* context, const char* source, const char*, int) const override
    {
        return qstrcmp(context, "QG_ImageOptionsDialog") == 0 && qstrcmp(source, "auto") == 0
            ? value : QString();
    }
private:
    QString value;
};

class LoopContainer : public RS_EntityContainer {
public:
    using RS_EntityContainer::getLoops;
};

class RectangleAction : public LC_ActionDrawRectangle3Points {
public:
    using LC_ActionDrawRectangle3Points::LC_ActionDrawRectangle3Points;
    using LC_ActionDrawRectangle3Points::createPolyline;
    using LC_ActionDrawRectangle3Points::doGetRelativeZeroAfterTrigger;
    using LC_ActionDrawRectangle3Points::doInitialSnapToRelativeZero;
    using LC_ActionDrawRectangle3Points::processCommandValue;
};

class LineJoinAction : public LC_ActionModifyLineJoin {
public:
    using LC_ActionModifyLineJoin::LC_ActionModifyLineJoin;
    using LC_ActionModifyLineJoin::doOnLeftMouseButtonRelease;
    using LC_ActionModifyLineJoin::doPreparePreviewEntities;
};

bool saveLibrary(const QString& path, const RS_LineData& data,
                 const QStringList& blocks = {}, bool reserveSuffix = false)
{
    RS_Graphic source;
    source.newDoc();
    source.setUnit(RS2::Millimeter);
    for (const QString& name : blocks) {
        source.addBlock(new RS_Block(&source, RS_BlockData(name, {0, 0}, false)));
    }
    RS_EntityContainer* parent = blocks.isEmpty() ? static_cast<RS_EntityContainer*>(&source)
                                                 : source.findBlock(blocks.first());
    auto* line = new RS_Line(parent, data);
    line->setLayer(source.findLayer("0"));
    parent->addEntity(line);
    for (int i = 0; i < blocks.size(); ++i) {
        RS_EntityContainer* owner = i + 1 < blocks.size()
            ? source.findBlock(blocks.at(i + 1)) : static_cast<RS_EntityContainer*>(&source);
        const RS_Vector point = owner == &source ? RS_Vector(3, 4) : RS_Vector(0, 0);
        auto* insert = new RS_Insert(owner, RS_InsertData(blocks.at(i), point, {1, 1}, 0, 1, 1, {0, 0}));
        insert->setLayer(source.findLayer("0"));
        owner->addEntity(insert);
        insert->update();
    }
    if (reserveSuffix) {
        source.addBlock(new RS_Block(&source, RS_BlockData("part-0", {0, 0}, false)));
    }
    return source.saveAs(path, RS2::FormatDXFRW, true);
}

const RS_Line* libraryLine(RS_Insert* insert, unsigned depth)
{
    insert->update();
    RS_Entity* entity = insert;
    for (unsigned i = 0; i <= depth; ++i) {
        if (!entity || entity->rtti() != RS2::EntityInsert || static_cast<RS_Insert*>(entity)->count() != 1u) {
            return nullptr;
        }
        entity = static_cast<RS_Insert*>(entity)->entityAt(0);
    }
    return entity && entity->rtti() == RS2::EntityLine ? static_cast<RS_Line*>(entity) : nullptr;
}

// The unit of a new drawing and the paper size remembered for it, pinned for a
// test and put back afterwards.
class PaperDefaults {
public:
    explicit PaperDefaults(const QString& unit)
        : saved{entry("/Defaults", "/Unit"), entry("/Print", "/PaperSizeX"), entry("/Print", "/PaperSizeY")}
    {
        set(unit, "210", "297");
    }
    ~PaperDefaults() { set(saved[0], saved[1], saved[2]); }

    static QString entry(const QString& group, const QString& key)
    {
        auto guard = RS_SETTINGS->beginGroupGuard(group);
        return RS_SETTINGS->readEntry(key);
    }

private:
    static void set(const QString& unit, const QString& width, const QString& height)
    {
        {
            auto guard = RS_SETTINGS->beginGroupGuard("/Defaults");
            RS_SETTINGS->writeEntry("/Unit", unit);
        }
        auto guard = RS_SETTINGS->beginGroupGuard("/Print");
        RS_SETTINGS->writeEntry("/PaperSizeX", width);
        RS_SETTINGS->writeEntry("/PaperSizeY", height);
    }

    const QStringList saved;
};

// A new drawing in the application window, and its command line to type into.  The drawing is
// closed without asking to save it.
class CommandLineDrawing {
public:
    CommandLineDrawing()
        : window(QC_ApplicationWindow::getAppWindow().get())
        , drawing(window->slotFileNew())
        , commands(window->findChild<QG_CommandWidget*>())
        , handler(window->findChild<QG_ActionHandler*>())
    {}
    ~CommandLineDrawing()
    {
        if (drawing != nullptr) {
            graphic()->setModified(false);
        }
        window->slotFileCloseAll();
    }

    bool ready() const { return drawing != nullptr && commands != nullptr && handler != nullptr; }
    RS_Graphic* graphic() const { return drawing->getGraphic(); }

    // typed and entered, as at the keyboard
    void type(const char* text)
    {
        commands->leCommand->clear();
        QTest::keyClicks(commands->leCommand, text);
        QTest::keyClick(commands->leCommand, Qt::Key_Return);
    }

    RS_Vector relativeZero() const { return graphic()->getGraphicView()->getRelativeZero(); }

    // the lower left and the upper right corner of what is drawn
    std::pair<RS_Vector, RS_Vector> bounds() const
    {
        graphic()->calculateBorders();
        return {graphic()->getMin(), graphic()->getMax()};
    }

    QC_ApplicationWindow* const window;
    QC_MDIWindow* const drawing;
    QG_CommandWidget* const commands;
    QG_ActionHandler* const handler;
};

} // namespace

class LC_StaticAnalysisTests : public QObject {
    Q_OBJECT

    QTemporaryDir directory;

    // Widget Options is modal: the dialog is changed from a timer, then OK or Cancel is pressed.
    template <typename Change>
    void widgetOptions(const Change& change, const bool ok = true)
    {
        QTimer answer;
        connect(&answer, &QTimer::timeout, [&] {
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                auto* dialog = qobject_cast<LC_WidgetOptionsDialog*>(widget);
                if (dialog == nullptr || !dialog->isVisible()) continue;
                answer.stop();
                change(dialog);
                if (ok) dialog->accept();
                else dialog->reject();
            }
        });
        answer.start(10);
        QC_ApplicationWindow::getAppWindow()->widgetOptionsDialog();
    }

    QString writeStyleSheet(const QString& name, const QByteArray& content)
    {
        const QString file = directory.filePath(name);
        QFile sheet(file);
        if (!sheet.open(QIODevice::WriteOnly) || sheet.write(content) != content.size()) return QString();
        return file;
    }

    static void clearStyleSheetSettings()
    {
        QSettings settings;
        settings.remove("Widgets/StyleSheet");
        settings.remove("Widgets/AllowStyleSheet");
        qApp->setStyleSheet(QString());
    }

private slots:
    void imageExportAutoRespectsTranslation()
    {
        // RS_Settings caches by bare key across groups. A separate test process
        // keeps its cache and settings changes out of the rest of this suite.
        if (qEnvironmentVariableIntValue("LIBRECAD_TEST_IMAGE_AUTO_CHILD") != 1) {
            QProcess process;
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert("LIBRECAD_TEST_IMAGE_AUTO_CHILD", "1");
            process.setProcessEnvironment(environment);
            process.setProcessChannelMode(QProcess::MergedChannels);
            process.start(QCoreApplication::applicationFilePath(), {"imageExportAutoRespectsTranslation"});
            QVERIFY2(process.waitForFinished(60000), qPrintable(process.errorString()));
            const QByteArray output = process.readAll();
            QVERIFY2(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0, output.constData());
            return;
        }

        ImageAutoTranslator first(QString::fromUtf8("تلقائي"));
        ImageAutoTranslator second(QString::fromUtf8("αυτόματο"));
        const auto cleanup = qScopeGuard([&] {
            QCoreApplication::removeTranslator(&first);
            QCoreApplication::removeTranslator(&second);
        });
        const auto setResolution = [](const QString& value) {
            RS_SETTINGS->beginGroup("/Export");
            RS_SETTINGS->writeEntry("/UseResolution", 1);
            RS_SETTINGS->writeEntry("/Resolution", value);
            RS_SETTINGS->endGroup();
        };
        const auto savedResolution = [] {
            RS_SETTINGS->beginGroup("/Export");
            const QString value = RS_SETTINGS->readEntry("/Resolution");
            RS_SETTINGS->endGroup();
            return value;
        };

        // The original English interface continues to select and save auto.
        setResolution("1");
        {
            QG_ImageOptionsDialog dialog;
            dialog.setGraphicSize(RS_Vector(100, 50));
            QCOMPARE(dialog.cbResolution->itemText(0), QString("auto"));
            dialog.leWidth->setText("321");
            QCOMPARE(dialog.cbResolution->currentText(), QString("auto"));
            QCOMPARE(dialog.getSize(), QSize(321, 50));
            dialog.ok();
            QCOMPARE(savedResolution(), QString("auto"));
        }

        QVERIFY(QCoreApplication::installTranslator(&first));
        setResolution("1");
        {
            QG_ImageOptionsDialog dialog;
            dialog.setGraphicSize(RS_Vector(100, 50));
            QCOMPARE(dialog.cbResolution->itemText(0), QString::fromUtf8("تلقائي"));
            dialog.leWidth->setText("321");
            QCOMPARE(dialog.cbResolution->currentText(), dialog.cbResolution->itemText(0));
            QCOMPARE(dialog.getSize(), QSize(321, 50));
            dialog.ok();
            QCOMPARE(savedResolution(), QString("auto"));
        }

        // Stored English auto is locale-independent when a dialog is reopened.
        QVERIFY(QCoreApplication::removeTranslator(&first));
        QVERIFY(QCoreApplication::installTranslator(&second));
        setResolution("auto");
        {
            QG_ImageOptionsDialog dialog;
            QCOMPARE(dialog.cbResolution->currentText(), QString::fromUtf8("αυτόματο"));
            dialog.ok();
            QCOMPARE(savedResolution(), QString("auto"));
        }

        // An editable value is not auto merely because the combo's index was auto.
        setResolution("auto");
        {
            QG_ImageOptionsDialog dialog;
            dialog.cbResolution->setEditText("2+3");
            QCOMPARE(dialog.cbResolution->currentText(), QString("2+3"));
            dialog.ok();
            QCOMPARE(savedResolution(), QString("2+3"));
        }
        setResolution("2");
        {
            QG_ImageOptionsDialog dialog;
            QCOMPARE(dialog.cbResolution->currentText(), QString("2"));
            dialog.ok();
            QCOMPARE(savedResolution(), QString("2"));
        }
    }

    void translatedActionCategoriesRetainTheirActions()
    {
        const QString lrelease = QLibraryInfo::location(QLibraryInfo::BinariesPath) + "/lrelease";
        if (!QFileInfo::exists(lrelease) && !QFileInfo::exists(lrelease + ".exe")) {
            QSKIP("Qt lrelease is not installed");
        }
        for (const QString& locale : {QStringLiteral("fr"), QStringLiteral("es"), QStringLiteral("es_do")}) {
            const QString ts = QFINDTESTDATA("../../../ts/librecad_" + locale + ".ts");
            QVERIFY2(!ts.isEmpty(), "Could not find translation catalog");
            QProcess process;
            process.start(lrelease, {ts, "-qm", directory.filePath("category_" + locale + ".qm")});
            QVERIFY(process.waitForFinished(30000));
            QCOMPARE(process.exitStatus(), QProcess::NormalExit);
            QCOMPARE(process.exitCode(), 0);
        }

        QTranslator french, spanishBase, spanishRegional;
        QVERIFY(french.load(directory.filePath("category_fr.qm")));
        QVERIFY(spanishBase.load(directory.filePath("category_es.qm")));
        QVERIFY(spanishRegional.load(directory.filePath("category_es_do.qm")));
        const auto removeTranslators = qScopeGuard([&] {
            qApp->removeTranslator(&spanishRegional);
            qApp->removeTranslator(&spanishBase);
            qApp->removeTranslator(&french);
        });
        const QString settingsGroup = QStringLiteral("CategoryTranslationTest");
        QSettings settings;
        settings.remove(settingsGroup);
        const auto removeSettings = qScopeGuard([&] { settings.remove(settingsGroup); });
        auto* window = QC_ApplicationWindow::getAppWindow().get();
        QVERIFY(window != nullptr);
        const QStringList ids{"category-file-action", "category-edit-action", "category-view-action", "category-line-action"};

        const auto exercise = [&](const QStringList& expected, bool create) {
            LC_ActionGroupManager manager(window);
            const QList<QActionGroup*> groups{manager.file, manager.edit, manager.view, manager.line};
            QMap<QString, QAction*> actions;
            for (int i = 0; i < groups.size(); ++i) {
                QCOMPARE(groups.at(i)->objectName(), expected.at(i));
                auto* action = new QAction(ids.at(i), &manager);
                action->setObjectName(ids.at(i));
                groups.at(i)->addAction(action);
                actions.insert(ids.at(i), action);
            }
            const auto categories = manager.allGroups();
            QCOMPARE(categories.size(), 21);
            QVERIFY(!categories.contains(QCoreApplication::translate("QObject", "All")));
            WidgetCreator creator(nullptr, actions, categories);
            creator.addCustomWidgets(settingsGroup);
            auto* list = creator.findChild<QListWidget*>("offered_actions");
            auto* combo = creator.findChild<QComboBox*>("combo");
            QVERIFY(list != nullptr);
            QVERIFY(combo != nullptr);
            if (create) {
                for (int i = 0; i < groups.size(); ++i) {
                    QVERIFY(QMetaObject::invokeMethod(&creator, "setCategory", Q_ARG(QString, expected.at(i))));
                    QCOMPARE(list->count(), 1);
                    QCOMPARE(list->item(0)->whatsThis(), ids.at(i));
                }
                const QString all = QCoreApplication::translate("QObject", "All");
                QVERIFY(QMetaObject::invokeMethod(&creator, "setCategory", Q_ARG(QString, all)));
                QCOMPARE(list->count(), 4);
                QVERIFY(QMetaObject::invokeMethod(&creator, "setCategory", Q_ARG(QString, expected.at(0))));
                list->setCurrentRow(0);
                QVERIFY(QMetaObject::invokeMethod(&creator, "addChosenAction"));
                combo->setEditText("sample");
                QVERIFY(QMetaObject::invokeMethod(&creator, "createWidget"));
                QCOMPARE(settings.value(settingsGroup + "/sample").toStringList(), QStringList{ids.at(0)});
            } else {
                QVERIFY(QMetaObject::invokeMethod(&creator, "setLists", Q_ARG(QString, QStringLiteral("sample"))));
                QCOMPARE(creator.getChosenActions(), QStringList{ids.at(0)});
                QVERIFY(QMetaObject::invokeMethod(&creator, "setCategory", Q_ARG(QString, expected.at(1))));
                QCOMPARE(list->count(), 1);
                QCOMPARE(list->item(0)->whatsThis(), ids.at(1));
            }
        };

        QVERIFY(qApp->installTranslator(&french));
        exercise({QString::fromUtf8("Fichier"), QString::fromUtf8("Édition"), QString::fromUtf8("Vue"), QString::fromUtf8("Ligne")}, true);
        QVERIFY(qApp->removeTranslator(&french));
        QVERIFY(qApp->installTranslator(&spanishBase));
        QVERIFY(qApp->installTranslator(&spanishRegional));
        exercise({QString::fromUtf8("Archivo"), QString::fromUtf8("Editar"), QString::fromUtf8("Ver"), QString::fromUtf8("Línea")}, false);
    }

    void regionalTranslationsUseBaseAndRegionalCatalogs()
    {
        const QString lrelease = QLibraryInfo::location(QLibraryInfo::BinariesPath) + "/lrelease";
        if (!QFileInfo::exists(lrelease) && !QFileInfo::exists(lrelease + ".exe")) {
            QSKIP("Qt lrelease is not installed");
        }

        const auto compile = [&](const QString& locale, const QByteArray& messages) {
            const QString ts = directory.filePath("librecad_" + locale + ".ts");
            QFile file(ts);
            if (!file.open(QIODevice::WriteOnly)) return false;
            const QByteArray xml = QByteArray("<?xml version=\"1.0\"?><TS version=\"2.1\" language=\"") +
                locale.toUtf8() + "\"><context><name>QG_SnapToolBar</name>" + messages + "</context></TS>";
            if (file.write(xml) != xml.size()) return false;
            file.close();
            QProcess process;
            process.start(lrelease, {ts, "-qm", directory.filePath("librecad_" + locale + ".qm")});
            return process.waitForFinished(30000) && process.exitStatus() == QProcess::NormalExit &&
                   process.exitCode() == 0;
        };
        QVERIFY(compile("zz", "<message><source>Snap on grid</source><translation>base grid</translation></message>"
                              "<message><source>Snap Center</source><translation>base center</translation></message>"
                              "<message><source>Free Snap</source><translation>base free</translation></message>"
                              "</context><context><name>QObject</name>"
                              "<message><source>Widgets</source><translation>translated widgets</translation></message>"
                              "<message><source>Information</source><translation>translated information</translation></message>"
                              "<message><source>- Unchanged -</source><translation>translated unchanged</translation></message>"
                              "<message><source>By Block</source><translation>translated by block</translation></message>"
                              "<message><source>Default</source><translation>translated default</translation></message>"
                              "<message><source>0.00mm</source><translation>translated numerical width</translation></message>"
                              "</context><context><name>QG_WidthBox</name>"
                              "<message><source>By Layer</source><translation>translated by layer</translation></message>"
                              "</context><context><name>QC_ApplicationWindow</name>"
                              "<message><source>Dock Areas</source><translation>translated dock areas</translation></message>"
                              "</context><context><name>QG_DlgOptionsGeneral</name>"
                              "<message><source>Please restart the application to apply all changes.</source><translation>translated restart</translation></message>"));
        QVERIFY(compile("zz_xx", "<message><source>Snap on grid</source><translation>regional grid</translation></message>"));

        RS_SETTINGS->beginGroup("/Paths");
        RS_SETTINGS->writeEntry("/Translations", directory.path());
        RS_SETTINGS->endGroup();
        const auto cleanup = qScopeGuard([] {
            RS_SYSTEM->loadTranslation("en", "en");
            RS_SETTINGS->beginGroup("/Paths");
            RS_SETTINGS->writeEntry("/Translations", QString());
            RS_SETTINGS->endGroup();
        });
        RS_SYSTEM->loadTranslation("zz_XX", "zz_XX");
        QCOMPARE(QCoreApplication::translate("QG_SnapToolBar", "Snap on grid"), QString("regional grid"));
        QCOMPARE(QCoreApplication::translate("QG_SnapToolBar", "Snap Center"), QString("base center"));
        QCOMPARE(RS_SYSTEM->translateCommand("Snap on grid", nullptr, "QG_SnapToolBar"), QString("regional grid"));
        // Command translations retain their existing regional-only behavior.
        QCOMPARE(RS_SYSTEM->translateCommand("Snap Center", nullptr, "QG_SnapToolBar"), QString("Snap Center"));
        // When the regional command file is absent, QTranslator retains its
        // existing filename fallback to the base catalog.
        RS_SYSTEM->loadTranslation("zz_YY", "zz_YY");
        QCOMPARE(RS_SYSTEM->translateCommand("Snap Center", nullptr, "QG_SnapToolBar"), QString("base center"));
        RS_SYSTEM->loadTranslation("zz_XX", "zz_XX");

        // Width labels must be translated after installation, not during static initialization.
        QG_WidthBox translatedWidth(true, true);
        const auto widthText = [](const QG_WidthBox& box, RS2::LineWidth width) {
            return box.itemText(box.findData(static_cast<int>(width)));
        };
        QCOMPARE(widthText(translatedWidth, RS2::WidthUnchanged), QString("translated unchanged"));
        QCOMPARE(widthText(translatedWidth, RS2::WidthByLayer), QString("translated by layer"));
        QCOMPARE(widthText(translatedWidth, RS2::WidthByBlock), QString("translated by block"));
        QCOMPARE(widthText(translatedWidth, RS2::WidthDefault), QString("translated default"));
        QCOMPARE(widthText(translatedWidth, RS2::Width00), QString("translated numerical width"));
        translatedWidth.setWidth(RS2::WidthByBlock);
        QCOMPARE(translatedWidth.getWidth(), RS2::WidthByBlock);
        RS_SYSTEM->loadTranslation("en", "en");
        QCOMPARE(translatedWidth.getWidth(), RS2::WidthByBlock);
        QCOMPARE(translatedWidth.currentData().toInt(), static_cast<int>(RS2::WidthByBlock));
        QG_WidthBox englishWidth(true, true);
        QCOMPARE(widthText(englishWidth, RS2::WidthByLayer), QString("By Layer"));
        englishWidth.setWidth(RS2::WidthByLayer);
        QCOMPARE(englishWidth.getWidth(), RS2::WidthByLayer);
        RS_SYSTEM->loadTranslation("zz_XX", "zz_XX");

        // Real catalogs contain compact English aliases as well as translated labels.
        const QStringList realCatalogs{
            QFINDTESTDATA("../../../ts/librecad_it.ts"),
            QFINDTESTDATA("../../../ts/librecad_ko.ts")
        };
        for (const QString& ts : realCatalogs) {
            QVERIFY2(!ts.isEmpty(), "Could not find real translation catalog");
            const QString qm = directory.filePath(QFileInfo(ts).completeBaseName() + "-real.qm");
            QProcess process;
            process.start(lrelease, {ts, "-qm", qm});
            QVERIFY(process.waitForFinished(30000));
            QCOMPARE(process.exitStatus(), QProcess::NormalExit);
            QCOMPARE(process.exitCode(), 0);
            QTranslator translator;
            QVERIFY(translator.load(qm));
            QVERIFY(qApp->installTranslator(&translator));
            const auto removeTranslator = qScopeGuard([&] { qApp->removeTranslator(&translator); });

            QG_ColorBox realColors(true, true);
            for (const auto& color : {std::make_pair("Red", Qt::red), std::make_pair("Gray", Qt::gray), std::make_pair("Blue", Qt::blue)}) {
                const QString label = translator.translate("QG_ColorBox", color.first);
                QVERIFY(!label.isEmpty());
                QVERIFY(label != QString::fromLatin1(color.first));
                const int index = realColors.findText(label);
                QVERIFY(index >= 0);
                QCOMPARE(realColors.itemData(index).value<QColor>(), QColor(color.second));
            }

            QG_WidthBox realWidth(true, true);
            const QString byLayer = translator.translate("QG_WidthBox", "By Layer");
            const QString byBlock = translator.translate("QObject", "By Block");
            const QString unchanged = translator.translate("QObject", "- Unchanged -");
            QVERIFY(!byLayer.isEmpty());
            QVERIFY(!byBlock.isEmpty());
            QVERIFY(!unchanged.isEmpty());
            QVERIFY(byLayer != QStringLiteral("By Layer"));
            QVERIFY(byBlock != QStringLiteral("By Block"));
            QVERIFY(unchanged != QStringLiteral("- Unchanged -"));
            QCOMPARE(widthText(realWidth, RS2::WidthByLayer), byLayer);
            QCOMPARE(widthText(realWidth, RS2::WidthByBlock), byBlock);
            QCOMPARE(widthText(realWidth, RS2::WidthUnchanged), unchanged);

            const char* closeError = "Cannot close sequence of lines: Not enough entities defined yet, or already closed.";
            const char* zoomError = "Requested zooming factor out of range. Zooming not changed";
            for (const auto& message : {std::make_pair("LC_ActionDrawLineSnake", closeError),
                                        std::make_pair("RS_GraphicView", zoomError)}) {
                const QString translated = translator.translate(message.first, message.second);
                QVERIFY(!translated.isEmpty());
                QVERIFY(translated != QString::fromUtf8(message.second));
                QCOMPARE(QCoreApplication::translate(message.first, message.second), translated);
            }
        }

        // Production lrelease includes existing unfinished Lao drafts.
        const QString laoTs = QFINDTESTDATA("../../../ts/librecad_lo.ts");
        QVERIFY2(!laoTs.isEmpty(), "Could not find Lao translation catalog");
        const QString laoQm = directory.filePath("librecad_lo-finished.qm");
        QProcess laoCompile;
        laoCompile.start(lrelease, {laoTs, "-qm", laoQm});
        QVERIFY(laoCompile.waitForFinished(30000));
        QCOMPARE(laoCompile.exitStatus(), QProcess::NormalExit);
        QCOMPARE(laoCompile.exitCode(), 0);
        QTranslator lao;
        QVERIFY(lao.load(laoQm));
        QCOMPARE(lao.translate("QC_ApplicationWindow", "&File"), QString::fromUtf8(u8"&ໄຟລ໌"));
        QCOMPARE(lao.translate("QC_ApplicationWindow", "&Edit"), QString::fromUtf8(u8"&ແກ້ໄຂ"));
        QCOMPARE(lao.translate("QC_ApplicationWindow", "&View"), QString::fromUtf8(u8"&ມຸມມອງ"));
        QCOMPARE(lao.translate("QC_ApplicationWindow", "&Polyline"), QString::fromUtf8(u8"&ເສັ້ນຕໍ່ເນື່ອງ"));
        QCOMPARE(lao.translate("LC_WidgetFactory", "Dimensions"), QString::fromUtf8(u8"ການບອກຂະໜາດ"));

        // Production lrelease keeps unfinished entries. Check the real regional
        // catalog alongside the base catalog so English regional values cannot
        // shadow these translated menus and missing entries still fall back.
        for (const QString& locale : {QStringLiteral("es"), QStringLiteral("es_do")}) {
            const QString ts = QFINDTESTDATA("../../../ts/librecad_" + locale + ".ts");
            QVERIFY2(!ts.isEmpty(), "Could not find Spanish translation catalog");
            QProcess process;
            process.start(lrelease, {ts, "-qm", directory.filePath("librecad_" + locale + ".qm")});
            QVERIFY(process.waitForFinished(30000));
            QCOMPARE(process.exitStatus(), QProcess::NormalExit);
            QCOMPARE(process.exitCode(), 0);
        }
        QTranslator spanishBase;
        QVERIFY(spanishBase.load(directory.filePath("librecad_es.qm")));
        const char* closeSequence = "Cannot close sequence of lines: Not enough entities defined yet, or already closed.";
        const QString baseCloseSequence = spanishBase.translate("LC_ActionDrawLineSnake", closeSequence);
        QVERIFY(!baseCloseSequence.isEmpty());
        RS_SYSTEM->loadTranslation("es_DO", "es_DO");
        QG_ColorBox spanishColors(true, true);
        for (const auto& color : {std::make_pair("Rojo", Qt::red), std::make_pair("Gris", Qt::gray), std::make_pair("Azul", Qt::blue)}) {
            const int index = spanishColors.findText(QString::fromUtf8(color.first));
            QVERIFY(index >= 0);
            QCOMPARE(spanishColors.itemData(index).value<QColor>(), QColor(color.second));
        }
        QCOMPARE(QCoreApplication::translate("QC_ApplicationWindow", "&Polyline"), QString::fromUtf8(u8"&Polilínea"));
        QCOMPARE(QCoreApplication::translate("QC_ApplicationWindow", "&Commands"), QString::fromUtf8(u8"&Comandos"));
        QCOMPARE(QCoreApplication::translate("LC_ActionDrawLineSnake", closeSequence), baseCloseSequence);
        RS_SYSTEM->loadTranslation("zz_XX", "zz_XX");

        // Menu titles must use their catalog contexts, not hard-coded English.
        auto* window = QC_ApplicationWindow::getAppWindow().get();
        QMap<QString, QAction*> actions;
        for (auto* action : window->findChildren<QAction*>()) {
            if (!action->objectName().isEmpty()) actions.insert(action->objectName(), action);
        }
        QMenuBar menuBar;
        LC_WidgetFactory factory(window, actions, nullptr);
        factory.createMenus(&menuBar);
        auto* widgets = [&]() -> QMenu* {
            for (auto* action : menuBar.actions()) {
                if (action->text() == "translated widgets") return action->menu();
            }
            return nullptr;
        }();
        QVERIFY(widgets);
        bool foundDockAreas = false;
        for (auto* action : widgets->actions()) {
            if (action->text() == "translated dock areas") foundDockAreas = true;
        }
        QVERIFY(foundDockAreas);

        QCOMPARE(QCoreApplication::translate("QG_DlgOptionsGeneral", "Please restart the application to apply all changes."),
                 QString("translated restart"));
        QCOMPARE(QCoreApplication::translate("QObject", "Information"), QString("translated information"));


    }

    void initTestCase()
    {
        QVERIFY(directory.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, directory.path());
        QCoreApplication::setOrganizationName("LibreCAD-StaticAnalysisTests");
        QCoreApplication::setApplicationName(QString::number(qApp->applicationPid()));
        QCoreApplication::setApplicationVersion("2.2.1");
        QSettings settings;
        settings.setValue("Startup/FirstLoad", false);
        settings.setValue("Defaults/AutoBackupDocument", false);
        RS_DEBUG->setLevel(RS_Debug::D_NOTHING);
        RS_SETTINGS->init(qApp->organizationName(), qApp->applicationName());
        RS_SYSTEM->init("LibreCAD", "2.2.1", "librecad", QString(LIBRECAD_TEST_SOURCE_DIR) + "/unix");
        RS_FONTLIST->init();
        RS_PATTERNLIST->init();
        QC_ApplicationWindow::getAppWindow();
    }

    void cleanupTestCase()
    {
        QC_ApplicationWindow::getAppWindow().reset();
        if (qEnvironmentVariableIntValue("LIBRECAD_TEST_IMAGE_AUTO_CHILD") == 1 ||
            qEnvironmentVariableIsSet("LC_TEST_WELCOME_PROFILE")) {
            QSettings settings(qApp->organizationName(), qApp->applicationName());
            settings.clear();
        }
    }

    void selectionWithoutView()
    {
        RS_EntityContainer container;
        auto* line = new RS_Line(&container, RS_LineData({0, 0}, {10, 0}));
        container.addEntity(line);
        RS_Selection selection(container);
        selection.selectAll();
        QVERIFY(line->isSelected());
        selection.deselectAll();
        QVERIFY(!line->isSelected());
    }

    void lineGapCommands()
    {
        QCOMPARE(RS_COMMANDS->cmdToAction("gapline", false), RS2::ActionModifyLineGap);
        QCOMPARE(RS_COMMANDS->cmdToAction("gl", false), RS2::ActionModifyLineGap);
        QCOMPARE(RS_COMMANDS->keycodeToAction("gl"), RS2::ActionModifyLineGap);
        QCOMPARE(RS_COMMANDS->cmdToAction("breakdivide", false), RS2::ActionModifyBreakDivide);
        QCOMPARE(RS_COMMANDS->cmdToAction("bd", false), RS2::ActionModifyBreakDivide);
        QCOMPARE(RS_COMMANDS->keycodeToAction("bd"), RS2::ActionModifyBreakDivide);
    }

    void lineGapSavedAlias()
    {
        QFile aliases(RS_SYSTEM->getAppDataDir() + "/librecad.alias");
        QVERIFY(aliases.open(QIODevice::ReadOnly));
        const QByteArray original = aliases.readAll();
        aliases.close();
        const auto writeAlias = [&aliases](const QByteArray& contents) {
            if (!aliases.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
            const bool written = aliases.write(contents) == contents.size();
            aliases.close();
            RS_COMMANDS->updateAlias();
            return written;
        };
        const auto restore = qScopeGuard([&] { writeAlias(original); });

        // Saved aliases remain authoritative, including defaults from older builds.
        QVERIFY(writeAlias("gl\tbreakdivide\n"));
        QCOMPARE(RS_COMMANDS->cmdToAction("gapline", false), RS2::ActionModifyLineGap);
        QCOMPARE(RS_COMMANDS->cmdToAction("gl", false), RS2::ActionModifyBreakDivide);
        QCOMPARE(RS_COMMANDS->keycodeToAction("gl"), RS2::ActionModifyBreakDivide);

        QVERIFY(writeAlias("gl\tgapline\n"));
        lineGapCommands();
    }

    void welcomeVersionChecks()
    {
        // Only the two launches of one scenario share the same INI profile.
        const QString profile = qEnvironmentVariable("LC_TEST_WELCOME_PROFILE");
        if (profile.isEmpty()) {
            for (const QString& action : {QStringLiteral("dismiss"), QStringLiteral("default"),
                                          QStringLiteral("enable")}) {
                QTemporaryDir settingsDir;
                QVERIFY(settingsDir.isValid());
                for (const QString& phase : {QStringLiteral("welcome"), QStringLiteral("restart")}) {
                    auto env = QProcessEnvironment::systemEnvironment();
                    env.insert("LC_TEST_WELCOME_PROFILE", settingsDir.path());
                    env.insert("LC_TEST_WELCOME_ACTION", action);
                    env.insert("LC_TEST_WELCOME_PHASE", phase);
                    QProcess child;
                    child.setProcessEnvironment(env);
                    child.setProcessChannelMode(QProcess::MergedChannels);
                    child.start(QCoreApplication::applicationFilePath(), {"welcomeVersionChecks"});
                    QVERIFY2(child.waitForFinished(30000), qPrintable(child.errorString()));
                    const QByteArray output = child.readAll();
                    QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0,
                             output.constData());
                }
            }
            return;
        }

        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profile);
        const QString originalName = qApp->applicationName();
        const auto restore = qScopeGuard([&] { qApp->setApplicationName(originalName); });
        qApp->setApplicationName("Welcome");
        QSettings settings;
        const QString key = "Startup/CheckForNewVersions";
        const QString action = qEnvironmentVariable("LC_TEST_WELCOME_ACTION");
        const bool enable = action == "enable";
        settings.setFallbacksEnabled(false);
        if (qEnvironmentVariable("LC_TEST_WELCOME_PHASE") == "welcome") {
            // Exercise both kinds of inherited defaults in the isolated INI stores.
            if (action == "dismiss") {
                QSettings organization(QSettings::IniFormat, QSettings::UserScope, qApp->organizationName());
                organization.setValue(key, true);
            } else if (action == "default") {
                QSettings system(QSettings::IniFormat, QSettings::SystemScope,
                                 qApp->organizationName(), qApp->applicationName());
                system.setValue(key, true);
            }
            QVERIFY(!settings.contains(key));
            QCOMPARE(QSettings().value(key).toBool(), !enable);
            QVERIFY(!LC_ReleaseChecker::shouldCheckOnStartup(true));
            QG_DlgInitial welcome;
            QVERIFY(!welcome.cbCheckNewVersion->isHidden());
            QVERIFY(!welcome.cbCheckNewVersion->isChecked());
            welcome.cbCheckNewVersion->setChecked(action != "default");
            if (action == "dismiss")
                QTimer::singleShot(0, &welcome, &QDialog::close);
            else
                QTimer::singleShot(0, welcome.buttonBox->button(QDialogButtonBox::Ok), &QPushButton::click);
            const int result = welcome.exec();
            QCOMPARE(result, int(action == "dismiss" ? QDialog::Rejected : QDialog::Accepted));
            QCOMPARE(LC_ReleaseChecker::shouldCheckOnStartup(result == QDialog::Accepted), enable);
            settings.sync();
            QCOMPARE(settings.status(), QSettings::NoError);
            return;
        }

        QVERIFY(settings.contains(key));
        QCOMPARE(settings.value(key).toBool(), enable);
        QCOMPARE(LC_ReleaseChecker::shouldCheckOnStartup(true), enable);
        QVERIFY(!LC_ReleaseChecker::shouldCheckOnStartup(false));
        QVERIFY(!LC_ReleaseChecker::shouldCheckOnStartup(true, true));

        const auto snapName = qgetenv("SNAP_NAME");
        qputenv("SNAP_NAME", "librecad");
        {
            const auto restoreSnap = qScopeGuard([snapName] {
                if (snapName.isNull())
                    qunsetenv("SNAP_NAME");
                else
                    qputenv("SNAP_NAME", snapName);
            });
            QG_DlgInitial managed;
            QVERIFY(managed.cbCheckNewVersion->isHidden());
            managed.cbCheckNewVersion->setChecked(!enable);
            managed.ok();
            QVERIFY(!LC_ReleaseChecker::shouldCheckOnStartup(true));
            QCOMPARE(settings.value(key).toBool(), enable);
        }

        QG_DlgInitial reopened;
        QCOMPARE(reopened.cbCheckNewVersion->isChecked(), enable);
        reopened.cbCheckNewVersion->setChecked(!enable);
        reopened.reject();
        QCOMPARE(LC_ReleaseChecker::shouldCheckOnStartup(true), enable);

        QG_DlgOptionsGeneral preferences;
        QVERIFY(!preferences.cbCheckNewVersion->isHidden());
        QCOMPARE(preferences.cbCheckNewVersion->isChecked(), enable);
        preferences.cbCheckNewVersion->setChecked(!enable);
        preferences.ok();
        QCOMPARE(LC_ReleaseChecker::shouldCheckOnStartup(true), !enable);
    }

    void welcomeLargeFont()
    {
        QG_DlgInitial welcome;
        QFont font = welcome.font();
        font.setPixelSize(24);
        welcome.setFont(font);
        const QPixmap logo(":/main/intro_librecad.png");
        QVERIFY(!logo.isNull());
        welcome.setPixmap(logo);
        welcome.show();
        QVERIFY(welcome.lWelcome->hasHeightForWidth());
        QVERIFY(welcome.lWelcome->height() >= welcome.lWelcome->heightForWidth(welcome.lWelcome->width()));
        QVERIFY(welcome.cbCheckNewVersion->width() >= welcome.cbCheckNewVersion->sizeHint().width());
    }

    void stableReleaseVersions()
    {
        using LC_ReleaseChecker::newerReleaseTag;
        const QByteArray latest = R"({"tag_name":"v2.2.1.10","prerelease":false,"draft":false})";
        QCOMPARE(newerReleaseTag("2.2.1.9", latest), QString("v2.2.1.10"));
        QCOMPARE(newerReleaseTag("v2.2.1.6-25-gabc123", latest), QString("v2.2.1.10"));
        QCOMPARE(newerReleaseTag("2.2.1.10_rc3", latest), QString("v2.2.1.10"));
        QCOMPARE(newerReleaseTag("v2.2.1.10-rc1-4-gabc123", latest), QString("v2.2.1.10"));
        QVERIFY(newerReleaseTag("2.2.1.11_rc1", latest).isEmpty());
        QVERIFY(newerReleaseTag("v2.2.1.10", latest).isEmpty());
        QVERIFY(newerReleaseTag("2.2.2", latest).isEmpty());
        QVERIFY(newerReleaseTag("unknown", latest).isEmpty());
        QVERIFY(newerReleaseTag("2.2.1", "not JSON").isEmpty());
        QVERIFY(newerReleaseTag("2.2.1", R"({"tag_name":"v3.0.0"})").isEmpty());
        for (const char* replacement : {"v2.2.1.0", "continuous", "2.2.1-latest", "v3.0.0-rc1"}) {
            QVERIFY(newerReleaseTag("2.2.1", QByteArray(latest).replace("v2.2.1.10", replacement)).isEmpty());
        }
        QVERIFY(newerReleaseTag("2.2.1", QByteArray(latest).replace("\"draft\":false", "\"draft\":true")).isEmpty());
        QVERIFY(newerReleaseTag("2.2.1", QByteArray(latest).replace("\"prerelease\":false", "\"prerelease\":true")).isEmpty());
    }

    // Only a copy the Microsoft Store installed leaves out Help > Online > Release
    // Information, the GitHub releases page: the Store updates it.  This process has no
    // package identity, so it keeps the item.
    void onlineMenuKeepsReleasesOutsideTheStore()
    {
        QVERIFY(!LC_StorePackage::runsFromStorePackage());
        const auto* menu = QC_ApplicationWindow::getAppWindow()->findChild<QMenu*>("online_menu");
        QVERIFY(menu != nullptr);
        QStringList items;
        for (const QAction* action : menu->actions()) items << action->text();
        QVERIFY2(items.contains("&Release Information"), qPrintable(items.join(", ")));
    }

    void hyperbolaIntersections_data()
    {
        QTest::addColumn<bool>("firstBranch");
        QTest::addColumn<bool>("secondBranch");
        QTest::addColumn<double>("rotation");
        QTest::addColumn<double>("extent");
        for (bool first : {false, true}) {
            for (bool second : {false, true}) {
                for (double rotation : {0., 0.7}) {
                    for (double extent : {0., 0.5, 2.}) {
                        const QByteArray name = QString("%1-%2-%3-%4")
                            .arg(first).arg(second).arg(rotation).arg(extent).toLatin1();
                        QTest::newRow(name.constData()) << first << second << rotation << extent;
                    }
                }
            }
        }
    }

    void hyperbolaIntersections()
    {
        QFETCH(bool, firstBranch);
        QFETCH(bool, secondBranch);
        QFETCH(double, rotation);
        QFETCH(double, extent);
        const RS_Vector center(12, -8);
        const RS_Vector axis = RS_Vector(1, 0).rotate(rotation);
        RS_Layer construction("construction");
        construction.setConstruction(true);
        LC_Hyperbola first(nullptr, {center, axis, 1., -extent, extent, firstBranch});
        LC_Hyperbola second(nullptr, {center + axis * 3., axis, 1., -extent, extent, secondBranch});
        const bool branchesMeet = !firstBranch && secondBranch;
        for (bool swap : {false, true}) {
            const RS_Entity* a = swap ? &second : &first;
            const RS_Entity* b = swap ? &first : &second;
            const auto extended = RS_Information::getIntersection(a, b, false);
            QCOMPARE(extended.size(), branchesMeet ? 2u : 0u);
            for (const RS_Vector& point : extended) {
                const RS_Vector local = (point - center).rotate(-rotation);
                QVERIFY(std::abs(local.x - 1.5) < 1e-7);
                QVERIFY(std::abs(std::abs(local.y) - std::sqrt(1.25)) < 1e-7);
            }
            QCOMPARE(RS_Information::getIntersection(a, b, true).size(),
                     branchesMeet && extent != 0.5 ? 2u : 0u);
            first.setLayer(&construction);
            second.setLayer(&construction);
            QCOMPARE(RS_Information::getIntersection(a, b, true).size(), branchesMeet ? 2u : 0u);
            first.setLayer(nullptr);
            second.setLayer(nullptr);
        }
    }

    void hyperbolaLineCircleIntersections()
    {
        RS_Line line(nullptr, {{-3, 1}, {3, 1}});
        RS_Circle circle(nullptr, {{0, 0}, std::sqrt(3.)});
        const RS_Entity* others[] = {&line, &circle};
        for (bool branch : {false, true}) {
            LC_Hyperbola hyperbola(nullptr, {{0, 0}, {1, 0}, 1., -0.5, 0.5, branch});
            for (const RS_Entity* other : others) {
                for (bool swap : {false, true}) {
                    const auto points = RS_Information::getIntersection(
                        swap ? other : &hyperbola, swap ? &hyperbola : other, false);
                    QCOMPARE(points.size(), other == &line ? 1u : 2u);
                    for (const RS_Vector& point : points) {
                        QVERIFY(std::abs(point.x - (branch ? -1. : 1.) * std::sqrt(2.)) < 1e-7);
                    }
                    QVERIFY(RS_Information::getIntersection(&hyperbola, other, true).empty());
                }
            }
        }
        QCOMPARE(RS_Information::getIntersection(&line, &circle, true).size(), 2u);
    }

    void trimHyperbola_data()
    {
        QTest::addColumn<bool>("firstBranch");
        QTest::addColumn<bool>("secondBranch");
        QTest::addColumn<bool>("descending");
        QTest::addColumn<bool>("both");
        QTest::addColumn<double>("rotation");
        QTest::addColumn<double>("extent");
        for (bool first : {false, true}) {
            for (bool second : {false, true}) {
                for (bool descending : {false, true}) {
                    for (bool both : {false, true}) {
                        for (double rotation : {0., 0.7}) {
                            for (double extent : {0.5, 2.}) {
                                const QByteArray name = QString("%1-%2-%3-%4-%5-%6")
                                    .arg(first).arg(second).arg(descending).arg(both)
                                    .arg(rotation).arg(extent).toLatin1();
                                QTest::newRow(name.constData())
                                    << first << second << descending << both << rotation << extent;
                            }
                        }
                    }
                }
            }
        }
    }

    void trimHyperbola()
    {
        QFETCH(bool, firstBranch);
        QFETCH(bool, secondBranch);
        QFETCH(bool, descending);
        QFETCH(bool, both);
        QFETCH(double, rotation);
        QFETCH(double, extent);
        RS_Graphic graphic;
        graphic.newDoc();
        const double xSign = firstBranch ? -1. : 1.;
        const double ySign = secondBranch ? -1. : 1.;
        const double start = descending ? extent : -extent;
        const double end = -start;
        const RS_Vector center(12, -8);
        const RS_Vector axis = RS_Vector(1, 0).rotate(rotation);
        const RS_Vector normal = RS_Vector(0, 1).rotate(rotation);
        auto* first = new LC_Hyperbola(&graphic, {center, axis, 1., start, end, firstBranch});
        auto* second = new LC_Hyperbola(&graphic, {center + axis * (3. * xSign), normal,
                                                 1., start, end, secondBranch});
        graphic.addEntity(first);
        graphic.addEntity(second);
        const RS_Vector intersection = center + axis * (xSign * 11. / 6.)
                                      + normal * (ySign * std::sqrt(85.) / 6.);
        const RS_Vector click = first->getPoint(-ySign * extent * 0.75, firstBranch);
        std::unique_ptr<LC_Hyperbola> preview(static_cast<LC_Hyperbola*>(first->clone()));
        QVERIFY(preview->prepareTrim(click, RS_Information::getIntersection(first, second, false))
                    .distanceTo(intersection) < 1e-7);
        RS_Modification modification(graphic);
        QVERIFY(modification.trim(click, first,
                                  second->getPoint(0., secondBranch), second, both));
        QCOMPARE(graphic.count(), both ? 4u : 3u);
        auto* trimmed = static_cast<LC_Hyperbola*>(graphic.entityAt(2));
        QVERIFY(trimmed->getStartpoint().distanceTo(preview->getStartpoint()) < 1e-7);
        QVERIFY(trimmed->getEndpoint().distanceTo(preview->getEndpoint()) < 1e-7);
        QCOMPARE(trimmed->isReversed(), firstBranch);
        const bool cutStart = (ySign < 0.) != descending;
        QVERIFY((cutStart ? trimmed->getStartpoint() : trimmed->getEndpoint())
                    .distanceTo(intersection) < 1e-7);
        QVERIFY((cutStart ? trimmed->getEndpoint() : trimmed->getStartpoint())
                    .distanceTo(cutStart ? first->getEndpoint() : first->getStartpoint()) < 1e-7);
        if (both) {
            auto* limiter = static_cast<LC_Hyperbola*>(graphic.entityAt(3));
            QCOMPARE(limiter->isReversed(), secondBranch);
            const bool limitCutStart = (xSign < 0.) != descending;
            QVERIFY((limitCutStart ? limiter->getStartpoint() : limiter->getEndpoint())
                        .distanceTo(intersection) < 1e-7);
        }
        QVERIFY(first->isUndone());
        QCOMPARE(second->isUndone(), both);
        QVERIFY(graphic.undo());
        QVERIFY(!first->isUndone());
        QVERIFY(!second->isUndone());
        QVERIFY(trimmed->isUndone());
        QVERIFY(graphic.redo());
        QVERIFY(first->isUndone());
        QVERIFY(!trimmed->isUndone());
    }

    void trimDisjointHyperbolaBranches()
    {
        RS_Graphic graphic;
        graphic.newDoc();
        auto* first = new LC_Hyperbola(&graphic, {{0, 0}, {1, 0}, 1., -2., 2.});
        auto* second = new LC_Hyperbola(&graphic, {{3, 0}, {1, 0}, 1., -2., 2.});
        graphic.addEntity(first);
        graphic.addEntity(second);
        RS_Modification modification(graphic);
        for (bool both : {false, true}) {
            QVERIFY(!modification.trim(first->getStartpoint(), first, second->getStartpoint(), second, both));
            QCOMPARE(graphic.count(), 2u);
            QVERIFY(!first->isUndone());
            QVERIFY(!second->isUndone());
        }
    }

    void importBlock_data()
    {
        QTest::addColumn<QString>("innerName");
        QTest::addColumn<bool>("reserveSuffix");
        QTest::addColumn<QString>("destinationName");
        QTest::newRow("plain") << QString() << false << QString();
        QTest::newRow("nested") << QString("detail") << false << QString();
        QTest::newRow("filename-collision") << QString("part") << false << QString();
        QTest::newRow("suffix-collision") << QString("part") << true << QString();
        QTest::newRow("destination-filename") << QString("part") << false << QString("part");
        QTest::newRow("destination-suffix") << QString("part") << false << QString("part-0");
        QTest::newRow("both-suffixes") << QString("part") << true << QString("part-1");
        QTest::newRow("destination-inner") << QString("detail") << false << QString("detail");
        QTest::newRow("destination-ancestor") << QString("detail") << false << QString("assembly");
    }

    void importBlock()
    {
        QFETCH(QString, innerName);
        QFETCH(bool, reserveSuffix);
        QFETCH(QString, destinationName);
        const QString path = directory.filePath("part.dxf");
        const QStringList blocks = innerName.isEmpty() ? QStringList() : QStringList{innerName, "assembly"};
        QVERIFY(saveLibrary(path, {{1, 2}, {11, 2}}, blocks, reserveSuffix));

        RS_Graphic target;
        target.newDoc();
        target.setUnit(RS2::Millimeter);
        RS_Block* existing = nullptr;
        if (!destinationName.isEmpty()) {
            existing = new RS_Block(&target, RS_BlockData(destinationName, {0, 0}, false));
            existing->addEntity(new RS_Line(existing, RS_LineData({500, 500}, {600, 500})));
            target.addBlock(existing);
        }
        RS_LibraryInsertData data{path, {100, 200}, 2.0, M_PI / 2.0};
        RS_Creation creation(&target);
        creation.createLibraryInsert(data);
        QCOMPARE(target.count(), 1u);
        QCOMPARE(target.entityAt(0)->rtti(), RS2::EntityInsert);
        auto* imported = static_cast<RS_Insert*>(target.entityAt(0));
        const RS_Line* geometry = libraryLine(imported, blocks.size());
        QVERIFY(geometry);
        const RS_Vector start = innerName.isEmpty() ? RS_Vector(96, 202) : RS_Vector(88, 208);
        QVERIFY(geometry->getStartpoint().distanceTo(start) < 1e-9);
        QVERIFY(geometry->getEndpoint().distanceTo(start + RS_Vector(0, 20)) < 1e-9);

        const unsigned blockCount = target.countBlocks();
        creation.createLibraryInsert(data);
        QCOMPARE(target.count(), 2u);
        QCOMPARE(target.countBlocks(), blockCount);
        auto* repeated = static_cast<RS_Insert*>(target.entityAt(1));
        QCOMPARE(repeated->getName(), imported->getName());
        QCOMPARE(repeated->count(), 1u);
        QVERIFY(target.undo());
        QVERIFY(repeated->isUndone());
        QVERIFY(!imported->isUndone());
        QVERIFY(target.redo());
        QVERIFY(!repeated->isUndone());
        repeated->update();
        QCOMPARE(repeated->count(), 1u);

        const QString savedPath = directory.filePath("imported.dxf");
        QVERIFY(target.saveAs(savedPath, RS2::FormatDXFRW, true));
        QFile savedFile(savedPath);
        QVERIFY(savedFile.open(QIODevice::ReadOnly));
        QVERIFY(!savedFile.readAll().contains("LibreCAD.LibraryInsertSource"));
        savedFile.close();
        RS_Graphic restored;
        QVERIFY(restored.open(savedPath, RS2::FormatUnknown));
        QCOMPARE(restored.count(), 2u);
        const unsigned savedBlockCount = restored.countBlocks();
        RS_Creation restoredCreation(&restored);
        restoredCreation.createLibraryInsert(data);
        QCOMPARE(restored.count(), 3u);
        QVERIFY(restored.countBlocks() > savedBlockCount);
        const unsigned restoredBlockCount = restored.countBlocks();
        restoredCreation.createLibraryInsert(data);
        QCOMPARE(restored.count(), 4u);
        QCOMPARE(restored.countBlocks(), restoredBlockCount);
        QCOMPARE(static_cast<RS_Insert*>(restored.entityAt(2))->getName(),
                 static_cast<RS_Insert*>(restored.entityAt(3))->getName());
        for (RS_Entity* entity : restored) {
            QCOMPARE(entity->rtti(), RS2::EntityInsert);
            const RS_Line* savedGeometry = libraryLine(static_cast<RS_Insert*>(entity), blocks.size());
            QVERIFY(savedGeometry);
            QVERIFY(savedGeometry->getStartpoint().distanceTo(start) < 1e-9);
            QVERIFY(savedGeometry->getEndpoint().distanceTo(start + RS_Vector(0, 20)) < 1e-9);
        }
        if (existing) {
            QVERIFY(existing->entityAt(0)->getStartpoint().distanceTo({500, 500}) < 1e-9);
            QVERIFY(existing->entityAt(0)->getEndpoint().distanceTo({600, 500}) < 1e-9);
        }
        RS_Creation(imported->getBlockForInsert()).createLibraryInsert(data);
        imported->update();
        QCOMPARE(imported->count(), 2u);
        QCOMPARE(imported->entityAt(1)->rtti(), RS2::EntityInsert);
        auto* edited = static_cast<RS_Insert*>(imported->entityAt(1));
        QCOMPARE(edited->count(), 1u);
    }

    void importDifferentLibraries_data()
    {
        QTest::addColumn<bool>("reverse");
        QTest::addColumn<bool>("reopen");
        QTest::addColumn<bool>("sameBasename");
        QTest::newRow("suffix-after") << false << false << false;
        QTest::newRow("suffix-before") << true << false << false;
        QTest::newRow("suffix-after-reopen") << false << true << false;
        QTest::newRow("suffix-before-reopen") << true << true << false;
        QTest::newRow("same-basename") << false << false << true;
        QTest::newRow("same-basename-reopen") << false << true << true;
    }

    void importDifferentLibraries()
    {
        QFETCH(bool, reverse);
        QFETCH(bool, reopen);
        QFETCH(bool, sameBasename);
        const QString nestedPath = directory.filePath("part.dxf");
        QVERIFY(QDir().mkpath(directory.filePath("other")));
        const QString plainPath = directory.filePath(sameBasename ? "other/part.dxf" : "part-0.dxf");
        QVERIFY(saveLibrary(nestedPath, {{1, 2}, {11, 2}}, {"part"}));
        QVERIFY(saveLibrary(plainPath, {{500, 500}, {600, 500}}));

        RS_Graphic target;
        target.newDoc();
        target.setUnit(RS2::Millimeter);
        RS_LibraryInsertData first{reverse ? plainPath : nestedPath, {0, 0}, 1.0, 0.0};
        RS_Creation(&target).createLibraryInsert(first);
        if (reopen) {
            const QString savedPath = directory.filePath("combined.dxf");
            QVERIFY(target.saveAs(savedPath, RS2::FormatDXFRW, true));
            QVERIFY(target.open(savedPath, RS2::FormatUnknown));
        }
        RS_LibraryInsertData second{reverse ? nestedPath : plainPath, {0, 0}, 1.0, 0.0};
        RS_Creation creation(&target);
        creation.createLibraryInsert(second);
        QCOMPARE(target.count(), 2u);
        for (unsigned i = 0; i < target.count(); ++i) {
            QCOMPARE(target.entityAt(i)->rtti(), RS2::EntityInsert);
            const bool isNested = (i == 0) != reverse;
            const RS_Line* geometry = libraryLine(static_cast<RS_Insert*>(target.entityAt(i)), isNested ? 1 : 0);
            QVERIFY(geometry);
            const RS_Vector start = isNested ? RS_Vector(4, 6) : RS_Vector(500, 500);
            QVERIFY(geometry->getStartpoint().distanceTo(start) < 1e-9);
            QVERIFY(geometry->getEndpoint().distanceTo(start + RS_Vector(isNested ? 10 : 100, 0)) < 1e-9);
        }
        const unsigned blockCount = target.countBlocks();
        creation.createLibraryInsert(second);
        QCOMPARE(target.countBlocks(), blockCount);
        QCOMPARE(target.count(), 3u);
        auto* previous = static_cast<RS_Insert*>(target.entityAt(1));
        auto* repeated = static_cast<RS_Insert*>(target.entityAt(2));
        QCOMPARE(repeated->getName(), previous->getName());
        QCOMPARE(repeated->count(), 1u);
    }

    void selectionWithTypeFilter()
    {
        RS_EntityContainer container;
        auto* line = new RS_Line(&container, RS_LineData({0, 0}, {10, 0}));
        auto* circle = new RS_Circle(&container, RS_CircleData({0, 0}, 1));
        container.addEntity(line);
        container.addEntity(circle);
        RS_StaticGraphicView view(100, 100, nullptr);
        view.setContainer(&container);
        view.setTypeToSelect(RS2::EntityCircle);
        RS_Selection selection(container, &view);
        selection.selectAll();
        QVERIFY(!line->isSelected());
        QVERIFY(circle->isSelected());
        selection.deselectAll();
        QVERIFY(!circle->isSelected());
    }

    void lineDrawWithoutContext_data()
    {
        QTest::addColumn<bool>("missingPainter");
        QTest::newRow("painter") << true;
        QTest::newRow("view") << false;
    }

    void lineDrawWithoutContext()
    {
        QFETCH(bool, missingPainter);
        RS_Line line(nullptr, RS_LineData({0, 0}, {10, 0}));
        QImage image(100, 100, QImage::Format_ARGB32_Premultiplied);
        RS_PainterQt painter(&image);
        RS_StaticGraphicView view(100, 100, &painter);
        double offset = 7;
        line.draw(missingPainter ? nullptr : &painter, missingPainter ? &view : nullptr, offset);
        QCOMPARE(offset, 7.0);
    }

    void loopsWithNullEntry()
    {
        LoopContainer container;
        container.addEntity(new RS_Line(&container, RS_LineData({0, 0}, {1, 0})));
        container.setEntityAt(0, nullptr);
        container.addEntity(new RS_Circle(&container, RS_CircleData({0, 0}, 1)));
        QCOMPARE(container.getLoops().size(), std::size_t{1});
    }

    void missingHatchPattern()
    {
        RS_Hatch hatch(nullptr, RS_HatchData(false, 1, 0, "missing-static-analysis-pattern"));
        QG_DlgHatch dialog;
        dialog.setHatch(hatch, false);
        dialog.setPattern("missing-static-analysis-pattern");
        dialog.cbEnablePreview->setChecked(true);
        dialog.updatePreview();
        QCOMPARE(dialog.cbPattern->currentText(), QString("missing-static-analysis-pattern"));
    }

    void emptyPolylineExport()
    {
        RS_FilterDXFRW filter;
        RS_Polyline polyline;
        filter.writePolyline(&polyline);
        filter.writeLWPolyline(&polyline);
    }

    void dxf1ReadLimits()
    {
        struct Reader : RS_FilterDXF1 {
            explicit Reader(const QString& path)
            {
                name = path;
                fBuf = nullptr;
                fSize = 0;
            }
            ~Reader() override { delBuffer(); }
            unsigned size() const { return fSize; }
        };

        QFile file(directory.filePath("limited.dxf"));
        const QByteArray data("0\nEOF\n");
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), qint64(data.size()));
        file.close();

        for (int limit : {-1, 0, 2, 32}) {
            Reader reader(file.fileName());
            QVERIFY(reader.readFileInBuffer(limit));
            QVERIFY(reader.getBuf());
            const QByteArray expected = limit == -1 ? data : data.left(limit);
            QCOMPARE(reader.size(), unsigned(expected.size()));
            QCOMPARE(QByteArray(reader.getBuf(), expected.size()), expected);
            QCOMPARE(reader.getBuf()[expected.size()], '\0');
        }

        for (int limit : {-2, std::numeric_limits<int>::max()}) {
            Reader reader(file.fileName());
            QVERIFY(!reader.readFileInBuffer(limit));
            QVERIFY(!reader.getBuf());
            QCOMPARE(reader.size(), 0u);
        }
    }

    void dxf1ImportsUnicodePath()
    {
        QFile file(directory.filePath(QStringLiteral("line-\u03b1.dxf")));
        const QByteArray data("0\r\nSECTION\r\n2\r\nENTITIES\r\n0\r\nLINE\r\n8\r\n0\r\n"
                              "10\r\n1\r\n20\r\n2\r\n11\r\n3\r\n21\r\n4\r\n0\r\nENDSEC\r\n0\r\nEOF\r\n");
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), qint64(data.size()));
        file.close();

        RS_Graphic graphic;
        graphic.newDoc();
        RS_FilterDXF1 filter;
        const auto cleanup = qScopeGuard([&] { filter.delBuffer(); });
        QVERIFY(filter.fileImport(graphic, file.fileName(), RS2::FormatDXF1));
        QCOMPARE(graphic.count(), 1u);
        const auto* line = graphic.entityAt(0);
        QCOMPARE(line->rtti(), RS2::EntityLine);
        QVERIFY(line->getStartpoint().distanceTo({1, 2}) < RS_TOLERANCE);
        QVERIFY(line->getEndpoint().distanceTo({3, 4}) < RS_TOLERANCE);
    }

    void polylineRoundTrip_data()
    {
        QTest::addColumn<int>("format");
        QTest::addColumn<bool>("closed");
        QTest::newRow("r12-open") << int(RS2::FormatDXFRW12) << false;
        QTest::newRow("r12-closed") << int(RS2::FormatDXFRW12) << true;
        QTest::newRow("modern-open") << int(RS2::FormatDXFRW) << false;
        QTest::newRow("modern-closed") << int(RS2::FormatDXFRW) << true;
    }

    void polylineRoundTrip()
    {
        QFETCH(int, format);
        QFETCH(bool, closed);
        RS_Graphic source;
        source.newDoc();
        auto* polyline = new RS_Polyline(&source);
        polyline->addVertex({0, 0}, 0.5);
        polyline->addVertex({10, 0});
        polyline->addVertex({10, 10});
        polyline->setClosed(closed, 0.0);
        polyline->setLayer(source.getActiveLayer());
        source.addEntity(polyline);
        const QString fileName = directory.filePath("polyline.dxf");
        QVERIFY(RS_FileIO::instance()->fileExport(source, fileName, RS2::FormatType(format)));
        RS_Graphic result;
        QVERIFY(RS_FileIO::instance()->fileImport(result, fileName));
        QCOMPARE(result.count(), 1u);
        RS_Entity* entity = result.entityAt(0);
        QCOMPARE(entity->rtti(), RS2::EntityPolyline);
        auto* restored = static_cast<RS_Polyline*>(entity);
        QCOMPARE(restored->isClosed(), closed);
        QCOMPARE(restored->count(), closed ? 3u : 2u);
        QCOMPARE(restored->entityAt(0)->rtti(), RS2::EntityArc);
        QVERIFY(restored->getStartpoint().distanceTo(polyline->getStartpoint()) < RS_TOLERANCE);
        QVERIFY(restored->getEndpoint().distanceTo(polyline->getEndpoint()) < RS_TOLERANCE);
    }

    void rectangleWidthResetsFourthCorner()
    {
        RS_Graphic graphic;
        RS_StaticGraphicView view(100, 100, nullptr);
        view.setContainer(&graphic);
        RectangleAction action(graphic, view);
        const RS_Vector first(3, 4);
        action.doInitialSnapToRelativeZero(first);
        action.setStatus(RectangleAction::SetPoint2);
        std::unique_ptr<RS_Polyline> base(action.createPolyline({13, 4}));
        action.setStatus(RectangleAction::SetPoint3);
        std::unique_ptr<RS_Polyline> rectangle(action.createPolyline({13, 9}));
        action.setEndZeroPointCorner(RectangleAction::SNAP_CORNER4);
        QVERIFY(action.doGetRelativeZeroAfterTrigger().distanceTo(first) > 1);
        action.setStatus(RectangleAction::SetWidth);
        bool toMainStatus = true;
        action.processCommandValue(20, toMainStatus);
        QVERIFY(action.doGetRelativeZeroAfterTrigger().distanceTo(first) < RS_TOLERANCE);
        QVERIFY(!toMainStatus);
        QCOMPARE(action.getStatus(), int(RectangleAction::SetHeight));
    }

    void lineJoinPreviewOwnership_data()
    {
        QTest::addColumn<unsigned>("createdCount");
        QTest::newRow("cancel") << 0u;
        QTest::newRow("join-lines") << 2u;
        QTest::newRow("join-polyline") << 1u;
    }

    void lineJoinPreviewOwnership()
    {
        QFETCH(unsigned, createdCount);
        RS_Graphic graphic;
        graphic.newDoc();
        graphic.addEntity(new RS_Line(&graphic, RS_LineData({0, 0}, {20, 0})));
        graphic.addEntity(new RS_Line(&graphic, RS_LineData({10, 5}, {10, 15})));
        RS_StaticGraphicView view(100, 100, nullptr);
        view.setContainer(&graphic);
        LineJoinAction action(graphic, view);
        action.init(LineJoinAction::SetLine1);
        action.setCreatePolyline(createdCount == 1);
        action.setRemoveOriginalLines(true);
        auto click = [&view](const RS_Vector& point) {
            const RS_Vector position = view.toGui(point);
            return QMouseEvent(QEvent::MouseButtonRelease, QPointF(position.x, position.y),
                               Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        };
        auto firstClick = click({5, 0});
        action.doOnLeftMouseButtonRelease(&firstClick, action.getStatus(), {5, 0});
        QCOMPARE(action.getStatus(), int(LineJoinAction::SetLine2));
        auto secondClick = click({10, 10});
        RS_Vector snap(10, 10);
        QList<RS_Entity*> previews;
        action.doPreparePreviewEntities(&secondClick, snap, previews, action.getStatus());
        QVERIFY(!previews.isEmpty());
        std::unique_ptr<RS_Entity> preview(previews.takeFirst());
        qDeleteAll(previews);
        QCOMPARE(preview->rtti(), RS2::EntityPolyline);
        QCOMPARE(static_cast<RS_Polyline*>(preview.get())->count(), 2u);
        action.doOnLeftMouseButtonRelease(&secondClick, action.getStatus(), snap);
        QCOMPARE(action.getStatus(), int(LineJoinAction::ResolveFirstLineTrim));
        if (createdCount == 0) {
            action.init(LineJoinAction::SetLine1);
        } else {
            action.doOnLeftMouseButtonRelease(&firstClick, action.getStatus(), {5, 0});
        }
        QCOMPARE(action.getStatus(), int(LineJoinAction::SetLine1));
        QCOMPARE(static_cast<RS_Polyline*>(preview.get())->count(), 2u);
        QCOMPARE(graphic.count(), 2u + createdCount);
        for (unsigned i = 0; i < graphic.count(); ++i) {
            QCOMPARE(graphic.entityAt(i)->isUndone(), createdCount != 0 && i < 2);
        }
        if (createdCount == 0) return;
        QCOMPARE(graphic.entityAt(2)->rtti(), createdCount == 1 ? RS2::EntityPolyline : RS2::EntityLine);
        QVERIFY(graphic.undo());
        for (unsigned i = 0; i < graphic.count(); ++i) {
            QCOMPARE(graphic.entityAt(i)->isUndone(), i >= 2);
        }
        QVERIFY(graphic.redo());
        for (unsigned i = 0; i < graphic.count(); ++i) {
            QCOMPARE(graphic.entityAt(i)->isUndone(), i < 2);
        }
    }

    // Issue #3196: going back from "Select part of first line that should remain
    // after trim" ran init(), which forgot line 1, and the next mouse move
    // highlighted it: a null pointer.
    void lineJoinBackKeepsFirstLine()
    {
        RS_Graphic graphic;
        graphic.newDoc();
        graphic.addEntity(new RS_Line(&graphic, RS_LineData({0, 0}, {100, 0})));
        graphic.addEntity(new RS_Line(&graphic, RS_LineData({50, 20}, {50, 60})));
        RS_StaticGraphicView view(200, 200, nullptr);
        view.setContainer(&graphic);
        LineJoinAction action(graphic, view);
        action.init(LineJoinAction::SetLine1);
        auto send = [&view, &action](QEvent::Type type, Qt::MouseButton button, const RS_Vector& point) {
            const RS_Vector position = view.toGui(point);
            QMouseEvent event(type, QPointF(position.x, position.y), button, Qt::NoButton, Qt::NoModifier);
            if (type == QEvent::MouseMove) action.mouseMoveEvent(&event);
            else action.mouseReleaseEvent(&event);
        };
        send(QEvent::MouseButtonRelease, Qt::LeftButton, {30, 0});
        send(QEvent::MouseButtonRelease, Qt::LeftButton, {50, 40});
        QCOMPARE(action.getStatus(), int(LineJoinAction::ResolveFirstLineTrim));
        send(QEvent::MouseButtonRelease, Qt::RightButton, {50, 40});
        QCOMPARE(action.getStatus(), int(LineJoinAction::SetLine2));
        send(QEvent::MouseMove, Qt::NoButton, {80, 30});
        // line 1 is still chosen
        send(QEvent::MouseButtonRelease, Qt::LeftButton, {50, 40});
        QCOMPARE(action.getStatus(), int(LineJoinAction::ResolveFirstLineTrim));
    }

    void stretchSnapsOnlyTheDisplacement()
    {
        RS_Graphic graphic;
        graphic.newDoc();
        // Both ends of the diagonal are just outside the window and attract its corners (#3173).
        auto* diagonal = new RS_Line(&graphic, RS_LineData({99, 99}, {141, 141}));
        auto* line = new RS_Line(&graphic, RS_LineData({120, 120}, {200, 120}));
        graphic.addEntity(diagonal);
        graphic.addEntity(line);
        RS_StaticGraphicView view(300, 300, nullptr);
        view.setContainer(&graphic);
        RS_SnapMode mode;
        mode.snapEndpoint = true;
        view.setDefaultSnapMode(mode);
        RS_ActionModifyStretch action(graphic, view);
        action.init();
        auto send = [&](const RS_Vector& point, Qt::MouseButton button = Qt::LeftButton) {
            const RS_Vector pos = view.toGui(point);
            const auto type = button == Qt::NoButton ? QEvent::MouseMove : QEvent::MouseButtonRelease;
            QMouseEvent event(type, QPointF(pos.x, pos.y), button, Qt::NoButton, Qt::NoModifier);
            if (type == QEvent::MouseMove) action.mouseMoveEvent(&event);
            else action.mouseReleaseEvent(&event);
        };

        send({100, 100});
        send({140, 140}, Qt::NoButton);
        auto* preview = view.getOverlayContainer(RS2::ActionPreviewEntity);
        preview->calculateBorders();
        QVERIFY(preview->getMin().distanceTo({100, 100}) < RS_TOLERANCE);
        QVERIFY(preview->getMax().distanceTo({140, 140}) < RS_TOLERANCE);
        send({140, 140});

        // The same endpoints should snap the reference and target, giving an offset of (42, 42).
        send({98, 100});
        QVERIFY(view.getRelativeZero().distanceTo(diagonal->getStartpoint()) < RS_TOLERANCE);
        send({142, 140});
        QVERIFY(!diagonal->isUndone());
        QVERIFY(line->isUndone());
        QCOMPARE(graphic.count(), 3u);
        QVERIFY(graphic.entityAt(2)->getStartpoint().distanceTo({162, 162}) < RS_TOLERANCE);
        QVERIFY(graphic.entityAt(2)->getEndpoint().distanceTo({200, 120}) < RS_TOLERANCE);
    }

    void trackpadStretchWindow()
    {
        for (bool bars : {false, true}) {
            for (const QString input : {"none", "pan", "pinch", "zoom"}) {
                TrackpadFixture f(bars);
                auto* view = &f.view;
                auto* doc = &f.graphic;
                auto* diagonal = new RS_Line(doc, RS_Vector(99, 99), RS_Vector(141, 141));
                auto* inside = new RS_Line(doc, RS_Vector(120, 120), RS_Vector(200, 120));
                auto* edge = new RS_Line(doc, RS_Vector(138, 128), RS_Vector(180, 128));
                doc->addEntity(diagonal);
                doc->addEntity(inside);
                doc->addEntity(edge);
                doc->calculateBorders();
                view->zoomAuto(false, true);
                view->moveRelativeZero({0, 0});
                RS_SnapMode mode;
                mode.snapEndpoint = true;
                mode.restriction = RS2::RestrictNothing;
                view->setDefaultSnapMode(mode);
                view->setSnapRestriction(RS2::RestrictNothing);
                auto* action = new RS_ActionModifyStretch(*doc, *view);
                view->setCurrentAction(action);
                auto screen = [view](int x, int y) {
                    const auto pos = view->toGui({double(x), double(y)});
                    return QPoint(qRound(pos.x), qRound(pos.y));
                };
                auto send = [&](QEvent::Type type, QPoint pos) {
                    QMouseEvent event(type, QPointF(pos), QPointF(view->mapToGlobal(pos)),
                                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                                      type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(view, &event);
                };
                auto click = [&](QPoint pos) {
                    send(QEvent::MouseButtonPress, pos);
                    send(QEvent::MouseButtonRelease, pos);
                };
                const QPoint first = screen(100, 100);
                const QPoint pos = screen(140, 140);
                const auto start = view->toGraph(first.x(), first.y());
                click(first);
                send(QEvent::MouseMove, pos);
                const int stage = action->getStatus();
                if (input == "pan") trackpadWheel(view, {26, 0}, {52, 0}, Qt::ScrollUpdate, Qt::NoModifier, pos);
                if (input == "pinch") pinch(view, 0.1, pos);
                if (input == "zoom") trackpadWheel(view, {0, -20}, {}, Qt::ScrollUpdate, Qt::ControlModifier, pos);
                if (bars) QApplication::processEvents();

                QVERIFY(view->getCurrentAction() == action);
                QVERIFY(action->getStatus() == stage);
                QVERIFY(action->getSnapMode()->snapEndpoint);
                QVERIFY(!doc->hasUndoable());
                QVERIFY(view->getRelativeZero().distanceTo({0, 0}) < RS_TOLERANCE);
                auto* preview = view->getOverlayContainer(RS2::ActionPreviewEntity);
                QVERIFY(preview != nullptr);
                preview->calculateBorders();
                const auto end = view->toGraph(pos.x(), pos.y());
                QVERIFY(preview->getMin().distanceTo(start) < RS_TOLERANCE);
                QVERIFY(preview->getMax().distanceTo(end) < RS_TOLERANCE);
                click(pos);
                const int reference = action->getStatus();
                QVERIFY(reference != stage);
                trackpadWheel(view, {2, 0}, {}, Qt::ScrollUpdate, Qt::ShiftModifier, pos);
                QVERIFY(action->getStatus() == reference);
                if (input == "zoom" && bars) {
                    view->back();
                    QApplication::processEvents();
                    QVERIFY(view->getCurrentAction() == action);
                    QVERIFY(action->getStatus() == stage);
                    QVERIFY(action->getSnapMode()->snapEndpoint);
                    click(pos);
                }
                click(screen(99, 99));
                click(screen(141, 141));
                QVERIFY(!diagonal->isUndone());
                QVERIFY(inside->isUndone());
                QVERIFY(edge->isUndone() == (input != "pan"));
                QVERIFY(doc->count() >= 4);
                QVERIFY(doc->entityAt(3)->getStartpoint().distanceTo({162, 162}) < RS_TOLERANCE);
                QVERIFY(doc->entityAt(3)->getEndpoint().distanceTo({200, 120}) < RS_TOLERANCE);
                QVERIFY(doc->undo());
                QVERIFY(!inside->isUndone());
                QVERIFY(!edge->isUndone());
            }
        }
    }

    void trackpadZoomAnchor()
    {
        const QPoint pos(207, 151);
        for (bool bars : {false, true}) {
            for (bool native : {false, true}) {
                TrackpadFixture f(bars);
                f.graphic.addEntity(new RS_Line(&f.graphic, RS_Vector(0, 0), RS_Vector(100, 50)));
                f.graphic.calculateBorders();
                f.view.zoomAuto(false, true);
                const auto anchor = f.view.toGraph(pos.x(), pos.y());
                const double scale = f.view.getFactor().x;
                if (native) pinch(&f.view, 0.1, pos);
                else trackpadWheel(&f.view, {0, -20}, {}, Qt::ScrollUpdate, Qt::ControlModifier, pos);
                QVERIFY(qFuzzyCompare(f.view.getFactor().x / scale, 1.1));
                const auto projected = f.view.toGui(anchor);
                QVERIFY(std::abs(projected.x - pos.x()) <= 1.0 + RS_TOLERANCE);
                QVERIFY(std::abs(projected.y - pos.y()) <= 1.0 + RS_TOLERANCE);
                // Each increment is too small to round independently. Reverse it
                // with the reciprocal multiplier, including the final scroll packet.
                for (int sign : {1, -1}) {
                    for (int i = 0; i < 40; ++i) {
                        if (native) {
                            pinch(&f.view, sign > 0 ? 0.005 : -0.005 / 1.005, pos);
                        }
                        else {
                            const auto phase = sign < 0 && i == 39 ? Qt::ScrollEnd : Qt::ScrollUpdate;
                            trackpadWheel(&f.view, {0, -sign}, {}, phase, Qt::ControlModifier, pos);
                        }
                    }
                    const double expected = sign > 0 ? 1.1 * std::pow(1.005, 40) : 1.1;
                    QVERIFY(qFuzzyCompare(f.view.getFactor().x / scale, expected));
                    const auto after = f.view.toGui(anchor);
                    QVERIFY(std::abs(after.x - pos.x()) <= 1.0 + RS_TOLERANCE);
                    QVERIFY(std::abs(after.y - pos.y()) <= 1.0 + RS_TOLERANCE);
                }
            }
        }
    }

    void trackpadPanBeyondScrollbars()
    {
        // A view without a document must not prevent other views from syncing their bars.
        QG_GraphicView preview;
        preview.addScrollbars();
        for (bool bars : {false, true}) {
            for (int sign : {-1, 1}) {
                TrackpadFixture f(bars);
                auto& view = f.view;
                f.graphic.addEntity(new RS_Line(&f.graphic, RS_Vector(0, 0), RS_Vector(100, 50)));
                f.graphic.calculateBorders();
                view.zoomAuto(false, true);
                const double scale = view.getFactor().x;
                const QPoint start(view.getOffsetX(), view.getOffsetY());
                for (int i = 0; i < 40; ++i) {
                    trackpadWheel(&view, {40 * sign, 40 * sign}, {}, Qt::ScrollUpdate);
                }
                QCOMPARE(view.getFactor().x, scale);
                QCOMPARE(view.getOffsetX(), start.x() + 1600 * sign);
                QCOMPARE(view.getOffsetY(), start.y() - 1600 * sign);
                auto scrollbars = view.findChildren<QScrollBar*>();
                QCOMPARE(scrollbars.size(), bars ? 2 : 0);
                for (auto* bar : scrollbars) {
                    auto offset = [&] { return bar->orientation() == Qt::Horizontal ? -view.getOffsetX() : view.getOffsetY(); };
                    const int before = offset();
                    QCOMPARE(bar->value(), before);
                    bar->triggerAction(sign > 0 ? QAbstractSlider::SliderSingleStepAdd : QAbstractSlider::SliderSingleStepSub);
                    QCOMPARE(offset(), before + sign * bar->singleStep());
                    QCOMPARE(bar->value(), offset());
                    bar->setSliderDown(true);
                    view.adjustOffsetControls();
                    QCOMPARE(bar->value(), offset());
                    bar->setSliderPosition(bar->value() + sign * 7);
                    bar->setSliderDown(false);
                    QCOMPARE(offset(), before + sign * (bar->singleStep() + 7));
                }
                trackpadWheel(&view, {-1600 * sign, -1600 * sign}, {}, Qt::ScrollEnd);
                for (auto* bar : scrollbars) {
                    const int origin = bar->orientation() == Qt::Horizontal ? -start.x() : start.y();
                    QCOMPARE(bar->value(), origin + sign * (bar->singleStep() + 7));
                    QVERIFY(sign > 0 ? bar->minimum() > origin - 1600 : bar->maximum() < origin + 1600);
                }
            }
        }
    }

    void trackpadScrollStreams()
    {
        TrackpadFixture f;
        auto* view = &f.view;
        auto* v = view;
        auto offset = [&] { return QPoint(v->getOffsetX(), v->getOffsetY()); };
        const QPoint start = offset();
        const QPoint angle(0, 120);
        trackpadWheel(view, {4, 6}, angle);
        trackpadWheel(view, {}, angle);
        QVERIFY(offset() == start + QPoint(4, -36));

        trackpadWheel(view, {3, 5}, angle, Qt::ScrollBegin);
        pinch(view, 0, {207, 151}, Qt::BeginNativeGesture);
        pinch(view, 0, {207, 151}, Qt::EndNativeGesture);
        trackpadWheel(view, {}, angle, Qt::ScrollUpdate);
        trackpadWheel(view, {}, angle, Qt::ScrollMomentum);
        QVERIFY(offset() == start + QPoint(7, -41));
        trackpadWheel(view, {1, -1}, angle, Qt::ScrollEnd);
        trackpadWheel(view, {}, angle, Qt::ScrollUpdate);
        QVERIFY(offset() == start + QPoint(8, -70));

        // Recover when the preceding gesture never supplied ScrollEnd.
        for (auto phase : {Qt::NoScrollPhase, Qt::ScrollBegin}) {
            trackpadWheel(view, {0, 1}, angle, Qt::ScrollUpdate);
            const auto before = offset();
            trackpadWheel(view, {}, angle, phase);
            QVERIFY(offset() == before + QPoint(0, -30));
        }
        trackpadWheel(view, {0, 1}, angle, Qt::ScrollUpdate);
        const auto before = offset();
        view->setDeviceName("Mouse");
        view->setDeviceName("Trackpad");
        trackpadWheel(view, {}, angle, Qt::ScrollUpdate);
        QVERIFY(offset() == before + QPoint(0, -30));
    }

    void trackpadSmallDeltas()
    {
        TrackpadFixture f;
        auto* view = &f.view;
        auto* v = view;
        auto offset = [&] { return QPoint(v->getOffsetX(), v->getOffsetY()); };
        const auto start = offset();
        const double scale = v->getFactor().x;
        for (int sign : {1, -1}) {
            const auto before = offset();
            for (int i = 1; i <= 100; ++i) {
                trackpadWheel(view, {}, {sign, -sign});
                QVERIFY(offset() == before + QPoint(sign * (i / 4), sign * (i / 4)));
            }
            trackpadWheel(view, {}, {-100 * sign, 100 * sign});
            QVERIFY(offset() == start);
        }

        trackpadWheel(view, {}, {3, -3});
        trackpadWheel(view, {}, {-3, 3});
        QVERIFY(offset() == start);
        trackpadWheel(view, {}, {3, -3}, Qt::ScrollBegin);
        trackpadWheel(view, {}, {}, Qt::ScrollEnd);
        trackpadWheel(view, {}, {1, -1});
        QVERIFY(offset() == start);
        trackpadWheel(view, {}, {2, -2});
        QFocusEvent lost(QEvent::FocusOut);
        QApplication::sendEvent(view, &lost);
        trackpadWheel(view, {}, {1, -1});
        QVERIFY(offset() == start);

        trackpadWheel(view, {8, 0}, {}, Qt::NoScrollPhase, Qt::ControlModifier);
        QVERIFY(v->getFactor().x == scale);
        QVERIFY(offset() == start);
        trackpadWheel(view, {}, {0, -1}, Qt::NoScrollPhase, Qt::ControlModifier);
        QVERIFY(qFuzzyCompare(v->getFactor().x / scale, 1.00125));
        const auto afterZoom = offset();
        trackpadWheel(view, {}, {3, -3});
        QVERIFY(offset() == afterZoom);
        trackpadWheel(view, {3, -2}, {}, Qt::NoScrollPhase, Qt::ShiftModifier | Qt::ControlModifier);
        trackpadWheel(view, {}, {1, -1});
        QVERIFY(offset() == afterZoom + QPoint(3, 2));

        TrackpadFixture other;
        const auto before = offset();
        trackpadWheel(view, {}, {3, 0}, Qt::ScrollBegin);
        trackpadWheel(&other.view, {}, {2, 0});
        trackpadWheel(view, {}, {1, 0}, Qt::ScrollEnd);
        QVERIFY(offset() == before + QPoint(1, 0));
    }

    void trackpadControls()
    {
        const auto invert = [](int horizontal, int vertical, int zoom) {
            auto group = RS_SETTINGS->beginGroupGuard("/Defaults");
            RS_SETTINGS->writeEntry("/WheelScrollInvertH", horizontal);
            RS_SETTINGS->writeEntry("/WheelScrollInvertV", vertical);
            RS_SETTINGS->writeEntry("/InvertZoomDirection", zoom);
        };
        const auto restore = qScopeGuard([&] { invert(0, 0, 0); });
        invert(1, 0, 1);
        TrackpadFixture f;
        auto* view = &f.view;
        auto* v = view;
        const double scale = v->getFactor().x;
        const QPoint start(v->getOffsetX(), v->getOffsetY());
        trackpadWheel(view, {4, -6}, {80, -120}, Qt::NoScrollPhase, Qt::ShiftModifier);
        QVERIFY(QPoint(v->getOffsetX(), v->getOffsetY()) == start + QPoint(-4, 6));
        trackpadWheel(view, {}, {0, 80}, Qt::NoScrollPhase, Qt::ControlModifier);
        QVERIFY(qFuzzyCompare(v->getFactor().x / scale, 1.1));

        invert(0, 1, 0);
        const QPoint before(v->getOffsetX(), v->getOffsetY());
        trackpadWheel(view, {}, {16, -24});
        QVERIFY(QPoint(v->getOffsetX(), v->getOffsetY()) == before + QPoint(4, -6));
        view->setDeviceName("Mouse");
        const double beforeWheel = v->getFactor().x;
        trackpadWheel(view, {}, {0, 120});
        QVERIFY(v->getFactor().x > beforeWheel);
    }

    void trackpadNativeScale()
    {
        TrackpadFixture f;
        auto* view = &f.view;
        auto* v = view;
        const QPoint pos(207, 151);
        const auto scale = v->getFactor().x;
        const QPoint start(v->getOffsetX(), v->getOffsetY());
        pinch(view, 0, pos, Qt::BeginNativeGesture);
        pinch(view, 0.5, pos, Qt::RotateNativeGesture);
        pinch(view, 0, pos, Qt::EndNativeGesture);
        for (double delta : {0.0, -1.0, -1.2, -0.9999999, 1.e9, qQNaN(), qInf()}) {
            pinch(view, delta, pos);
            QVERIFY(v->getFactor().x == scale);
            QVERIFY(QPoint(v->getOffsetX(), v->getOffsetY()) == start);
        }

        view->setDeviceName("Mouse");
        pinch(view, 0.1, pos);
        QVERIFY(qFuzzyCompare(v->getFactor().x / scale, 1.1));
        pinch(view, -1. / 11., pos);
        QVERIFY(qFuzzyCompare(v->getFactor().x, scale));
        const auto anchor = v->toGraph(pos.x(), pos.y());
        pinch(view, -0.1, pos);
        QVERIFY(qFuzzyCompare(v->getFactor().x / scale, 0.9));
        const auto projected = v->toGui(anchor);
        QVERIFY(std::abs(projected.x - pos.x()) <= 1.0 + RS_TOLERANCE);
        QVERIFY(std::abs(projected.y - pos.y()) <= 1.0 + RS_TOLERANCE);
    }

    void trackpadPendingDrag()
    {
        TrackpadFixture f;
        auto* view = &f.view;
        auto* action = view->getDefaultAction();
        QVERIFY(action != nullptr);
        const int idle = action->getStatus();
        const QPoint pos(207, 151);
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(pos), QPointF(view->mapToGlobal(pos)),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view, &press);
        const int drag = action->getStatus();
        QVERIFY(drag != idle);
        trackpadWheel(view, {26, 0});
        QApplication::processEvents();
        QVERIFY(view->getCurrentAction() == action);
        QVERIFY(action->getStatus() == drag);
    }

    void dwgSectionDefaults()
    {
        dwgSectionInfo section;
        QCOMPARE(section.size, duint64{0});
        QCOMPARE(section.maxSize, duint64{0});
        QCOMPARE(section.address, duint64{0});
        const dwgPageInfo page(1, 2, 3);
        QCOMPARE(page.Id, duint64{1});
        QCOMPARE(page.address, duint64{2});
        QCOMPARE(page.size, duint64{3});
        QCOMPARE(page.dataSize, duint64{0});
        QCOMPARE(page.startOffset, duint64{0});
        QCOMPARE(page.cSize, duint64{0});
        QCOMPARE(page.uSize, duint64{0});
    }

    void picBoxFieldCount_data()
    {
        QTest::addColumn<QByteArray>("record");
        QTest::addColumn<unsigned>("lineCount");
        QTest::newRow("truncated") << QByteArray("box invis fill 0.000 with .sw at (1,2) width 3 height\n") << 0u;
        QTest::newRow("complete") << QByteArray("box invis fill 0.000 with .sw at (1,2) width 3 height 4\n") << 4u;
    }

    // Issue #3187: a drawing's unit gives its paper new numbers, not a paper to
    // remember for new drawings. Read in the old unit, they changed the
    // remembered size with every new drawing in inches, and with every copy
    // between drawings of different units, which sets the clipboard's unit.
    void unitKeepsRememberedPaper()
    {
        const PaperDefaults defaults("Inch");
        RS_Graphic inches;
        RS_Graphic feet;
        feet.setUnit(RS2::Foot);
        for (RS_Graphic* source : {&feet, &inches}) {
            source->newDoc();
            auto* line = new RS_Line(source, RS_LineData({0, 0}, {10, 0}));
            source->addEntity(line);
            line->setSelected(true);
            RS_Modification(*source).copy({0, 0}, false);
        }
        RS_Graphic next;
        QCOMPARE(next.getPaperSize().x, 210.0 / 25.4);
        QCOMPARE(next.getPaperSize().y, 297.0 / 25.4);
        QCOMPARE(PaperDefaults::entry("/Print", "/PaperSizeX").toDouble(), 210.0);
    }

    // Issue #3187: when the unit changed on the Units tab of Drawing Preferences,
    // the Paper tab kept a custom size and the margins in the old unit, which OK
    // took in the new one, and a paper format chosen reached the drawing at once,
    // even if the dialog was cancelled.
    void paperTabFollowsUnit()
    {
        const PaperDefaults defaults("Inch");
        enum Step { Cancel, Keep, Type };
        for (const Step step : {Cancel, Keep, Type}) {
            // a drawing in inches on a custom 30 x 15 in paper, margins of 10 mm
            RS_Graphic graphic;
            graphic.setPaperSize(RS_Vector(30.0, 15.0));
            graphic.setMargins(10.0, 10.0, 10.0, 10.0);
            QG_DlgOptionsDrawing dialog;
            dialog.setGraphic(&graphic);
            const auto choose = [&dialog](const char* name, const int index) {
                auto* box = dialog.findChild<QComboBox*>(name);
                box->setCurrentIndex(index);
                emit box->activated(index);
            };
            choose("cbUnit", RS2::Foot);
            auto* buttons = dialog.findChild<QDialogButtonBox*>("buttonBox");
            if (step == Cancel) {
                choose("cbPaperFormat", RS2::Letter);
                buttons->button(QDialogButtonBox::Cancel)->click();
                QCOMPARE(graphic.getUnit(), RS2::Inch);
                QCOMPARE(graphic.getPaperSize().x, 30.0);
                QCOMPARE(graphic.getPaperSize().y, 15.0);
                QCOMPARE(PaperDefaults::entry("/Print", "/PaperSizeX").toDouble(), 762.0);
                continue;
            }
            if (step == Type) {
                dialog.findChild<QLineEdit*>("lePaperWidth")->setText("1.5");
                dialog.findChild<QLineEdit*>("lePaperHeight")->setText("1");
            }
            buttons->button(QDialogButtonBox::Ok)->click();
            QCOMPARE(graphic.getUnit(), RS2::Foot);
            QCOMPARE(graphic.getPaperSize().x, step == Type ? 1.5 : 2.5);
            QCOMPARE(graphic.getPaperSize().y, step == Type ? 1.0 : 1.25);
            QVERIFY(std::abs(graphic.getMarginLeft() - 10.0) < 1e-3);
        }
    }

    // Issue #2297: "Style Sheet" is a checkbox like "Style", on unless saved off (a profile
    // from before the checkbox has its sheet applied). Widget Options showed the saved path
    // only if its file existed, so for a drive that is not mounted OK saved an empty one.
    void widgetOptionsShowSavedStyleSheet()
    {
        const auto restore = qScopeGuard(&clearStyleSheetSettings);
        const QString missing = directory.filePath("not mounted/missing.qss");
        QSettings settings;
        settings.setValue("Widgets/StyleSheet", missing);
        widgetOptions([&](LC_WidgetOptionsDialog* dialog) {
            QCOMPARE(dialog->stylesheet_field->text(), missing);
            QVERIFY(dialog->stylesheet_checkbox->isChecked());
        });
        QCOMPARE(settings.value("Widgets/StyleSheet").toString(), missing);
        QVERIFY(settings.value("Widgets/AllowStyleSheet").toBool());

        settings.setValue("Widgets/AllowStyleSheet", 0);
        widgetOptions([&](LC_WidgetOptionsDialog* dialog) {
            QCOMPARE(dialog->stylesheet_field->text(), missing);
            QVERIFY(!dialog->stylesheet_checkbox->isChecked());
        });
        QCOMPARE(settings.value("Widgets/StyleSheet").toString(), missing);
        QVERIFY(!settings.value("Widgets/AllowStyleSheet").toBool());

        // nothing saved is on too, so a path typed in is applied as before
        settings.remove("Widgets/StyleSheet");
        settings.remove("Widgets/AllowStyleSheet");
        widgetOptions([](LC_WidgetOptionsDialog* dialog) {
            QVERIFY(dialog->stylesheet_field->text().isEmpty());
            QVERIFY(dialog->stylesheet_checkbox->isChecked());
        }, false);
    }

    // Unticking removes the sheet at once and keeps the path, Ctrl+T does not bring it
    // back, ticking applies it again, Cancel changes nothing, and the folder button
    // ticks the box with the file it picked.
    void widgetOptionsSwitchStyleSheet()
    {
        const auto restore = qScopeGuard(&clearStyleSheetSettings);
        const QByteArray content = "QToolTip { color: red; }";
        const QString sheet = writeStyleSheet("widget.qss", content);
        QVERIFY(!sheet.isEmpty());
        QSettings settings;
        settings.setValue("Widgets/StyleSheet", sheet);
        widgetOptions([](LC_WidgetOptionsDialog*) {});
        QCOMPARE(qApp->styleSheet(), QString::fromLatin1(content));

        widgetOptions([](LC_WidgetOptionsDialog* dialog) { dialog->stylesheet_checkbox->setChecked(false); });
        QVERIFY(qApp->styleSheet().isEmpty());
        QCOMPARE(settings.value("Widgets/StyleSheet").toString(), sheet);
        QVERIFY(!settings.value("Widgets/AllowStyleSheet").toBool());
        QC_ApplicationWindow::getAppWindow()->reloadStyleSheet();
        QVERIFY(qApp->styleSheet().isEmpty());

        widgetOptions([](LC_WidgetOptionsDialog* dialog) { dialog->stylesheet_checkbox->setChecked(true); }, false);
        QVERIFY(qApp->styleSheet().isEmpty());
        widgetOptions([](LC_WidgetOptionsDialog* dialog) { dialog->stylesheet_checkbox->setChecked(true); });
        QCOMPARE(qApp->styleSheet(), QString::fromLatin1(content));

        // CTest runs this target with QT_QPA_PLATFORM=offscreen, so the picker is a
        // QWidget dialog that the timer can drive.
        widgetOptions([&](LC_WidgetOptionsDialog* dialog) {
            dialog->stylesheet_checkbox->setChecked(false);
            dialog->stylesheet_field->clear();
            // selectFile() leaves the name alone while the field has the focus, so type it;
            // a dialog that does not accept it is rejected instead of hanging the test.
            int attempts = 0;
            QTimer pick;
            connect(&pick, &QTimer::timeout, [&] {
                for (QWidget* widget : QApplication::topLevelWidgets()) {
                    auto* files = qobject_cast<QFileDialog*>(widget);
                    if (files == nullptr || !files->isVisible()) continue;
                    if (auto* name = files->findChild<QLineEdit*>("fileNameEdit")) name->setText(sheet);
                    if (++attempts < 100) static_cast<QDialog*>(files)->accept();
                    else files->reject();
                }
            });
            pick.start(10);
            dialog->stylesheet_button->click();
            QVERIFY(dialog->stylesheet_checkbox->isChecked());
            QCOMPARE(QDir::fromNativeSeparators(dialog->stylesheet_field->text()), sheet);
        });
    }

    // At start-up the sheet is applied if its box is ticked or was never saved.
    void startupStyleSheet_data()
    {
        QTest::addColumn<bool>("saved");
        QTest::addColumn<QVariant>("allow");
        QTest::addColumn<bool>("applied");
        QTest::newRow("path, flag never saved") << true << QVariant() << true;
        QTest::newRow("path, flag on") << true << QVariant(1) << true;
        QTest::newRow("path, flag off") << true << QVariant(0) << false;
        QTest::newRow("nothing saved") << false << QVariant() << false;
    }

    void startupStyleSheet()
    {
        QFETCH(bool, saved);
        QFETCH(QVariant, allow);
        QFETCH(bool, applied);
        const auto restore = qScopeGuard(&clearStyleSheetSettings);
        const QByteArray content = "QToolTip { color: blue; }";
        const QString sheet = writeStyleSheet("startup.qss", content);
        QVERIFY(!sheet.isEmpty());
        QSettings settings;
        if (saved) settings.setValue("Widgets/StyleSheet", sheet);
        if (allow.isValid()) settings.setValue("Widgets/AllowStyleSheet", allow);
        const bool disabled = allow.isValid() && !allow.toBool();
        if (disabled)
        {
            // Reinitialize after a sheet was loaded to make sure disabling it clears both
            // the application sheet and the path used by Ctrl+T.
            qApp->setStyleSheet(QString());
            settings.setValue("Widgets/AllowStyleSheet", 1);
            QC_ApplicationWindow::getAppWindow()->initSettings();
            QCOMPARE(qApp->styleSheet(), QString::fromLatin1(content));
            settings.setValue("Widgets/AllowStyleSheet", 0);
        }
        else
            qApp->setStyleSheet(QString());

        QC_ApplicationWindow::getAppWindow()->initSettings();
        QCOMPARE(qApp->styleSheet(), applied ? QString::fromLatin1(content) : QString());
        if (disabled)
        {
            QC_ApplicationWindow::getAppWindow()->reloadStyleSheet();
            QVERIFY(qApp->styleSheet().isEmpty());
        }
    }

    // Help > License shows the licences of the bundled fonts beside the GPLv2: the GPLv3 of
    // WenQuanYi Micro Hei and the OFL of Noto Sans SC/TC.  The dialog is modal, so it is
    // read from a timer, and closed after five seconds whatever it shows.
    void licenseWindowListsBundledLicences()
    {
        QStringList names;
        QStringList empty;
        int ticks = 0;
        QTimer answer;
        connect(&answer, &QTimer::timeout, [&] {
            ++ticks;
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                auto* dialog = qobject_cast<QDialog*>(widget);
                if (dialog == nullptr || !dialog->isVisible()) continue;
                const auto* list = dialog->findChild<QListWidget*>("list");
                if (list == nullptr && ticks < 500) continue;
                answer.stop();
                for (int i = 0; list != nullptr && i < list->count(); ++i) {
                    names << list->item(i)->text();
                    if (list->item(i)->whatsThis().trimmed().isEmpty()) empty << list->item(i)->text();
                }
                dialog->reject();
                return;
            }
        });
        answer.start(10);
        QC_ApplicationWindow::getAppWindow()->invokeLicenseWindow();
        QCOMPARE(names, QStringList({"readme", "GPLv2", "GPLv3", "OFL (Noto Sans SC/TC)"}));
        QVERIFY2(empty.isEmpty(), qPrintable("empty: " + empty.join(", ")));
    }

    void picBoxFieldCount()
    {
        QFETCH(QByteArray, record);
        QFETCH(unsigned, lineCount);
        QFile file(directory.filePath("box.pic"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(record), qint64(record.size()));
        file.close();
        RS_Graphic graphic;
        graphic.newDoc();
        RS_StaticGraphicView view(100, 100, nullptr);
        view.setContainer(&graphic);
        Doc_plugin_interface document(&graphic, &view, nullptr);
        picPunto dialog;
        const auto edits = dialog.findChildren<QLineEdit*>();
        QCOMPARE(edits.size(), 2);
        edits.at(0)->setText(file.fileName());
        edits.at(1)->setText("1");
        QTimer dismissMessage;
        connect(&dismissMessage, &QTimer::timeout, [] {
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                if (auto* message = qobject_cast<QMessageBox*>(widget)) message->accept();
            }
        });
        dismissMessage.start(10);
        dialog.processFile(&document);
        QCOMPARE(graphic.count(), lineCount);
    }
    // Issue #3229: a hidden layer can be the current layer, and stays hidden.
    // Since 2.2.1.6 clicking its name did nothing, and hiding the current
    // layer made another one current.
    void hiddenLayerCanBeCurrent()
    {
        RS_Graphic graphic;
        graphic.newDoc();
        auto* construction = new RS_Layer("Construction");
        auto* walls = new RS_Layer("Walls");
        graphic.addLayer(construction);
        graphic.addLayer(walls);
        graphic.toggleLayer(construction);
        QVERIFY(construction->isFrozen());

        graphic.activateLayer(construction);
        QCOMPARE(graphic.getActiveLayer(), construction);
        QVERIFY(construction->isFrozen());

        // what is drawn is hidden with the layer, and goes to it
        auto* line = new RS_Line(&graphic, RS_LineData({0, 0}, {10, 0}));
        line->setLayerToActive();
        graphic.addEntity(line);
        QCOMPARE(line->getLayer(), construction);
        QVERIFY(!line->isVisible());
    }

    void hidingTheCurrentLayerKeepsItCurrent()
    {
        RS_Graphic graphic;
        graphic.newDoc();
        RS_Layer* zero = graphic.findLayer("0");
        auto* walls = new RS_Layer("Walls");
        graphic.addLayer(walls);
        graphic.activateLayer(walls);

        // its eye icon
        graphic.toggleLayer(walls);
        QVERIFY(walls->isFrozen());
        QCOMPARE(graphic.getActiveLayer(), walls);
        graphic.toggleLayer(walls);
        QVERIFY(!walls->isFrozen());

        // editing it
        RS_Layer edited(*walls);
        edited.freeze(true);
        graphic.editLayer(walls, edited);
        QVERIFY(walls->isFrozen());
        QCOMPARE(graphic.getActiveLayer(), walls);
        graphic.toggleLayer(walls);

        // "Hide all layers except current" leaves it shown
        graphic.freezeAllLayers(true);
        QVERIFY(!walls->isFrozen());
        QVERIFY(zero->isFrozen());
        QCOMPARE(graphic.getActiveLayer(), walls);

        // a hidden layer clicked in the list becomes current, hidden
        graphic.activateLayer(zero);
        QCOMPARE(graphic.getActiveLayer(), zero);
        QVERIFY(zero->isFrozen());
        QVERIFY(!walls->isFrozen());
    }

    // Only the removal of the current layer picks another one: a layer that is
    // shown first.
    void removedCurrentLayerFallsBackToShownLayer()
    {
        RS_Graphic graphic;
        graphic.newDoc();
        RS_Layer* zero = graphic.findLayer("0");
        auto* doors = new RS_Layer("Doors");
        auto* walls = new RS_Layer("Walls");
        graphic.addLayer(doors);
        graphic.addLayer(walls);
        zero->freeze(true);
        doors->freeze(true);
        graphic.activateLayer(walls);
        graphic.removeLayer(walls);
        // the first layers are hidden, none is shown: the first one, still hidden
        QCOMPARE(graphic.getActiveLayer(), zero);
        QVERIFY(zero->isFrozen());

        auto* roof = new RS_Layer("Roof");
        graphic.addLayer(roof);
        graphic.activateLayer(doors);
        graphic.removeLayer(doors);
        QCOMPARE(graphic.getActiveLayer(), roof);
        QVERIFY(!roof->isFrozen());
    }

    // The current layer a drawing was saved with is current when it opens, also
    // when it is hidden.
    void hiddenCurrentLayerSurvivesDxfRoundTrip()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        RS_Graphic source;
        source.newDoc();
        auto* construction = new RS_Layer("Construction");
        source.addLayer(construction);
        source.activateLayer(construction);
        source.toggleLayer(construction);
        QVERIFY(construction->isFrozen());
        const QString path = directory.filePath("hidden-current.dxf");
        QVERIFY(RS_FileIO::instance()->fileExport(source, path, RS2::FormatDXFRW));

        RS_Graphic result;
        QVERIFY(result.open(path, RS2::FormatDXFRW));
        RS_Layer* restored = result.findLayer("Construction");
        QVERIFY(restored != nullptr);
        QVERIFY(restored->isFrozen());
        QCOMPARE(result.getActiveLayer(), restored);
    }

    // Clicking the name of a hidden layer in the Layer Tree makes it current.
    void layerTreeActivatesHiddenLayer()
    {
        RS_Graphic graphic;
        graphic.newDoc();
        RS_Layer* zero = graphic.findLayer("0");
        auto* walls = new RS_Layer("Walls");
        graphic.addLayer(walls);
        graphic.activateLayer(zero);
        walls->freeze(true);
        RS_StaticGraphicView view(100, 100, nullptr);
        view.setContainer(&graphic);
        LC_LayerTreeWidget tree(nullptr, nullptr);
        tree.setLayerList(graphic.getLayerList());
        tree.set_view(&view);
        tree.set_document(&graphic);
        auto* treeView = tree.findChild<LC_LayerTreeView*>();
        QVERIFY(treeView != nullptr);
        QAbstractItemModel* model = treeView->model();
        QModelIndex wallsIndex;
        for (int row = 0; row < model->rowCount(); ++row) {
            const QModelIndex index = model->index(row, LC_LayerTreeModel::NAME);
            if (index.data().toString() == "Walls")
                wallsIndex = index;
        }
        QVERIFY(wallsIndex.isValid());
        tree.slotTreeClicked(wallsIndex);
        QCOMPARE(graphic.getActiveLayer(), walls);
        QVERIFY(walls->isFrozen());
    }

    // Issue #3319: layer rows can be light even under a dark application
    // palette; selected rows use the view's separate highlight background.
    void layerTreeIconContrastFollowsRowAndSelection()
    {
        RS_Graphic graphic;
        graphic.newDoc();
        RS_Layer* zero = graphic.findLayer("0");
        QVERIFY(zero != nullptr);
        graphic.addLayer(new RS_Layer("Walls"));
        graphic.addLayer(new RS_Layer("Group-Child"));
        graphic.activateLayer(zero);

        QWidget parent;
        QTreeView view(&parent);
        LC_LayerTreeModelOptions options;
        options.activeLayerBgColor = Qt::white;
        options.virtualLayerBgColor = Qt::white;
        LC_LayerTreeModel model(&parent, &options);
        view.setModel(&model);
        model.setLayerList(graphic.getLayerList());

        QPalette palette = view.palette();
        for (QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            palette.setColor(group, QPalette::Base, Qt::black);
            palette.setColor(group, QPalette::Highlight, Qt::black);
        }
        view.setPalette(palette);

        QModelIndex active, normal, virtualRow;
        for (int row = 0; row < model.rowCount(QModelIndex()); ++row) {
            const QModelIndex name = model.index(row, LC_LayerTreeModel::NAME, QModelIndex());
            if (name.data().toString() == "0") active = name;
            if (name.data().toString() == "Walls") normal = name;
            if (name.data().toString() == "Group") virtualRow = name;
        }
        QVERIFY(active.isValid());
        QVERIFY(normal.isValid());
        QVERIFY(virtualRow.isValid());

        const auto iconFor = [&model](const QModelIndex& row, int column) {
            const QModelIndex index = model.index(row.row(), column, row.parent());
            return qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        };
        const QSize size(48, 48);
        const auto render = [&size](const QIcon& icon, QIcon::Mode mode = QIcon::Normal) {
            return icon.pixmap(size, mode).toImage();
        };
        const QImage visibleLight = render(QIcon(":/icons/visible.svg"));
        const QImage visibleDark = render(QIcon(":/icons/dark/visible.svg"));
        QVERIFY(!visibleLight.isNull());
        QVERIFY(visibleLight != visibleDark);
        QCOMPARE(render(iconFor(active, LC_LayerTreeModel::VISIBLE)), visibleLight);
        QCOMPARE(render(iconFor(normal, LC_LayerTreeModel::VISIBLE)), visibleDark);
        QCOMPARE(render(iconFor(virtualRow, LC_LayerTreeModel::EMPTY)),
                 render(QIcon(":/icons/copy.svg")));
        QCOMPARE(render(iconFor(active, LC_LayerTreeModel::VISIBLE), QIcon::Selected), visibleDark);

        // A light selection and a dark active-row setting must select the
        // corresponding assets independently of one another.
        for (QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
            palette.setColor(group, QPalette::Highlight, Qt::white);
        view.setPalette(palette);
        options.activeLayerBgColor = Qt::black;
        QCOMPARE(render(iconFor(active, LC_LayerTreeModel::VISIBLE)), visibleDark);
        QCOMPARE(render(iconFor(active, LC_LayerTreeModel::VISIBLE), QIcon::Selected), visibleLight);
    }

    // A layer added hidden, as a paste or a library insert brings one in, does
    // not become current: what is pasted goes to the current layer, and would
    // not be seen. A layer added shown becomes current, as before.
    void addedHiddenLayerIsNotMadeCurrent()
    {
        RS_Graphic graphic;
        graphic.newDoc();
        RS_Layer* zero = graphic.findLayer("0");
        QG_LayerWidget widget(nullptr, nullptr);
        widget.setLayerList(graphic.getLayerList(), false);
        graphic.addLayerListListener(&widget);
        auto* hidden = new RS_Layer("Hidden");
        hidden->freeze(true);
        graphic.addLayer(hidden);
        QCOMPARE(graphic.getActiveLayer(), zero);
        auto* shown = new RS_Layer("Shown");
        graphic.addLayer(shown);
        QCOMPARE(graphic.getActiveLayer(), shown);
        graphic.removeLayerListListener(&widget);
    }

    // Issue #3228: "Hide all layers" now says "except current". With the Layer List filtered, the
    // current layer was still hidden and a layer the filter left visible was
    // made current instead.
    void hideAllLayersKeepsCurrent_data()
    {
        QTest::addColumn<bool>("filtered");
        QTest::newRow("every layer listed") << false;
        QTest::newRow("list filtered to Wall*") << true;
    }

    void hideAllLayersKeepsCurrent()
    {
        QFETCH(bool, filtered);
        RS_Graphic graphic;
        graphic.newDoc();
        RS_Layer* zero = graphic.findLayer("0");
        QVERIFY(zero != nullptr);
        auto* doors = new RS_Layer("Doors");
        auto* wall1 = new RS_Layer("Wall1");
        auto* wall2 = new RS_Layer("Wall2");
        for (RS_Layer* layer : {doors, wall1, wall2})
            graphic.addLayer(layer);
        graphic.activateLayer(wall1);
        QCOMPARE(graphic.getActiveLayer(), wall1);
        if (filtered) {
            zero->visibleInLayerList(false);
            doors->visibleInLayerList(false);
        }

        graphic.freezeAllLayers(true);
        QCOMPARE(graphic.getActiveLayer(), wall1);
        QVERIFY(!wall1->isFrozen());
        QVERIFY(wall2->isFrozen());
        // a layer the filter does not list is left as it is
        QCOMPARE(doors->isFrozen(), !filtered);
        QCOMPARE(zero->isFrozen(), !filtered);

        graphic.freezeAllLayers(false);
        for (const RS_Layer* layer : {zero, doors, wall1, wall2})
            QVERIFY(!layer->isFrozen());
        QCOMPARE(graphic.getActiveLayer(), wall1);
    }

    // The same in the Layer Tree, whose filter either highlights the matching
    // layers or shows only those.
    void hideAllLayersInTreeKeepsCurrent_data()
    {
        QTest::addColumn<QString>("filter");
        QTest::addColumn<bool>("highlight");
        QTest::newRow("no filter") << QString() << true;
        QTest::newRow("highlighting Wall") << QString("Wall") << true;
        QTest::newRow("showing Wall only") << QString("Wall") << false;
    }

    void hideAllLayersInTreeKeepsCurrent()
    {
        QFETCH(QString, filter);
        QFETCH(bool, highlight);
        RS_Graphic graphic;
        graphic.newDoc();
        RS_Layer* zero = graphic.findLayer("0");
        QVERIFY(zero != nullptr);
        auto* doors = new RS_Layer("Doors");
        auto* wall1 = new RS_Layer("Wall1");
        auto* wall2 = new RS_Layer("Wall2");
        for (RS_Layer* layer : {doors, wall1, wall2})
            graphic.addLayer(layer);
        graphic.activateLayer(wall1);
        RS_StaticGraphicView view(100, 100, nullptr);
        view.setContainer(&graphic);
        LC_LayerTreeWidget tree(nullptr, nullptr);
        tree.setLayerList(graphic.getLayerList());
        tree.set_view(&view);
        tree.set_document(&graphic);
        auto* filterEdit = tree.findChild<QLineEdit*>();
        QCheckBox* highlightMode = nullptr;
        for (QCheckBox* box : tree.findChildren<QCheckBox*>()) {
            if (box->text() == "Highlight Mode")
                highlightMode = box;
        }
        QVERIFY(filterEdit != nullptr);
        QVERIFY(highlightMode != nullptr);
        if (highlightMode->isChecked() != highlight)
            highlightMode->click();
        filterEdit->setText(filter);

        tree.hideAllLayers();
        QCOMPARE(graphic.getActiveLayer(), wall1);
        QVERIFY(!wall1->isFrozen());
        QVERIFY(wall2->isFrozen());
        // a layer the filter takes out of the tree is left as it is
        const bool listed = highlight || filter.isEmpty();
        QCOMPARE(doors->isFrozen(), listed);
        QCOMPARE(zero->isFrozen(), listed);
    }

    void cancelDimensionOption()
    {
        CommandLineDrawing cad;
        QVERIFY(cad.ready());
        for (auto tool : {RS2::ActionDimAligned, RS2::ActionDimAngular, RS2::ActionDimRadial,
                          RS2::ActionDimDiametric, RS2::ActionDimLinear}) {
            auto* dim = cad.handler->setCurrentAction(tool);
            QVERIFY(dim);
            const int initial = dim->getStatus();
            QVERIFY(cad.handler->command("help"));
            QCOMPARE(dim->getStatus(), initial);
            QVERIFY(cad.handler->command(tool == RS2::ActionDimLinear ? "angle" : "text"));
            QVERIFY(dim->getStatus() != initial);
            QTest::keyClick(cad.commands->leCommand, Qt::Key_Escape);
            QCOMPARE(cad.drawing->getGraphicView()->getCurrentAction(), dim);
            QCOMPARE(dim->getStatus(), initial);
            if (tool == RS2::ActionDimLinear) {
                // Invalid angle input must not become the next dimension point.
                for (const char* input : {"45", "@10,10"}) {
                    QVERIFY(cad.handler->command("angle"));
                    QVERIFY(cad.handler->command(input));
                    QCOMPARE(dim->getStatus(), initial);
                }
            }
        }
    }

    void dimensionTextConsumesCoordinateAsLabel()
    {
        CommandLineDrawing cad;
        QVERIFY(cad.ready());
        auto* dim = dynamic_cast<RS_ActionDimension*>(cad.handler->setCurrentAction(RS2::ActionDimAligned));
        QVERIFY(dim);
        const int initial = dim->getStatus();
        for (const char* label : {"@10,10", "Bay A,1", "Help", "?", "text", "Line"}) {
            cad.type("text");
            QVERIFY(dim->getStatus() != initial);
            cad.type(label);
            QCOMPARE(cad.drawing->getGraphicView()->getCurrentAction(), static_cast<RS_ActionInterface*>(dim));
            QCOMPARE(dim->getText(), QString::fromLatin1(label));
            QCOMPARE(dim->getStatus(), initial);
        }
        cad.type("3,7");
        QVERIFY(dim->getStatus() != initial);
        QCOMPARE(cad.relativeZero().x, 3.);
        QCOMPARE(cad.relativeZero().y, 7.);

        const int nextPoint = dim->getStatus();
        cad.type("text");
        QVERIFY(dim->getStatus() != nextPoint);
        QTest::keyClick(cad.commands->leCommand, Qt::Key_Escape);
        QCOMPARE(cad.drawing->getGraphicView()->getCurrentAction(), static_cast<RS_ActionInterface*>(dim));
        QCOMPARE(dim->getStatus(), nextPoint);
        QCOMPARE(dim->getText(), QString("Line"));
        cad.type("@10,10");
        QCOMPARE(cad.graphic()->count(), 0);
        QCOMPARE(cad.relativeZero().x, 13.);
        QCOMPARE(cad.relativeZero().y, 17.);
    }

    // Issue #3452: leaving a text prompt must not disable points for the next tool.
    void floatingCommandLineTakesNextPoint_data()
    {
        QTest::addColumn<int>("tool");
        QTest::addColumn<bool>("interruptText");
        QTest::addColumn<QByteArray>("point");
        for (const auto tool : {RS2::ActionDrawLine, RS2::ActionDrawPolyline}) {
            const QByteArray name = tool == RS2::ActionDrawLine ? "line" : "polyline";
            for (const QByteArray& point : {QByteArray("13,17"), QByteArray("@10,10")}) {
                QTest::newRow(name + " " + point) << int(tool) << false << point;
                QTest::newRow(name + " after text " + point) << int(tool) << true << point;
            }
        }
    }

    void floatingCommandLineTakesNextPoint()
    {
        QFETCH(int, tool);
        QFETCH(bool, interruptText);
        QFETCH(QByteArray, point);
        CommandLineDrawing cad;
        QVERIFY(cad.ready());
        auto* dock = cad.window->findChild<QDockWidget*>("command_dockwidget");
        QVERIFY(dock);
        const bool wasFloating = dock->isFloating();
        const bool wasVisible = cad.window->isVisible();
        const auto restore = qScopeGuard([&] {
            dock->setFloating(wasFloating);
            cad.window->setVisible(wasVisible);
        });
        cad.window->show();
        dock->setFloating(true);
        if (interruptText) {
            auto* dim = cad.handler->setCurrentAction(RS2::ActionDimAligned);
            QVERIFY(dim);
            const int status = dim->getStatus();
            cad.type("text");
            QVERIFY(dim->getStatus() != status);
        }

        auto* action = cad.handler->setCurrentAction(static_cast<RS2::ActionType>(tool));
        QVERIFY(action);
        RS_CoordinateEvent first(RS_Vector(3., 7.));
        action->coordinateEvent(&first);
        cad.window->slotFocusCommandLine();
        QApplication::processEvents();
        QVERIFY(dock->isFloating());
        QVERIFY(cad.commands->leCommand->isVisible());
        QVERIFY(cad.commands->leCommand->hasFocus());
        cad.type(point.constData());
        QCOMPARE(cad.graphic()->count(), 1);
        auto* entity = cad.graphic()->lastEntity();
        QVERIFY(entity);
        QCOMPARE(entity->rtti(), tool == RS2::ActionDrawLine ? RS2::EntityLine : RS2::EntityPolyline);
        QCOMPARE(entity->getStartpoint().x, 3.);
        QCOMPARE(entity->getStartpoint().y, 7.);
        QCOMPARE(entity->getEndpoint().x, 13.);
        QCOMPARE(entity->getEndpoint().y, 17.);
    }

    // Issue #3302: a point typed into the command line answers "Specify first corner" of
    // Rectangle (2 points), and the relative point after it completes the rectangle.  The tool
    // read 10,10 as the number 10 and left the point unanswered.
    void rectangleTakesTypedPointsFromTheCommandLine()
    {
        CommandLineDrawing cad;
        QVERIFY(cad.ready());
        auto* rectangle = dynamic_cast<LC_ActionDrawRectangle2Points*>(
            cad.handler->setCurrentAction(RS2::ActionDrawRectangle2Points));
        QVERIFY(rectangle != nullptr);
        QCOMPARE(rectangle->getStatus(), int(LC_ActionDrawRectangle2Points::SetPoint1));

        cad.type("10,10");
        QCOMPARE(rectangle->getStatus(), int(LC_ActionDrawRectangle2Points::SetPoint2));
        // the next @x,y is measured from the corner, as after a click
        QCOMPARE(cad.relativeZero().x, 10.);
        QCOMPARE(cad.relativeZero().y, 10.);
        QVERIFY(!cad.commands->teHistory->toPlainText().contains("Unknown command"));

        cad.type("@100,50");
        QVERIFY(cad.graphic()->count() > 0);
        const auto [low, high] = cad.bounds();
        QCOMPARE(low.x, 10.);
        QCOMPARE(low.y, 10.);
        QCOMPARE(high.x, 110.);
        QCOMPARE(high.y, 60.);
    }

    // The size of a rectangle is a point too: 100,50 was read as the number 50, and dropped.
    void rectangleTakesTypedSizeFromTheCommandLine()
    {
        CommandLineDrawing cad;
        QVERIFY(cad.ready());
        auto* rectangle = dynamic_cast<LC_ActionDrawRectangle2Points*>(
            cad.handler->setCurrentAction(RS2::ActionDrawRectangle2Points));
        QVERIFY(rectangle != nullptr);

        RS_CoordinateEvent corner(RS_Vector(10., 10.)); // what a click on the first corner sends
        rectangle->coordinateEvent(&corner);
        cad.type("size");
        QCOMPARE(rectangle->getStatus(), int(LC_ActionDrawRectangle2Points::SetSize));
        cad.type("100,50");
        QVERIFY(cad.graphic()->count() > 0);
        const auto [low, high] = cad.bounds();
        QCOMPARE(low.x, 10.);
        QCOMPARE(low.y, 10.);
        QCOMPARE(high.x, 110.);
        QCOMPARE(high.y, 60.);
    }
};

QTEST_MAIN(LC_StaticAnalysisTests)
#include "static_analysis_tests.moc"

/*
 * This file is part of LibreCAD, distributed under the GNU General Public
 * License version 2 or (at your option) any later version.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QEvent>
#include <QEventLoop>
#include <QLineEdit>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMenu>
#include <QMimeData>
#include <QPointer>
#include <QProcess>
#include <QRadioButton>
#include <QTimer>

#include "lc_actioncontext.h"
#include "lc_actiongroupmanager.h"
#include "lc_actiontestsupport.h"
#include "lc_dlg_dimension.h"
#include "lc_dimordinate.h"
#include "lc_graphicviewport.h"
#include "lc_menufactory_graphicview.h"
#include "lc_properties_sheet.h"
#include "lc_property_container.h"
#include "lc_property_qstring.h"
#include "lc_property_qstring_lineedit_view.h"
#include "lc_propertysheet_widget_options.h"
#include "lc_propertysheetwidget.h"
#include "lc_undosection.h"
#include "rs_dimaligned.h"
#include "rs_dimlinear.h"
#include "rs_graphic.h"
#include "rs_leader.h"
#include "rs_line.h"
#include "rs_fontlist.h"
#include "rs_settings.h"
#include "rs_system.h"
#include "rs_text.h"

namespace {
class ClipboardGuard {
public:
    ClipboardGuard() : saved(std::make_unique<QMimeData>()) {
        const QMimeData* current = QApplication::clipboard()->mimeData();
        if (current != nullptr) {
            for (const QString& format : current->formats()) saved->setData(format, current->data(format));
        }
    }
    ~ClipboardGuard() { QApplication::clipboard()->setMimeData(saved.release()); }
private:
    std::unique_ptr<QMimeData> saved;
};

class DimensionMenuFactory : public LC_MenuFactoryGraphicView {
public:
    DimensionMenuFactory() : LC_MenuFactoryGraphicView(nullptr, nullptr, nullptr) {}
    using LC_MenuFactoryGraphicView::createGVDimensionCopyActions;
};
}

TEST_CASE("Copyable read-only property uses a selectable editor", "[gui][properties][clipboard]") {
    (void)lc::test::application();
    ClipboardGuard clipboardGuard;
    LC_PropertyQString property(nullptr, true);
    property.setValue(QStringLiteral("12.345"));
    property.setReadOnly();
    LC_PropertyQStringLineEditView view(&property);
    LC_PropertyViewDescriptor descriptor(LC_PropertyQStringLineEditView::VIEW_NAME);
    descriptor[LC_PropertyQStringLineEditView::ATTR_COPYABLE_READ_ONLY] = true;
    view.applyAttributes(descriptor);

    QWidget parent;
    QEvent activation(QEvent::MouseButtonRelease);
    LC_PropertyViewEditable::EditActivationContext context(&activation);
    auto* editor = qobject_cast<QLineEdit*>(view.createValueEditor(&parent, QRect(0, 0, 200, 24), &context));
    REQUIRE(editor != nullptr);
    CHECK(editor->isReadOnly());
    CHECK(editor->text() == "12.345");
    editor->selectAll();
    const auto bindings = QKeySequence::keyBindings(QKeySequence::Copy);
    REQUIRE_FALSE(bindings.isEmpty());
    const QKeyCombination shortcut = bindings.first()[0];
    QKeyEvent copyEvent(QEvent::KeyPress, shortcut.key(), shortcut.keyboardModifiers(), "c");
    QCoreApplication::sendEvent(editor, &copyEvent);
    CHECK(QApplication::clipboard()->text() == "12.345");
#ifdef Q_OS_MACOS
    if (QGuiApplication::platformName() == "cocoa") {
        QProcess paste;
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&paste, &QProcess::finished, &loop, &QEventLoop::quit);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        paste.start("/usr/bin/pbpaste", QStringList{});
        timeout.start(5000);
        loop.exec();
        REQUIRE(paste.state() == QProcess::NotRunning);
        CHECK(paste.exitCode() == 0);
        CHECK(paste.readAllStandardOutput() == QByteArray("12.345"));
    }
#endif
    QApplication::clipboard()->clear();
    std::unique_ptr<QMenu> textMenu(editor->createStandardContextMenu());
    QAction* copyAction = nullptr;
    for (QAction* action : textMenu->actions()) {
        if (action->text().contains("Copy", Qt::CaseInsensitive)) copyAction = action;
    }
    REQUIRE(copyAction != nullptr);
    copyAction->trigger();
    CHECK(QApplication::clipboard()->text() == "12.345");
    textMenu.reset();
    delete editor;
}

TEST_CASE("Unavailable read-only property does not open a copy editor", "[gui][properties][clipboard]") {
    (void)lc::test::application();
    LC_PropertyQString property(nullptr, true);
    property.setValue(QString());
    property.setReadOnly();
    LC_PropertyQStringLineEditView view(&property);
    LC_PropertyViewDescriptor descriptor(LC_PropertyQStringLineEditView::VIEW_NAME);
    descriptor[LC_PropertyQStringLineEditView::ATTR_COPYABLE_READ_ONLY] = true;
    view.applyAttributes(descriptor);
    QWidget parent;
    QEvent activation(QEvent::MouseButtonRelease);
    LC_PropertyViewEditable::EditActivationContext context(&activation);
    CHECK(view.createValueEditor(&parent, QRect(0, 0, 200, 24), &context) == nullptr);
}

TEST_CASE("Dimension property sheet copies its measured value and closes the editor on detach", "[gui][properties][clipboard]") {
    (void)lc::test::application();
    ClipboardGuard clipboardGuard;
    LC_ActionContext context;
    LC_ActionGroupManager actions(nullptr);
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_DimensionData data;
    data.definitionPoint = RS_Vector(0, 3);
    data.middleOfText = RS_Vector(5, 3);
    data.style = "Standard";
    data.text = " ";
    auto* dimension = new RS_DimAligned(&graphic, data, {RS_Vector(0, 0), RS_Vector(10, 0)});
    graphic.addEntity(dimension);
    dimension->update();
    graphic.select(QList<RS_Entity*>{dimension}, true);

    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    context.setDocumentAndView(&graphic, &view);
    LC_PropertySheetWidget sheet(nullptr, &context, &actions);
    sheet.getOptions()->noSelectionWorkspace = false;
    sheet.getOptions()->noSelectionGraphicView = false;
    sheet.show();
    sheet.setGraphicView(&view);
    QCoreApplication::processEvents();

    auto* properties = sheet.findChild<LC_PropertiesSheet*>();
    REQUIRE(properties != nullptr);
    REQUIRE(properties->getPropertyContainer() != nullptr);
    QStringList propertyNames;
    for (const auto* property : properties->getPropertyContainer()->childProperties()) propertyNames << property->getName();
    INFO("root properties: " << propertyNames.join(", ").toStdString());
    CAPTURE(dimension->isSelected(), graphic.hasSelection());
    auto* measured = properties->findProperty("$_secDimText.$_secDimText$dimTextMeasurement");
    REQUIRE(measured != nullptr);
    REQUIRE(properties->setActiveProperty(measured, true));
    (void)properties->grab();
    int edits = 0;
    QObject::connect(properties, &LC_PropertiesSheet::propertyEdited, &sheet, [&edits] { ++edits; });
    QPoint valuePoint(-1, -1);
    for (int y = 0; y < properties->viewport()->height(); ++y) {
        const QPoint candidate(properties->viewport()->width() * 3 / 4, y);
        if (properties->getPropertyAt(candidate) == measured) {
            valuePoint = candidate;
            break;
        }
    }
    REQUIRE(valuePoint.x() >= 0);
    const QPoint globalPoint = properties->viewport()->mapToGlobal(valuePoint);
    QMouseEvent press(QEvent::MouseButtonPress, valuePoint, globalPoint, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, valuePoint, globalPoint, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(properties->viewport(), &press);
    QCoreApplication::sendEvent(properties->viewport(), &release);
    auto* editor = properties->findChild<QLineEdit*>("LCPropertyValueEditor");
    REQUIRE(editor != nullptr);
    CHECK(editor->isReadOnly());
    CHECK(editor->text() == "10");
    QKeyEvent attemptEdit(QEvent::KeyPress, Qt::Key_9, Qt::NoModifier, "9");
    QCoreApplication::sendEvent(editor, &attemptEdit);
    CHECK(editor->text() == "10");
    editor->selectAll();
    const QKeyCombination shortcut = QKeySequence::keyBindings(QKeySequence::Copy).first()[0];
    QKeyEvent copyEvent(QEvent::KeyPress, shortcut.key(), shortcut.keyboardModifiers(), "c");
    QCoreApplication::sendEvent(editor, &copyEvent);
    CHECK(QApplication::clipboard()->text() == "10");
    CHECK(edits == 0);
    QPointer<QLineEdit> alive(editor);
    QPointer<QMenu> textMenu(editor->createStandardContextMenu());
    QAction* popupCopy = nullptr;
    for (auto* action : textMenu->actions()) {
        if (action->text().contains("Copy", Qt::CaseInsensitive)) popupCopy = action;
    }
    REQUIRE(popupCopy != nullptr);
    textMenu->popup(QPoint(20, 20));
    QCoreApplication::processEvents();
    REQUIRE_FALSE(alive.isNull());
    QApplication::clipboard()->clear();
    textMenu->setActiveAction(popupCopy);
    QKeyEvent popupEnter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(textMenu.data(), &popupEnter);
    QCoreApplication::processEvents();
    CHECK(QApplication::clipboard()->text() == "10");
    delete textMenu.data();
    if (alive.isNull()) {
        QKeyEvent reactivateAfterPopup(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(properties, &reactivateAfterPopup);
        editor = properties->findChild<QLineEdit*>("LCPropertyValueEditor");
        REQUIRE(editor != nullptr);
        alive = editor;
    }
    QKeyEvent enterEditor(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(editor, &enterEditor);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(alive.isNull());
    QKeyEvent reactivateAfterEnter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(properties, &reactivateAfterEnter);
    editor = properties->findChild<QLineEdit*>("LCPropertyValueEditor");
    REQUIRE(editor != nullptr);
    alive = editor;
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(editor, &escape);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(alive.isNull());
    QKeyEvent reactivate(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(properties, &reactivate);
    editor = properties->findChild<QLineEdit*>("LCPropertyValueEditor");
    REQUIRE(editor != nullptr);
    alive = editor;
    // Offscreen can establish focus deterministically without an active desktop.
    if (QGuiApplication::platformName() == "offscreen") {
        sheet.activateWindow();
        editor->setFocus(Qt::OtherFocusReason);
        QCoreApplication::processEvents();
        REQUIRE(editor->hasFocus());
        QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
        QCoreApplication::sendEvent(editor, &tab);
        QCoreApplication::processEvents();
        CHECK((alive.isNull() || !alive->hasFocus()));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        if (alive.isNull()) {
            QKeyEvent reactivateAfterTab(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(properties, &reactivateAfterTab);
            editor = properties->findChild<QLineEdit*>("LCPropertyValueEditor");
            REQUIRE(editor != nullptr);
            alive = editor;
        }
    }
    QPointer<QMenu> menuDuringRebind(editor->createStandardContextMenu());
    menuDuringRebind->popup(QPoint(20, 20));
    QCoreApplication::processEvents();

    auto* other = new RS_DimAligned(&graphic, data, {RS_Vector(0, 0), RS_Vector(10, 0)});
    graphic.addEntity(other);
    other->update();
    graphic.select(QList<RS_Entity*>{other}, true);
    sheet.setGraphicView(&view);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(alive.isNull());
    CHECK(menuDuringRebind.isNull());
    QCoreApplication::processEvents();
    measured = properties->findProperty("$_secDimText.$_secDimText$dimTextMeasurement");
    REQUIRE(measured != nullptr);
    CHECK_FALSE(measured->isMultiValue());
    properties->setActiveProperty(measured, true);
    (void)properties->grab();
    QKeyEvent activateEqual(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(properties, &activateEqual);
    editor = properties->findChild<QLineEdit*>("LCPropertyValueEditor");
    REQUIRE(editor != nullptr);
    CHECK(editor->text() == "10");
    alive = editor;

    other->setExtensionPoint2(RS_Vector(11, 0));
    other->update();
    sheet.setGraphicView(&view);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(alive.isNull());
    QCoreApplication::processEvents();
    measured = properties->findProperty("$_secDimText.$_secDimText$dimTextMeasurement");
    REQUIRE(measured != nullptr);
    CHECK(measured->isMultiValue());
    properties->setActiveProperty(measured, true);
    (void)properties->grab();
    QKeyEvent activateMixed(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(properties, &activateMixed);
    CHECK(properties->findChild<QLineEdit*>("LCPropertyValueEditor") == nullptr);
    CHECK(edits == 0);

    graphic.select(QList<RS_Entity*>{other}, false);
    sheet.setGraphicView(&view);
    QCoreApplication::processEvents();
    measured = properties->findProperty("$_secDimText.$_secDimText$dimTextMeasurement");
    REQUIRE(measured != nullptr);
    properties->setActiveProperty(measured, true);
    (void)properties->grab();
    QKeyEvent activateBeforeDetach(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(properties, &activateBeforeDetach);
    alive = properties->findChild<QLineEdit*>("LCPropertyValueEditor");
    REQUIRE_FALSE(alive.isNull());
    {
        LC_UndoSection undo(&graphic, view.getViewPort());
        undo.addUndoable(dimension);
    }
    REQUIRE(graphic.undo());
    CHECK(dimension->isDeleted());
    view.defaultActionActivated(true, RS2::ActionDefault, RS2::ActionEditUndo);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(alive.isNull());
    REQUIRE(graphic.redo());
    graphic.select(QList<RS_Entity*>{dimension}, true);
    sheet.setGraphicView(&view);
    QCoreApplication::processEvents();
    measured = properties->findProperty("$_secDimText.$_secDimText$dimTextMeasurement");
    REQUIRE(measured != nullptr);
    properties->setActiveProperty(measured, true);
    (void)properties->grab();
    QKeyEvent activateAfterUndo(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(properties, &activateAfterUndo);
    alive = properties->findChild<QLineEdit*>("LCPropertyValueEditor");
    REQUIRE_FALSE(alive.isNull());
    sheet.setGraphicView(nullptr);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(alive.isNull());
}

TEST_CASE("Dimension dialog reflects pending geometry without modifying its entity", "[gui][properties][clipboard]") {
    (void)lc::test::application();
    ClipboardGuard clipboardGuard;
    RS_Graphic graphic;
    graphic.initForNewDocument();
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    RS_DimensionData data;
    data.definitionPoint = RS_Vector(0, 3);
    data.middleOfText = RS_Vector(5, 3);
    data.style = "Standard";
    RS_DimLinear dimension(&graphic, data, {RS_Vector(0, 0), RS_Vector(3, 4), 0, 0});
    dimension.update();
    LC_DlgDimension dialog(nullptr, view.getViewPort(), &dimension);
    auto* value = dialog.findChild<QLineEdit*>("leMeasuredValue");
    auto* angle = dialog.findChild<QLineEdit*>("leAngle");
    REQUIRE(value != nullptr);
    REQUIRE(angle != nullptr);
    CHECK(value->isReadOnly());
    CHECK(value->text() == "3");
    value->selectAll();
    const QKeyCombination shortcut = QKeySequence::keyBindings(QKeySequence::Copy).first()[0];
    QKeyEvent copyEvent(QEvent::KeyPress, shortcut.key(), shortcut.keyboardModifiers(), "c");
    QCoreApplication::sendEvent(value, &copyEvent);
    CHECK(QApplication::clipboard()->text() == "3");
    QKeyEvent attemptEdit(QEvent::KeyPress, Qt::Key_9, Qt::NoModifier, "9");
    QCoreApplication::sendEvent(value, &attemptEdit);
    CHECK(value->text() == "3");
    angle->setText("90");
    CHECK(value->text().toDouble() == Catch::Approx(4));
    angle->setText("invalid angle");
    CHECK(value->text().isEmpty());
    dialog.reject();
    CHECK(dimension.getAngle() == Catch::Approx(0));
    CHECK(dimension.getMeasuredValueText() == "3");

    view.getViewPort()->createUCS(RS_Vector(0, 0), M_PI_2);
    LC_DlgDimension rotatedDialog(nullptr, view.getViewPort(), &dimension);
    auto* rotatedValue = rotatedDialog.findChild<QLineEdit*>("leMeasuredValue");
    auto* rotatedAngle = rotatedDialog.findChild<QLineEdit*>("leAngle");
    REQUIRE(rotatedValue != nullptr);
    REQUIRE(rotatedAngle != nullptr);
    rotatedAngle->setText("0");
    CHECK(rotatedValue->text().toDouble() == Catch::Approx(4));
    rotatedDialog.reject();
    CHECK(dimension.getAngle() == Catch::Approx(0));

    RS_DimensionData ordinateData(data);
    ordinateData.definitionPoint = RS_Vector(10, 20);
    LC_DimOrdinate ordinate(&graphic, ordinateData, {RS_Vector(13, 24), RS_Vector(15, 25), true});
    ordinate.update();
    LC_DlgDimension ordinateDialog(nullptr, view.getViewPort(), &ordinate);
    auto* ordinateValue = ordinateDialog.findChild<QLineEdit*>("leMeasuredValue");
    auto* ordinateY = ordinateDialog.findChild<QRadioButton*>("rbOrdinateY");
    REQUIRE(ordinateValue != nullptr);
    REQUIRE(ordinateY != nullptr);
    CHECK(ordinateValue->text() == "3");
    ordinateY->setChecked(true);
    CHECK(ordinateValue->text() == "4");
    ordinateDialog.reject();
    CHECK(ordinate.isForXDirection());
}

TEST_CASE("Dimension dialog preserves the exact angle until its text changes", "[gui][properties][clipboard]") {
    (void)lc::test::application();
    RS_Graphic graphic;
    graphic.initForNewDocument();
    graphic.addDimStyle(new LC_DimStyle("Standard"));
    lc::test::TestGraphicView view;
    view.setDocument(&graphic);
    RS_DimensionData data;
    data.definitionPoint = RS_Vector(0, 3);
    data.middleOfText = RS_Vector(5, 3);
    data.style = "Standard";
    for (const double ucsAngle : {0.0, M_PI_2}) {
        view.getViewPort()->createUCS(RS_Vector(0, 0), ucsAngle);
        for (const double originalAngle : {1e-9, 0.123456789123456}) {
            CAPTURE(ucsAngle, originalAngle);
            RS_DimLinear dimension(&graphic, data, {RS_Vector(0, 0), RS_Vector(0, 1e6), originalAngle, 0});
            dimension.update();
            const QString measurement = dimension.getMeasuredValueText();
            LC_DlgDimension dialog(nullptr, view.getViewPort(), &dimension);
            auto* value = dialog.findChild<QLineEdit*>("leMeasuredValue");
            auto* angle = dialog.findChild<QLineEdit*>("leAngle");
            REQUIRE(value != nullptr);
            REQUIRE(angle != nullptr);
            const QString originalText = angle->text();
            CHECK(value->text() == measurement);
            angle->setText("invalid angle");
            CHECK(value->text().isEmpty());
            angle->setText(originalText);
            CHECK(value->text() == measurement);
            dialog.updateEntity();
            CHECK(dimension.getAngle() == originalAngle);
            CHECK(dimension.getMeasuredValueText() == measurement);
            LC_DlgDimension editedDialog(nullptr, view.getViewPort(), &dimension);
            editedDialog.findChild<QLineEdit*>("leAngle")->setText("45");
            const QString pendingValue = editedDialog.findChild<QLineEdit*>("leMeasuredValue")->text();
            CHECK_FALSE(pendingValue.isEmpty());
            editedDialog.updateEntity();
            CHECK(dimension.getAngle() != originalAngle);
            CHECK(dimension.getMeasuredValueText() == pendingValue);
        }
    }
}

TEST_CASE("Dimension menu actions copy snapshots of the context entity", "[gui][properties][clipboard]") {
    (void)lc::test::application();
    ClipboardGuard clipboardGuard;
    RS_Graphic graphic;
    graphic.initForNewDocument();
    RS_DimensionData data;
    data.definitionPoint = RS_Vector(0, 3);
    data.middleOfText = RS_Vector(5, 3);
    data.style = "Standard";
    data.text = "fixed label";
    RS_DimAligned dimension(&graphic, data, {RS_Vector(0, 0), RS_Vector(10, 0)});
    dimension.update();
    auto* selected = new RS_Line(&graphic, RS_Vector(0, 0), RS_Vector(1, 0));
    graphic.addEntity(selected);
    graphic.select(QList<RS_Entity*>{selected}, true);
    REQUIRE(selected->isSelected());
    CHECK_FALSE(dimension.isSelected());
    DimensionMenuFactory factory;
    QMenu menu;
    factory.createGVDimensionCopyActions(&menu, &dimension);
    REQUIRE(menu.actions().size() == 3);
    auto* value = menu.actions().at(0);
    auto* formatted = menu.actions().at(1);
    CHECK(value->text() == "Copy value");
    CHECK(formatted->text() == "Copy formatted");
    REQUIRE(value->isEnabled());
    REQUIRE(formatted->isEnabled());
    value->trigger();
    CHECK(QApplication::clipboard()->text() == "10");
    formatted->trigger();
    CHECK(QApplication::clipboard()->text() == "fixed label");
    CHECK(selected->isSelected());
    CHECK_FALSE(dimension.isSelected());

    dimension.setLabel(" ");
    dimension.update();
    formatted->trigger();
    CHECK(QApplication::clipboard()->text() == "fixed label");
    QMenu suppressed;
    factory.createGVDimensionCopyActions(&suppressed, &dimension);
    REQUIRE(suppressed.actions().size() == 3);
    CHECK(suppressed.actions().at(0)->isEnabled());
    CHECK_FALSE(suppressed.actions().at(1)->isEnabled());
    QApplication::clipboard()->setText("preserve");
    suppressed.actions().at(1)->trigger();
    CHECK(QApplication::clipboard()->text() == "preserve");

    RS_Line line(nullptr, RS_Vector(0, 0), RS_Vector(1, 0));
    QMenu unrelated;
    factory.createGVDimensionCopyActions(&unrelated, &line);
    CHECK(unrelated.isEmpty());
    RS_Leader leader(nullptr);
    factory.createGVDimensionCopyActions(&unrelated, &leader);
    CHECK(unrelated.isEmpty());

    RS_DimAligned invalid(nullptr, data, {RS_Vector(false), RS_Vector(0, 0)});
    QMenu invalidMenu;
    factory.createGVDimensionCopyActions(&invalidMenu, &invalid);
    REQUIRE(invalidMenu.actions().size() == 3);
    CHECK_FALSE(invalidMenu.actions().at(0)->isEnabled());
    CHECK_FALSE(invalidMenu.actions().at(1)->isEnabled());
    invalidMenu.actions().at(0)->trigger();
    CHECK(QApplication::clipboard()->text() == "preserve");
}

TEST_CASE("Text generation property rebuilds geometry through undo and redo",
          "[gui][properties][text][generation]") {
    if (QCoreApplication::instance() &&
        !qobject_cast<QApplication *>(QCoreApplication::instance()))
        SKIP("An existing QCoreApplication cannot host a QWidget");
    (void)lc::test::application();
    RS_SYSTEM->init("LibreCAD", "tests", "librecad", "text_generation_tests");
    struct FontGuard {
        QString previous;
        FontGuard() {
            LC_GROUP_GUARD("Paths"); previous = LC_GET_STR("Fonts", "");
            LC_SET("Fonts", QStringLiteral(LIBRECAD_SOURCE_DIR "/librecad/support/fonts"));
            RS_FONTLIST->clearFonts(); RS_FONTLIST->init();
        }
        ~FontGuard() {
            LC_GROUP_GUARD("Paths"); LC_SET("Fonts", previous);
            RS_FONTLIST->clearFonts(); RS_FONTLIST->init();
        }
    } fonts;
    REQUIRE(RS_FONTLIST->requestFont("iso3098"));
    LC_ActionContext context; LC_ActionGroupManager actions(nullptr);
    RS_Graphic graphic; graphic.initForNewDocument();
    RS_TextData data; data.style = "iso3098"; data.text = "F7";
    data.insertionPoint = {10, 20}; data.height = 9; data.widthRel = 1;
    data.updateMode = RS2::Update;
    auto *original = new RS_Text(&graphic, data); graphic.addEntity(original);
    const double beforeX = original->getMin().x;
    graphic.select(QList<RS_Entity *>{original}, true);
    lc::test::TestGraphicView view; view.setDocument(&graphic);
    context.setDocumentAndView(&graphic, &view);
    LC_PropertySheetWidget sheet(nullptr, &context, &actions);
    sheet.getOptions()->noSelectionWorkspace = false;
    sheet.getOptions()->noSelectionGraphicView = false;
    sheet.show(); sheet.setGraphicView(&view); QCoreApplication::processEvents();
    auto *properties = sheet.findChild<LC_PropertiesSheet *>(); REQUIRE(properties != nullptr);
    auto *generation = properties->findProperty("$_secText.$_secText$generation");
    REQUIRE(generation != nullptr);
    REQUIRE(properties->setActiveProperty(generation, true));
    (void)properties->grab();
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(properties, &enter);
    QComboBox *combo = nullptr;
    for (auto *candidate : properties->findChildren<QComboBox *>())
        if (candidate->count() == 4 && candidate->findData(int(RS_TextData::BackwardUpsideDown)) >= 0)
            combo = candidate;
    REQUIRE(combo != nullptr);
    combo->setCurrentIndex(combo->findData(int(RS_TextData::BackwardUpsideDown)));
    QEventLoop loop; QTimer::singleShot(100, &loop, &QEventLoop::quit); loop.exec();
    RS_Text *edited = nullptr;
    for (auto *entity : graphic)
        if (entity && !entity->isDeleted() && entity->rtti() == RS2::EntityText)
            edited = static_cast<RS_Text *>(entity);
    REQUIRE(edited != nullptr); REQUIRE(edited != original);
    CHECK(edited->getTextGeneration() == RS_TextData::BackwardUpsideDown);
    CHECK(edited->getMin().x < data.insertionPoint.x);
    REQUIRE(graphic.undo());
    CHECK_FALSE(original->isDeleted()); CHECK(edited->isDeleted());
    CHECK(original->getMin().x == Catch::Approx(beforeX));
    REQUIRE(graphic.redo());
    CHECK(original->isDeleted()); CHECK_FALSE(edited->isDeleted());
    CHECK(edited->getMin().x < data.insertionPoint.x);
}

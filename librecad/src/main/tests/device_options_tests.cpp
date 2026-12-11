#include <QComboBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "comboboxoption.h"

class DeviceOptionsTests : public QObject {
    Q_OBJECT

private slots:
    void canonicalIdentifiers();
};

void DeviceOptionsTests::canonicalIdentifiers() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);

    // Duplicate captions must not make selection or saving ambiguous.
    const QList<QPair<QString, QString>> devices{
        {QStringLiteral("Localized"), QStringLiteral("Mouse")},
        {QStringLiteral("Localized"), QStringLiteral("Tablet")},
        {QStringLiteral("Trackpad label"), QStringLiteral("Trackpad")},
        {QStringLiteral("Touchscreen label"), QStringLiteral("Touchscreen")},
    };

    ComboBoxOption widget(nullptr);
    widget.setOptionsList(devices);
    auto* combo = widget.findChild<QComboBox*>("comboBox");
    auto* save = widget.findChild<QPushButton*>("pushButton");
    QVERIFY(combo);
    QVERIFY(save);
    QSignalSpy saved(&widget, &ComboBoxOption::optionToSave);
    connect(&widget, &ComboBoxOption::optionToSave, &settings, [&settings](const QString& value) {
        settings.setValue("Hardware/Device", value);
    });

    for (int i = 0; i < devices.size(); ++i) {
        // Each legacy English setting must restore by ID, not by caption.
        settings.setValue("Hardware/Device", devices[i].second);
        widget.setCurrentOption(settings.value("Hardware/Device").toString());
        QCOMPARE(combo->currentIndex(), i);

        const int next = (i + 1) % devices.size();
        combo->setCurrentIndex(next);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, next)));
        QVERIFY(save->isEnabled());
        save->click();
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved.takeLast().at(0).toString(), devices[next].second);
        QCOMPARE(settings.value("Hardware/Device").toString(), devices[next].second);
        QVERIFY(!save->isEnabled());

        settings.sync();
        QSettings reopenedSettings(directory.filePath("settings.ini"), QSettings::IniFormat);
        ComboBoxOption reopened(nullptr);
        reopened.setOptionsList(devices);
        reopened.setCurrentOption(reopenedSettings.value("Hardware/Device").toString());
        auto* reopenedCombo = reopened.findChild<QComboBox*>("comboBox");
        QVERIFY(reopenedCombo);
        QCOMPARE(reopenedCombo->currentIndex(), next);
    }

    // The graphics view dispatches its special wheel handling on this ID.
    widget.setCurrentOption(QStringLiteral("Trackpad"));
    QCOMPARE(combo->currentData().toString(), QStringLiteral("Trackpad"));
}

QTEST_MAIN(DeviceOptionsTests)
#include "device_options_tests.moc"

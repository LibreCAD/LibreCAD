#include <QAction>
#include <QApplication>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QTranslator>
#include <QtTest>

#include "../align.h"
#include "document_interface.h"

// Align only needs getSelect for this routing test.  The remaining methods
// satisfy the plugin interface without creating or modifying a drawing.
class EmptyDocument final : public Document_Interface {
public:
    int selections = 0;
    void updateView() override {}
    void addPoint(QPointF*) override {}
    void addLine(QPointF*, QPointF*) override {}
    void addText(QString, QString, QPointF*, double, double, DPI::HAlign, DPI::VAlign) override {}
    void addCircle(QPointF*, qreal) override {}
    void addArc(QPointF*, qreal, qreal, qreal) override {}
    void addEllipse(QPointF*, QPointF*, qreal, qreal, qreal) override {}
    void addLines(const std::vector<QPointF>&, bool) override {}
    void addPolyline(const std::vector<Plug_VertexData>&, bool) override {}
    void addSplinePoints(const std::vector<QPointF>&, bool) override {}
    void addImage(int, QPointF*, QPointF*, QPointF*, int, int, QString, int, int, int) override {}
    void addInsert(QString, QPointF, QPointF, qreal) override {}
    QString addBlockfromFromdisk(QString) override { return {}; }
    void addEntity(Plug_Entity*) override {}
    Plug_Entity* newEntity(enum DPI::ETYPE) override { return nullptr; }
    void removeEntity(Plug_Entity*) override {}
    void setLayer(QString) override {}
    QString getCurrentLayer() override { return {}; }
    QStringList getAllLayer() override { return {}; }
    QStringList getAllBlocks() override { return {}; }
    bool deleteLayer(QString) override { return false; }
    void getCurrentLayerProperties(int*, DPI::LineWidth*, DPI::LineType*) override {}
    void getCurrentLayerProperties(int*, QString*, QString*) override {}
    void setCurrentLayerProperties(int, DPI::LineWidth, DPI::LineType) override {}
    void setCurrentLayerProperties(int, const QString&, const QString&) override {}
    bool getPoint(QPointF*, const QString&, QPointF*) override { return false; }
    Plug_Entity* getEnt(const QString&) override { return nullptr; }
    bool getSelect(QList<Plug_Entity*>*, const QString&) override { ++selections; return false; }
    bool getSelectByType(QList<Plug_Entity*>*, enum DPI::ETYPE, const QString&) override { return false; }
    bool getAllEntities(QList<Plug_Entity*>*, bool) override { return false; }
    void unselectEntities() override {}
    bool getVariableInt(const QString&, int*) override { return false; }
    bool getVariableDouble(const QString&, double*) override { return false; }
    bool addVariable(const QString&, int, int) override { return false; }
    bool addVariable(const QString&, double, int) override { return false; }
    bool getInt(int*, const QString&, const QString&) override { return false; }
    bool getReal(qreal*, const QString&, const QString&) override { return false; }
    bool getString(QString*, const QString&, const QString&) override { return false; }
    QString realToStr(qreal, int, int) override { return {}; }
};

class AlignTranslator final : public QTranslator {
public:
    bool isEmpty() const override { return false; }
    QString translate(const char* context, const char* source, const char*, int) const override {
        if (qstrcmp(context, "LC_Align") != 0) return {};
        if (qstrcmp(source, "Align") == 0) return QStringLiteral("Alinear");
        if (qstrcmp(source, "Align settings...") == 0) return QStringLiteral("....");
        return {};
    }
};

class AlignRoutingTests : public QObject {
    Q_OBJECT
private slots:
    void translatedMenuActions();
};

void AlignRoutingTests::translatedMenuActions() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());

    AlignTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    LC_Align plugin;
    const auto entries = plugin.getCapabilities().menuEntryPoints;
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries[0].menuEntryActionName, QStringLiteral("Alinear"));
    QCOMPARE(entries[1].menuEntryActionName, QStringLiteral("...."));

    for (int i = 0; i < entries.size(); ++i) {
        EmptyDocument document;
        QAction action(entries[i].menuEntryActionName, nullptr);
        action.setData(entries[i].menuEntryActionName);
        connect(&action, &QAction::triggered, &action, [&] {
            plugin.execComm(&document, nullptr, action.data().toString());
        });

        int dialogs = 0;
        QTimer::singleShot(0, [&dialogs] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                ++dialogs;
                if (auto* ok = box->button(QMessageBox::Ok)) ok->click();
            }
        });
        action.trigger();
        QCoreApplication::processEvents();
        QCOMPARE(dialogs, i);
        QCOMPARE(document.selections, 1);
    }
    QCoreApplication::removeTranslator(&translator);
}

QTEST_MAIN(AlignRoutingTests)
#include "align_routing_tests.moc"

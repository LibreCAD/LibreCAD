// SPDX-License-Identifier: GPL-2.0-or-later
// Verify the built-in icons remain visible when the Qt palette changes.

#include <QApplication>
#include <QAction>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QImage>
#include <QMenu>
#include <QPainter>
#include <QPalette>
#include <QScopedPointer>
#include <QStyle>
#include <QStyleFactory>
#include <QToolButton>
#include <QWindow>
#include <QtTest>

#include "lc_icon.h"

namespace {
class PaintCountingToolButton : public QToolButton {
public:
    int paintCount = 0;
protected:
    void paintEvent(QPaintEvent* event) override {
        ++paintCount;
        QToolButton::paintEvent(event);
    }
};

QPalette paletteWithBackground(const QPalette& base, const QColor& background,
                               const QColor& foreground) {
    QPalette result(base);
    result.setColor(QPalette::Window, background);
    result.setColor(QPalette::Button, background);
    result.setColor(QPalette::Highlight, background);
    result.setColor(QPalette::WindowText, foreground);
    result.setColor(QPalette::ButtonText, foreground);
    return result;
}

int countPixels(const QImage& image, bool green) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = QColor::fromRgba(image.pixel(x, y));
            if (c.alpha() < 200) continue;
            if (green ? c.green() > 180 && c.red() < 40 && c.blue() < 180
                      : c.red() > 180 && c.green() > 180 && c.blue() > 180)
                ++count;
        }
    }
    return count;
}

int darkDetailsNextToGreen(const QImage& image) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor detail = QColor::fromRgba(image.pixel(x, y));
            // Exclude transparent pixels and the #1e1e1e background fill.
            if (detail.alpha() < 200 || detail.red() >= 20 ||
                detail.green() >= 20 || detail.blue() >= 20)
                continue;
            bool nextToGreen = false;
            for (int dy = -3; dy <= 3 && !nextToGreen; ++dy) {
                for (int dx = -3; dx <= 3; ++dx) {
                    const int px = x + dx;
                    const int py = y + dy;
                    if (px < 0 || py < 0 || px >= image.width() || py >= image.height())
                        continue;
                    const QColor neighbor = QColor::fromRgba(image.pixel(px, py));
                    if (neighbor.alpha() >= 200 && neighbor.red() < 40 &&
                        neighbor.green() > 180 && neighbor.blue() < 180) {
                        nextToGreen = true;
                        break;
                    }
                }
            }
            if (nextToGreen) ++count;
        }
    }
    return count;
}
}

class DarkIconTests : public QObject {
    Q_OBJECT
    QPalette originalPalette;

private slots:
    void init() { originalPalette = QApplication::palette(); }
    void cleanup() { QApplication::setPalette(originalPalette); }

    void lightModePreservesOriginalArtwork() {
        QApplication::setPalette(paletteWithBackground(originalPalette, Qt::white, Qt::black));
        const QIcon actual = LC_Icon::fromSvg(":/icons/line_2p.svg");
        const QIcon original(":/icons/line_2p.svg");
        const QImage result = actual.pixmap(96, 96).toImage();
        QVERIFY(!result.isNull());
        QCOMPARE(result, original.pixmap(96, 96).toImage());
    }

    void standardFusionPalettePreservesLightArtwork() {
        QScopedPointer<QStyle> style(QStyleFactory::create("Fusion"));
        QVERIFY(!style.isNull());
        QApplication::setPalette(style->standardPalette());
        const QStringList names = QDir(":/icons").entryList({"*.svg"}, QDir::Files);
        QVERIFY(names.size() > 200);
        for (const QString& name : names) {
            const QString path = ":/icons/" + name;
            const QIcon native(path);
            const QIcon icon = LC_Icon::fromSvg(path);
            const QImage actual = icon.pixmap(24, 24).toImage();
            QVERIFY2(!actual.isNull(), qPrintable(path));
            QVERIFY2(actual == native.pixmap(24, 24).toImage(), qPrintable(path));
        }
        const QString path = ":/icons/circle_by_arc.svg";
        const QIcon native(path);
        const QIcon icon = LC_Icon::fromSvg(path);
        for (QIcon::Mode mode : {QIcon::Normal, QIcon::Disabled, QIcon::Active, QIcon::Selected})
            for (QIcon::State state : {QIcon::On, QIcon::Off})
                QCOMPARE(icon.pixmap(48, 48, mode, state).toImage(),
                         native.pixmap(48, 48, mode, state).toImage());
    }

    void existingIconTracksPaletteAndPreservesAccent() {
        const QPalette light = paletteWithBackground(originalPalette, Qt::white, Qt::black);
        const QPalette dark = paletteWithBackground(originalPalette, Qt::black, Qt::white);
        QApplication::setPalette(light);
        const QIcon icon = LC_Icon::fromSvg(":/icons/line_2p.svg");
        const QImage before = icon.pixmap(96, 96).toImage();
        QVERIFY(!before.isNull());
        QVERIFY(countPixels(before, true) > 0);

        QApplication::setPalette(dark);
        const QImage after = icon.pixmap(96, 96).toImage();
        QVERIFY(!after.isNull());
        QVERIFY(after != before);
        QVERIFY2(countPixels(after, false) > 0, "The dark icon must have a light outline");
        QVERIFY2(countPixels(after, true) > 0, "The green endpoint accent must be retained");

        QApplication::setPalette(light);
        QCOMPARE(icon.pixmap(96, 96).toImage(), before);
    }

    void darkIconsRetainLegibleDetailsOnGreen() {
        QApplication::setPalette(paletteWithBackground(originalPalette, Qt::black, Qt::white));
        for (const QString& name : {QString("polygonal_area"), QString("explode"),
                                    QString("close"), QString("close_all")}) {
            const QString path = ":/icons/" + name + ".svg";
            const QImage image = LC_Icon::fromSvg(path).pixmap(96, 96).toImage();
            QVERIFY2(!image.isNull(), qPrintable(path));
            QVERIFY2(darkDetailsNextToGreen(image) > 5, qPrintable(path));
            // The outer light portions remain legible against the dark UI.
            QVERIFY2(countPixels(image, false) > 5, qPrintable(path));
        }
    }

    void sizeAndDisabledModeRemainRenderable() {
        QPalette dark = paletteWithBackground(originalPalette, Qt::black, Qt::white);
        dark.setColor(QPalette::Highlight, Qt::black);
        QApplication::setPalette(dark);
        const QIcon icon = LC_Icon::fromSvg(":/icons/line_2p.svg");
        for (int size : {24, 48}) {
            QVERIFY(!icon.pixmap(size, size, QIcon::Normal).isNull());
            QVERIFY(!icon.pixmap(size, size, QIcon::Disabled).isNull());
        }
        const QIcon native(":/icons/dark/line_2p.svg");
        for (QIcon::Mode mode : {QIcon::Normal, QIcon::Disabled, QIcon::Active, QIcon::Selected}) {
            for (QIcon::State state : {QIcon::On, QIcon::Off}) {
                const QSize requested(48, 24);
                QCOMPARE(icon.pixmap(requested, mode, state).toImage(),
                         native.pixmap(requested, mode, state).toImage());
            }
        }
    }

    void toolButtonRepaintsExistingAction() {
        const QPalette light = paletteWithBackground(originalPalette, Qt::white, Qt::black);
        const QPalette dark = paletteWithBackground(originalPalette, Qt::black, Qt::white);
        QApplication::setPalette(light);
        PaintCountingToolButton button;
        QAction action(&button);
        action.setIcon(LC_Icon::fromSvg(":/icons/line_2p.svg"));
        button.setDefaultAction(&action);
        button.setIconSize(QSize(48, 48));
        button.resize(64, 64);
        button.setStyleSheet("QToolButton { border: 0; background: #101010; }");
        button.show();
        QApplication::processEvents();
        const QImage before = button.grab().toImage();
        const int paintCount = button.paintCount;

        QApplication::setPalette(dark);
        QTRY_VERIFY(button.paintCount > paintCount);
        const QImage after = button.grab().toImage();
        QVERIFY(after != before);
        QVERIFY2(countPixels(after, false) > 0, "The action's light outline must be painted");
        QVERIFY2(countPixels(after, true) > 0, "The action's green accent must be painted");
    }

    void splitPaletteKeepsSharedActionVisible() {
        const QIcon icon = LC_Icon::fromSvg(":/icons/line_2p.svg");
        for (bool darkWindow : {false, true}) {
            QPalette palette = paletteWithBackground(originalPalette,
                darkWindow ? Qt::black : Qt::white, darkWindow ? Qt::white : Qt::black);
            palette.setColor(QPalette::Button, darkWindow ? Qt::white : Qt::black);
            palette.setColor(QPalette::ButtonText, darkWindow ? Qt::black : Qt::white);
            QApplication::setPalette(palette);
            const QIcon native(darkWindow ? ":/icons/dark/line_2p.svg" : ":/icons/line_2p.svg");
            for (QIcon::Mode mode : {QIcon::Normal, QIcon::Disabled, QIcon::Active, QIcon::Selected}) {
                const QImage original = native.pixmap(48, 48, mode).toImage().convertToFormat(QImage::Format_ARGB32);
                const QImage outlined = icon.pixmap(48, 48, mode).toImage().convertToFormat(QImage::Format_ARGB32);
                QCOMPARE(outlined.size(), original.size());
                int haloPixels = 0;
                for (int y = 0; y < outlined.height(); ++y) {
                    for (int x = 0; x < outlined.width(); ++x) {
                        const QColor c = QColor::fromRgba(outlined.pixel(x, y));
                        if (!qAlpha(original.pixel(x, y)) && c.alpha() &&
                            (darkWindow ? c.red() < 10 : c.red() > 245))
                            ++haloPixels;
                    }
                }
                QVERIFY2(haloPixels > 0, "A shared action needs an outline for the opposite background");
            }

            // QIcon::paint is a separate engine entry point from QIcon::pixmap.
            QImage painted(48, 48, QImage::Format_ARGB32);
            painted.fill(Qt::transparent);
            QPainter painter(&painted);
            icon.paint(&painter, painted.rect());
            painter.end();
            QVERIFY(countPixels(painted, true) > 0);
            QVERIFY(countPixels(painted, false) > 0);
            QVERIFY(darkDetailsNextToGreen(painted) > 0);

            QScopedPointer<QStyle> style(QStyleFactory::create("Fusion"));
            QVERIFY(!style.isNull());
            QToolButton button;
            QAction action(&button);
            action.setText("Line");
            action.setIcon(icon);
            button.setStyle(style.data());
            button.setDefaultAction(&action);
            button.setIconSize(QSize(24, 24));
            button.resize(48, 48);
            QMenu menu;
            menu.setStyle(style.data());
            menu.addAction(&action);
            button.show();
            menu.show();
            QApplication::processEvents();
            QVERIFY(countPixels(button.grab().toImage(), true) > 0);
            QVERIFY(countPixels(menu.grab().toImage(), true) > 0);
        }
    }

    void splitPaletteInsetsEdgeTouchingArtwork() {
        QPalette palette = paletteWithBackground(originalPalette, Qt::white, Qt::black);
        palette.setColor(QPalette::Button, Qt::black);
        QApplication::setPalette(palette);
        bool checked = false;
        for (const QString& name : {QString("circle_by_arc"), QString("line_gap"),
                                    QString("line_rel"), QString("slice_divide")}) {
            const QString path = ":/icons/" + name + ".svg";
            const QImage original = QIcon(path).pixmap(24, 24).toImage();
            QVERIFY(!original.isNull());
            bool touchesEdge = false;
            for (int x = 0; x < original.width() && !touchesEdge; ++x)
                touchesEdge = qAlpha(original.pixel(x, 0)) || qAlpha(original.pixel(x, original.height() - 1));
            for (int y = 0; y < original.height() && !touchesEdge; ++y)
                touchesEdge = qAlpha(original.pixel(0, y)) || qAlpha(original.pixel(original.width() - 1, y));
            if (!touchesEdge) continue;
            const QImage outlined = LC_Icon::fromSvg(path).pixmap(24, 24).toImage().convertToFormat(QImage::Format_ARGB32);
            QCOMPARE(outlined.size(), original.size());
            for (int x = 0; x < outlined.width(); ++x) {
                for (int y : {0, outlined.height() - 1}) {
                    const QColor c = QColor::fromRgba(outlined.pixel(x, y));
                    QVERIFY(!c.alpha() || (c.red() > 245 && c.green() > 245 && c.blue() > 245));
                }
            }
            for (int y = 0; y < outlined.height(); ++y) {
                for (int x : {0, outlined.width() - 1}) {
                    const QColor c = QColor::fromRgba(outlined.pixel(x, y));
                    QVERIFY(!c.alpha() || (c.red() > 245 && c.green() > 245 && c.blue() > 245));
                }
            }
            checked = true;
            break;
        }
        QVERIFY2(checked, "The test needs an icon with artwork at the pixmap boundary");
    }

    void selectedIconContrastsWithHighlight() {
        const QIcon icon = LC_Icon::fromSvg(":/icons/line_2p.svg");
        for (bool darkWindow : {false, true}) {
            const QColor background = darkWindow ? Qt::black : Qt::white;
            const QColor foreground = darkWindow ? Qt::white : Qt::black;
            QPalette palette = paletteWithBackground(originalPalette, background, foreground);
            palette.setColor(QPalette::Highlight, background);
            QApplication::setPalette(palette);
            const QIcon native(darkWindow ? ":/icons/dark/line_2p.svg" : ":/icons/line_2p.svg");
            for (QIcon::Mode mode : {QIcon::Normal, QIcon::Disabled, QIcon::Active, QIcon::Selected})
                for (QIcon::State state : {QIcon::On, QIcon::Off})
                    QCOMPARE(icon.pixmap(48, 48, mode, state).toImage(),
                             native.pixmap(48, 48, mode, state).toImage());

            // Any palette group may draw this shared action over a highlight.
            for (QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
                palette.setColor(QPalette::Highlight, background);
                palette.setColor(group, QPalette::Highlight, foreground);
                QApplication::setPalette(palette);
                for (QIcon::Mode mode : {QIcon::Normal, QIcon::Disabled, QIcon::Active, QIcon::Selected}) {
                  for (QIcon::State state : {QIcon::On, QIcon::Off}) {
                    const QImage original = native.pixmap(48, 48, mode, state)
                                                .toImage().convertToFormat(QImage::Format_ARGB32);
                    const QImage outlined = icon.pixmap(48, 48, mode, state)
                                                .toImage().convertToFormat(QImage::Format_ARGB32);
                    QCOMPARE(outlined.size(), original.size());
                    int haloPixels = 0;
                    for (int y = 0; y < outlined.height(); ++y) {
                        for (int x = 0; x < outlined.width(); ++x) {
                            const QColor c = QColor::fromRgba(outlined.pixel(x, y));
                            if (!qAlpha(original.pixel(x, y)) && c.alpha() &&
                                (darkWindow ? c.red() < 10 : c.red() > 245))
                                ++haloPixels;
                        }
                    }
                    QVERIFY2(haloPixels > 0, "Selected artwork needs contrast against its highlight");
                  }
                }
                QImage painted(48, 48, QImage::Format_ARGB32);
                painted.fill(Qt::transparent);
                QPainter painter(&painted);
                icon.paint(&painter, painted.rect(), Qt::AlignCenter, QIcon::Selected);
                painter.end();
                QImage originalPainted(48, 48, QImage::Format_ARGB32);
                originalPainted.fill(Qt::transparent);
                QPainter originalPainter(&originalPainted);
                native.paint(&originalPainter, originalPainted.rect(), Qt::AlignCenter, QIcon::Selected);
                originalPainter.end();
                int paintedHalo = 0;
                for (int y = 0; y < painted.height(); ++y) {
                    for (int x = 0; x < painted.width(); ++x) {
                        const QColor c = QColor::fromRgba(painted.pixel(x, y));
                        if (!qAlpha(originalPainted.pixel(x, y)) && c.alpha() &&
                            (darkWindow ? c.red() < 10 : c.red() > 245))
                            ++paintedHalo;
                    }
                }
                QVERIFY2(paintedHalo > 0, "Direct selected icon painting needs the same outline");
            }
        }
    }

    void hoveredMenuIconContrastsWithHighlight() {
      for (const QString& styleName : {QString("Fusion"), QString("macintosh")}) {
        QScopedPointer<QStyle> style(QStyleFactory::create(styleName));
        if (style.isNull()) {
            QVERIFY2(styleName != "Fusion", "Fusion style is required for this test");
            continue;
        }
        for (bool darkWindow : {false, true}) {
            const QColor background = darkWindow ? Qt::black : Qt::white;
            const QColor foreground = darkWindow ? Qt::white : Qt::black;
            QPalette palette = paletteWithBackground(originalPalette, background, foreground);
            palette.setColor(QPalette::Base, background);
            palette.setColor(QPalette::Highlight, foreground);
            palette.setColor(QPalette::HighlightedText, background);
            QApplication::setPalette(palette);

            QMenu menu;
            menu.setStyle(style.data());
            QAction action("Line", &menu);
            const QString path = ":/icons/line_2p.svg";
            action.setIcon(LC_Icon::fromSvg(path));
            menu.addAction(&action);
            menu.show();
            menu.setActiveAction(&action);
            QApplication::processEvents();
            QCOMPARE(menu.activeAction(), &action);
            const QImage outlined = menu.grab().toImage();

            action.setIcon(QIcon(darkWindow ? ":/icons/dark/line_2p.svg" : path));
            QApplication::processEvents();
            const QImage original = menu.grab().toImage();
            QVERIFY(!outlined.isNull());
            QCOMPARE(outlined.size(), original.size());
            QVERIFY2(outlined != original, "Hovered menu artwork needs contrast with the highlight");
        }
      }
    }

    void highDpiPixmapUsesWindowScale() {
        QApplication::setPalette(paletteWithBackground(originalPalette, Qt::black, Qt::white));
        QWindow window;
        window.create();
        const QIcon icon = LC_Icon::fromSvg(":/icons/line_2p.svg");
        const QPixmap pixmap = icon.pixmap(&window, QSize(24, 24));
        QVERIFY(!pixmap.isNull());
        QCOMPARE(pixmap.devicePixelRatio(), window.devicePixelRatio());
        QCOMPARE(pixmap.size(), QSize(qRound(24 * window.devicePixelRatio()),
                                     qRound(24 * window.devicePixelRatio())));
        const QPixmap native = QIcon(":/icons/dark/line_2p.svg").pixmap(&window, QSize(24, 24));
        QCOMPARE(pixmap.toImage(), native.toImage());
    }

    void darkResourcesRenderForAllBuiltInSvgIcons() {
        QApplication::setPalette(paletteWithBackground(originalPalette, Qt::black, Qt::white));
        const QStringList names = QDir(":/icons").entryList({"*.svg"}, QDir::Files);
        QVERIFY(names.size() > 200);
        for (const QString& name : names) {
            const QString lightPath = ":/icons/" + name;
            const QString darkPath = ":/icons/dark/" + name;
            QVERIFY2(QFile::exists(darkPath), qPrintable(darkPath));
            const QImage expected = QIcon(darkPath).pixmap(48, 48).toImage();
            const QImage actual = LC_Icon::fromSvg(lightPath).pixmap(48, 48).toImage();
            QVERIFY2(!expected.isNull(), qPrintable(darkPath));
            QVERIFY2(actual == expected, qPrintable(lightPath));
        }
    }

    void pngResourcesFollowPaletteWithoutChangingAlpha() {
        const QPalette light = paletteWithBackground(originalPalette, Qt::white, Qt::black);
        const QPalette dark = paletteWithBackground(originalPalette, Qt::black, Qt::white);
        for (const QString& path : {QString(":/extui/restrictnothing.png"),
                                    QString(":/extui/selectsingle.png"),
                                    QString(":/ui/lockedlayer.png"),
                                    QString(":/actions/configure.png"),
                                    QString(":/main/editclear.png")}) {
            const int separator = path.lastIndexOf('/');
            const QString darkPath = path.left(separator + 1) + "dark/" + path.mid(separator + 1);
            QVERIFY2(QFile::exists(darkPath), qPrintable(darkPath));
            QApplication::setPalette(light);
            const QIcon icon = LC_Icon::fromResource(path);
            const QImage before = icon.pixmap(48, 48).toImage();
            QVERIFY2(!before.isNull(), qPrintable(path));
            QCOMPARE(before, QIcon(path).pixmap(48, 48).toImage());

            QApplication::setPalette(dark);
            const QImage after = icon.pixmap(48, 48).toImage();
            QVERIFY2(!after.isNull(), qPrintable(darkPath));
            QCOMPARE(after, QIcon(darkPath).pixmap(48, 48).toImage());
            QVERIFY2(after != before, qPrintable(path));
            QCOMPARE(after.size(), before.size());
            for (int y = 0; y < after.height(); ++y)
                for (int x = 0; x < after.width(); ++x)
                    QCOMPARE(qAlpha(after.pixel(x, y)), qAlpha(before.pixel(x, y)));
        }
    }

    void missingIconsRemainEmpty() {
        const QIcon icon = LC_Icon::fromSvg(":/icons/does-not-exist.svg");
        QVERIFY(icon.pixmap(24, 24).isNull());
    }

    void missingDarkVariantFallsBackToOriginal() {
        QApplication::setPalette(paletteWithBackground(originalPalette, Qt::black, Qt::white));
        const QString path = ":/extui/align_bc.png";
        QVERIFY(QFile::exists(path));
        QVERIFY(!QFile::exists(":/extui/dark/align_bc.png"));
        const QImage original = QIcon(path).pixmap(24, 24).toImage();
        QVERIFY(!original.isNull());
        QCOMPARE(LC_Icon::fromResource(path).pixmap(24, 24).toImage(), original);
    }
};

int main(int argc, char** argv) {
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication application(argc, argv);
    DarkIconTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "dark_icon_tests.moc"

/*
 * Palette-aware built-in icons.
 *
 * This file is part of LibreCAD and is licensed under the GNU General Public
 * License, version 2 or (at your option) any later version.
 */
#include "lc_icon.h"

#include <QApplication>
#include <QFile>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <cmath>

namespace {
class PaletteIconEngine : public QIconEngine {
public:
    PaletteIconEngine(const QIcon &lightIcon, const QIcon &darkIcon)
        : light(lightIcon), dark(darkIcon) {}

    QIconEngine *clone() const override { return new PaletteIconEngine(light, dark); }

    QSize actualSize(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        return pixmap(size, mode, state).size();
    }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        if (!needsOutline()) {
            icon().paint(painter, rect, Qt::AlignCenter, mode, state);
            return;
        }
        qreal dpr = 1;
        if (painter->device()) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
            dpr = painter->device()->devicePixelRatioF();
#else
            dpr = painter->device()->devicePixelRatio();
#endif
        }
        const QSize pixels(qRound(rect.width() * dpr), qRound(rect.height() * dpr));
        const QPixmap image = pixmap(pixels, mode, state);
        if (!image.isNull()) {
            QSize size(qRound(image.width() / dpr), qRound(image.height() / dpr));
            if (size.width() > rect.width() || size.height() > rect.height())
                size.scale(rect.size(), Qt::KeepAspectRatio);
            QRect target(QPoint(0, 0), size);
            target.moveCenter(rect.center());
            painter->drawPixmap(target, image);
        }
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        if (size.isEmpty())
            return QPixmap();
        // QIcon passes physical pixels to its engine. A nested QIcon::pixmap
        // request is in logical pixels and applies the application DPR again,
        // so undo that scale before forwarding. This matters for non-square
        // rasters near their native size as well as for scalable SVG artwork.
        qreal scale = 1;
#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
        if (QCoreApplication::testAttribute(Qt::AA_UseHighDpiPixmaps))
            scale = qApp->devicePixelRatio();
#endif
        const QSize logical(qMax(1, qRound(size.width() / scale)),
                            qMax(1, qRound(size.height() / scale)));
        QPixmap result = icon().pixmap(logical, mode, state);
        result.setDevicePixelRatio(1);
        if (result.width() > size.width() || result.height() > size.height())
            result = result.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (needsOutline() && !result.isNull())
            result = outlined(result, qMax(1, qRound(scale)), mode);
        return result;
    }

private:
    static bool needsOutline() {
        const QPalette palette = QApplication::palette();
        const bool darkWindow = palette.color(QPalette::Window).lightness() < 128;
        // The two authored variants use black and #e6e6e6 as their primary
        // outlines. A shared action can be drawn against any of these roles,
        // in any icon mode and palette group, without the engine knowing which
        // widget requested it. Add a halo only if that outline lacks contrast.
        const qreal foreground = darkWindow ? luminance(QColor(230, 230, 230)) : 0;
        for (QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            for (QPalette::ColorRole role : {QPalette::Window, QPalette::Button, QPalette::Highlight}) {
                const qreal background = luminance(palette.color(group, role));
                const qreal contrast = (qMax(foreground, background) + 0.05) /
                                       (qMin(foreground, background) + 0.05);
                if (contrast < 3.0)
                    return true;
            }
        }
        return false;
    }

    static qreal luminance(const QColor &color) {
        const auto linear = [](qreal channel) {
            return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
               0.0722 * linear(color.blueF());
    }

    static QPixmap outlined(const QPixmap &pixmap, int radius, QIcon::Mode mode) {
        QImage source = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
        // Keep space for the outline if the original touches the edge.
        bool touchesEdge = false;
        for (int x = 0; x < source.width() && !touchesEdge; ++x)
            touchesEdge = qAlpha(source.pixel(x, 0)) || qAlpha(source.pixel(x, source.height() - 1));
        for (int y = 0; y < source.height() && !touchesEdge; ++y)
            touchesEdge = qAlpha(source.pixel(0, y)) || qAlpha(source.pixel(source.width() - 1, y));
        if (touchesEdge && source.width() > 2 * radius && source.height() > 2 * radius) {
            const QImage smaller = source.scaled(source.width() - 2 * radius, source.height() - 2 * radius,
                                                  Qt::KeepAspectRatio, Qt::SmoothTransformation);
            source.fill(Qt::transparent);
            QPainter painter(&source);
            painter.drawImage((source.width() - smaller.width()) / 2,
                              (source.height() - smaller.height()) / 2, smaller);
        }

        QImage outline(source.size(), QImage::Format_ARGB32);
        outline.fill(Qt::transparent);
        const int color = QApplication::palette().color(QPalette::Window).lightness() < 128 ? 0 : 255;
        for (int y = 0; y < source.height(); ++y) {
            for (int x = 0; x < source.width(); ++x) {
                int alpha = 0;
                for (int yy = qMax(0, y - radius); yy <= qMin(source.height() - 1, y + radius); ++yy)
                    for (int xx = qMax(0, x - radius); xx <= qMin(source.width() - 1, x + radius); ++xx)
                        alpha = qMax(alpha, qAlpha(source.pixel(xx, yy)));
                if (mode == QIcon::Disabled)
                    alpha = qRound(alpha * 0.45);
                outline.setPixel(x, y, qRgba(color, color, color, alpha));
            }
        }
        QPainter painter(&outline);
        painter.drawImage(0, 0, source);
        painter.end();
        return QPixmap::fromImage(outline);
    }

    const QIcon &icon() const {
        // Resolve on every render: the saved application style is applied
        // after the toolbar actions have already been constructed.
        return QApplication::palette().color(QPalette::Window).lightness() < 128 ? dark : light;
    }

    QIcon light;
    QIcon dark;
};
}

QIcon LC_Icon::fromResource(const QString &path) {
    const int separator = path.lastIndexOf(QLatin1Char('/'));
    if (!path.startsWith(QLatin1String(":/")) || separator < 2)
        return QIcon(path);

    const QString darkPath = path.left(separator + 1) + QStringLiteral("dark/") + path.mid(separator + 1);
    // Never lose an icon if a variant is absent or a caller passes a path
    // outside the icon resource collection.
    if (!QFile::exists(darkPath))
        return QIcon(path);
    return QIcon(new PaletteIconEngine(QIcon(path), QIcon(darkPath)));
}

QIcon LC_Icon::fromSvg(const QString &path) {
    return fromResource(path);
}

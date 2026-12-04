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
#include <QPainter>
#include <QPalette>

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
        icon().paint(painter, rect, Qt::AlignCenter, mode, state);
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
        return result;
    }

private:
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

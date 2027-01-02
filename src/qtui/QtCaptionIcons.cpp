#include "qtui/QtCaptionIcons.h"

#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QSvgRenderer>

namespace qt_caption
{
namespace
{
// Lucide (MIT) 24-grid stroke paths, same set family as AtomDataAssistant.
QString lucidePaths(CaptionGlyph glyph)
{
    switch (glyph) {
    case CaptionGlyph::Minimize:
        return QStringLiteral("<path d=\"M5 12h14\"/>");
    case CaptionGlyph::Maximize:
        return QStringLiteral("<rect width=\"14\" height=\"14\" x=\"5\" y=\"5\" rx=\"2\"/>");
    case CaptionGlyph::Restore:
        return QStringLiteral(
            "<rect width=\"13\" height=\"13\" x=\"9\" y=\"9\" rx=\"2\"/>"
            "<path d=\"M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1\"/>");
    case CaptionGlyph::Close:
        return QStringLiteral("<path d=\"M18 6 6 18\"/><path d=\"m6 6 12 12\"/>");
    case CaptionGlyph::Plus:
        return QStringLiteral("<path d=\"M5 12h14\"/><path d=\"M12 5v14\"/>");
    case CaptionGlyph::Info:
        return QStringLiteral(
            "<circle cx=\"12\" cy=\"12\" r=\"10\"/><path d=\"M12 16v-4\"/><path d=\"M12 8h.01\"/>");
    case CaptionGlyph::Settings:
        return QStringLiteral(
            "<path d=\"M12.22 2h-.44a2 2 0 0 0-2 2v.18a2 2 0 0 1-1 1.73l-.43.25a2 2 0 0 1-2 0"
            "l-.15-.08a2 2 0 0 0-2.73.73l-.22.38a2 2 0 0 0 .73 2.73l.15.1a2 2 0 0 1 1 1.72v.51"
            "a2 2 0 0 1-1 1.74l-.15.09a2 2 0 0 0-.73 2.73l.22.38a2 2 0 0 0 2.73.73l.15-.08a2 2 0 0 1 2 0"
            "l.43.25a2 2 0 0 1 1 1.73V20a2 2 0 0 0 2 2h.44a2 2 0 0 0 2-2v-.18a2 2 0 0 1 1-1.73l.43-.25"
            "a2 2 0 0 1 2 0l.15.08a2 2 0 0 0 2.73-.73l.22-.39a2 2 0 0 0-.73-2.73l-.15-.08a2 2 0 0 1-1-1.74"
            "v-.5a2 2 0 0 1 1-1.74l.15-.09a2 2 0 0 0 .73-2.73l-.22-.38a2 2 0 0 0-2.73-.73l-.15.08"
            "a2 2 0 0 1-2 0l-.43-.25a2 2 0 0 1-1-1.73V4a2 2 0 0 0-2-2z\"/>"
            "<circle cx=\"12\" cy=\"12\" r=\"3\"/>");
    case CaptionGlyph::Logo:
        break;
    }
    return QString();
}

} // namespace

QIcon captionIcon(CaptionGlyph glyph, const QColor &stroke, int logical)
{
    // Lucide glyphs render via QSvgRenderer; the bear Logo stays hand-drawn
    // below (brand mark, not an open-source icon).
    if (glyph != CaptionGlyph::Logo) {
        const QString svg = QStringLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" "
            "stroke=\"%1\" stroke-width=\"2.25\" stroke-linecap=\"round\" "
            "stroke-linejoin=\"round\">%2</svg>")
            .arg(stroke.name(), lucidePaths(glyph));
        QSvgRenderer renderer(svg.toUtf8());
        QPixmap pixmap(logical * 2, logical * 2);
        pixmap.setDevicePixelRatio(2.0);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        // Explicit logical bounds: the bounds-less overload renders into the
        // physical viewport, stacking the DPR transform (AtomDataAssistant
        // Theme.h lesson) - 2x-oversized glyph clipped to a corner fragment.
        renderer.render(&painter, QRectF(0, 0, logical, logical));
        painter.end();
        return QIcon(pixmap);
    }

    const qreal k = logical / 24.0;
    const auto P = [k](qreal x, qreal y) { return QPointF(x * k, y * k); };

    QPixmap pixmap(logical * 2, logical * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(stroke);
    pen.setWidthF(1.5);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    switch (glyph) {
    case CaptionGlyph::Logo: {
        // Bear mark (the app logo), geometry sampled from logo.png: ears
        // drawn behind the head, eyes and muzzle punched through the head
        // with odd-even fill so any button background shows.
        QPainterPath ears;
        ears.addEllipse(QRectF(P(2.0, 0.8), P(9.7, 8.5)).normalized());
        ears.addEllipse(QRectF(P(14.3, 0.8), P(22.0, 8.5)).normalized());
        painter.setPen(Qt::NoPen);
        painter.setBrush(stroke);
        painter.drawPath(ears);
        QPainterPath head;
        head.addEllipse(QRectF(P(2.0, 4.2), P(22.0, 22.2)).normalized());
        head.addEllipse(QRectF(P(7.8, 12.9), P(10.2, 14.9)).normalized());
        head.addEllipse(QRectF(P(13.8, 12.9), P(16.2, 14.9)).normalized());
        head.addEllipse(QRectF(P(9.25, 14.75), P(14.75, 16.75)).normalized());
        head.setFillRule(Qt::OddEvenFill);
        painter.drawPath(head);
        painter.setPen(pen);
        break;
    }
    }
    painter.end();
    return QIcon(pixmap);
}

// Title-bar icon ink follows the active theme palette (dark theme needs a
// light ink on the dark title bar).
QColor captionInk()
{
    return QApplication::palette().color(QPalette::WindowText);
}
} // namespace qt_caption

#pragma once

#include <QColor>
#include <QIcon>

// Title-bar caption icons (Lucide glyphs + the hand-drawn bear logo),
// extracted from QtMainWindow.cpp (issue #34 item 11). Pure rendering:
// no window state, so this file can be compiled and checked on its own.
namespace qt_caption
{
// Caption glyphs on the Lucide 24-grid, drawn at 16 logical px / 2x dpr.
// QStyle::standardIcon title-bar icons mix unrelated visual styles; these
// match the AtomDataAssistant caption set (same stroke geometry).
enum class CaptionGlyph
{
    Minimize,
    Maximize,
    Restore,
    Close,
    Logo,
    Plus,
    Info,
    Settings,
};

QIcon captionIcon(CaptionGlyph glyph, const QColor &stroke, int logical = 16);

// Title-bar icon ink follows the active theme palette (dark theme needs a
// light ink on the dark title bar).
QColor captionInk();
}

#pragma once

#include "core/Theme.hpp"
#include <QColor>
#include <QString>

namespace lightwm {

struct WallpaperSeed {
    bool valid = false;
    bool isDark = true;
    double avgLightness = 0.25;
    QColor accent;
    QColor secondaryAccent;
    QColor surfaceTint;
};

// Extracts perceptual lightness and dominant chromatic accent/surface seeds from an image.
// Results are cached in memory and on disk by canonical path, mtime, and file size.
WallpaperSeed extractWallpaperSeed(const QString& wallpaperPath);

// Builds a full high-contrast LightWM ThemePalette from the given wallpaper and tone ("auto"|"dark"|"light").
ThemePalette paletteFromWallpaper(const QString& wallpaperPath, const QString& adaptiveTone);

// Maps an arbitrary accent color to the closest org.gnome.desktop.interface accent-color enum name.
QString nearestGnomeAccentName(const QColor& c);

} // namespace lightwm

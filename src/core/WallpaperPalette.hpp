#pragma once

#include "core/Theme.hpp"
#include <QColor>
#include <QString>

namespace lightwm {

struct WallpaperSeed {
    bool valid = false;
    bool isDark = true;
    double avgLightness = 0.25;
    double accentX = 0.5;
    double accentY = 0.5;
    QColor accent;
    QColor secondaryAccent;
    QColor surfaceTint;
};

// Extracts perceptual lightness and dominant chromatic accent/surface seeds from an image.
// Results are cached in memory and on disk by canonical path, mtime, and file size.
WallpaperSeed extractWallpaperSeed(const QString& wallpaperPath);

// Samples colors around a normalized (0..1, 0..1) point on the wallpaper while keeping
// overall image lightness for auto dark/light classification.
WallpaperSeed sampleWallpaperPoint(const QString& wallpaperPath, double normX, double normY);

// Builds a full high-contrast LightWM ThemePalette from the given wallpaper, tone, and optional sample point.
ThemePalette paletteFromWallpaper(
    const QString& wallpaperPath,
    const QString& adaptiveTone,
    bool customSample = false,
    double sampleX = 0.5,
    double sampleY = 0.5,
    const QString& m3Variant = QStringLiteral("expressive"));

// Maps an arbitrary accent color to the closest org.gnome.desktop.interface accent-color enum name.
QString nearestGnomeAccentName(const QColor& c);

} // namespace lightwm

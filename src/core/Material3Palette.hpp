#pragma once

#include "core/Theme.hpp"
#include <QColor>
#include <QString>
#include <array>

namespace lightwm {

// Generates a full Material 3 Expressive ThemePalette from primary/secondary seed colors
// using perceptual OKLCh tonal math.
// schemeVariant: "expressive", "tonal_spot", "fidelity", "monochrome"
ThemePalette generateMaterial3Palette(
    const QColor& primarySeed,
    const QColor& secondarySeed,
    bool isDark,
    const QString& schemeVariant = QStringLiteral("expressive"),
    const QString& id = QStringLiteral("adaptive"),
    const QString& displayName = QStringLiteral("Adaptive (Material 3)"));

// Populates any missing M3 tonal fields on a static ThemePalette (e.g. pine / cream).
void populateM3TokensFromBase(ThemePalette& palette);

// Returns true if ~/.cache/wal/colors.json exists and is readable.
bool pywalCacheAvailable();

// Loads ~/.cache/wal/colors.json and builds a full Material 3 ThemePalette from it.
// If loading fails, returns an invalid palette (id.isEmpty()).
ThemePalette loadPywalPalette(
    const QString& adaptiveTone = QStringLiteral("auto"),
    const QString& schemeVariant = QStringLiteral("expressive"));

// Exports the active ThemePalette to ~/.cache/wal/{colors.json,colors.sh,colors.css,sequences}
// and optionally writes live OSC escape sequences to active user PTYs.
void exportPywalFiles(const ThemePalette& palette, bool updateLiveTerminals = true);

// Renders user templates from ~/.config/lightwm/templates/ into ~/.cache/lightwm/templates/
// using {{primary.hex}}, {{surface_container.hex}}, {{color0.hex}}..{{color15.hex}}, etc.
void renderUserColorTemplates(const ThemePalette& palette);

} // namespace lightwm

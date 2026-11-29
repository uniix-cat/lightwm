#include "core/Material3Palette.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <unistd.h>

namespace lightwm {

namespace {

constexpr double kPi = 3.14159265358979323846;

double srgbToLinear(double c) {
    return (c <= 0.04045) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

double linearToSrgb(double c) {
    c = std::clamp(c, 0.0, 1.0);
    return (c <= 0.0031308) ? (12.92 * c) : (1.055 * std::pow(c, 1.0 / 2.4) - 0.055);
}

struct Oklab {
    double L = 0.0;
    double a = 0.0;
    double b = 0.0;
};

struct Oklch {
    double L = 0.0;
    double C = 0.0;
    double hDeg = 0.0;
};

Oklab srgbToOklab(const QColor& col) {
    const double r = srgbToLinear(col.redF());
    const double g = srgbToLinear(col.greenF());
    const double b = srgbToLinear(col.blueF());

    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);

    return Oklab{
        .L = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
        .a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
        .b = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s,
    };
}

bool oklabInSrgbGamut(const Oklab& lab, double& outR, double& outG, double& outB) {
    const double l_ = lab.L + 0.3963377774 * lab.a + 0.2158037573 * lab.b;
    const double m_ = lab.L - 0.1055613458 * lab.a - 0.0638541728 * lab.b;
    const double s_ = lab.L - 0.0894841775 * lab.a - 1.2914855480 * lab.b;

    const double l = l_ * l_ * l_;
    const double m = m_ * m_ * m_;
    const double s = s_ * s_ * s_;

    outR = +4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
    outG = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
    outB = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;

    return outR >= -1e-4 && outR <= 1.0001 &&
           outG >= -1e-4 && outG <= 1.0001 &&
           outB >= -1e-4 && outB <= 1.0001;
}

Oklch srgbToOklch(const QColor& col) {
    const Oklab lab = srgbToOklab(col);
    const double c = std::hypot(lab.a, lab.b);
    double h = std::atan2(lab.b, lab.a) * 180.0 / kPi;
    if (h < 0.0) h += 360.0;
    return Oklch{.L = lab.L, .C = c, .hDeg = h};
}

QColor oklchToSrgb(double L, double C, double hDeg) {
    L = std::clamp(L, 0.0, 1.0);
    C = std::max(0.0, C);
    const double rad = hDeg * kPi / 180.0;
    const double cosH = std::cos(rad);
    const double sinH = std::sin(rad);

    double r = 0.0, g = 0.0, b = 0.0;
    if (!oklabInSrgbGamut(Oklab{L, C * cosH, C * sinH}, r, g, b)) {
        double lo = 0.0;
        double hi = C;
        for (int i = 0; i < 16; ++i) {
            const double mid = 0.5 * (lo + hi);
            double tr = 0.0, tg = 0.0, tb = 0.0;
            if (oklabInSrgbGamut(Oklab{L, mid * cosH, mid * sinH}, tr, tg, tb)) {
                lo = mid;
                r = tr;
                g = tg;
                b = tb;
            } else {
                hi = mid;
            }
        }
        if (lo == 0.0) {
            oklabInSrgbGamut(Oklab{L, 0.0, 0.0}, r, g, b);
        }
    }

    return QColor::fromRgbF(
        linearToSrgb(r),
        linearToSrgb(g),
        linearToSrgb(b));
}

QColor toneColor(double hueDeg, double chroma, double tone0to100) {
    const double L = std::clamp(tone0to100 / 100.0, 0.0, 1.0);
    return oklchToSrgb(L, chroma, hueDeg);
}

double wrapHue(double h) {
    double r = std::fmod(h, 360.0);
    return (r < 0.0) ? (r + 360.0) : r;
}

std::array<QColor, 16> buildTerminalPalette(
    double seedHue,
    double seedChroma,
    bool isDark,
    const QColor& bg,
    const QColor& fg,
    const QColor& surfaceHigh,
    const QColor& muted) {
    // Standard ANSI hues harmonized toward seedHue
    const std::array<double, 6> ansiHues = {
        25.0,   // red
        145.0,  // green
        88.0,   // yellow
        255.0,  // blue
        318.0,  // magenta
        198.0,  // cyan
    };
    const double baseChroma = std::clamp(0.11 + seedChroma * 0.25, 0.10, 0.17);
    auto harmonize = [&](double targetHue, double tone) -> QColor {
        double diff = wrapHue(seedHue - targetHue);
        if (diff > 180.0) diff -= 360.0;
        const double h = wrapHue(targetHue + diff * 0.18);
        return toneColor(h, baseChroma, tone);
    };

    const double normalTone = isDark ? 68.0 : 44.0;
    const double brightTone = isDark ? 78.0 : 36.0;

    std::array<QColor, 16> term;
    term[0] = bg;
    term[1] = harmonize(ansiHues[0], normalTone);
    term[2] = harmonize(ansiHues[1], normalTone);
    term[3] = harmonize(ansiHues[2], normalTone);
    term[4] = harmonize(ansiHues[3], normalTone);
    term[5] = harmonize(ansiHues[4], normalTone);
    term[6] = harmonize(ansiHues[5], normalTone);
    term[7] = fg;
    term[8] = surfaceHigh;
    term[9] = harmonize(ansiHues[0], brightTone);
    term[10] = harmonize(ansiHues[1], brightTone);
    term[11] = harmonize(ansiHues[2], brightTone);
    term[12] = harmonize(ansiHues[3], brightTone);
    term[13] = harmonize(ansiHues[4], brightTone);
    term[14] = harmonize(ansiHues[5], brightTone);
    term[15] = muted;
    return term;
}

QString pywalCacheDir() {
    QString cacheBase = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (cacheBase.isEmpty()) {
        cacheBase = QDir::homePath() + QStringLiteral("/.cache");
    }
    return cacheBase + QStringLiteral("/wal");
}

QString lightwmCacheDir() {
    QString cacheBase = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (cacheBase.isEmpty()) {
        cacheBase = QDir::homePath() + QStringLiteral("/.cache");
    }
    return cacheBase + QStringLiteral("/lightwm");
}

double relativeLuminance(const QColor& c) {
    return 0.2126 * srgbToLinear(c.redF()) +
           0.7152 * srgbToLinear(c.greenF()) +
           0.0722 * srgbToLinear(c.blueF());
}

QString replaceTemplateTokens(QString content, const ThemePalette& p) {
    auto hexNoHash = [](const QColor& c) { return c.name(QColor::HexRgb).mid(1); };
    auto rgbComma = [](const QColor& c) {
        return QStringLiteral("%1,%2,%3").arg(c.red()).arg(c.green()).arg(c.blue());
    };

    struct Token {
        const char* name;
        QColor color;
    };
    const std::array<Token, 24> tokens = {{
        {"background", p.background},
        {"surface", p.surface},
        {"surface_container_lowest", p.surfaceContainerLowest},
        {"surface_container_low", p.surfaceContainerLow},
        {"surface_container", p.surfaceContainer},
        {"surface_container_high", p.surfaceContainerHigh},
        {"surface_container_highest", p.surfaceContainerHighest},
        {"primary", p.accent},
        {"on_primary", p.textOnAccent},
        {"primary_container", p.primaryContainer},
        {"on_primary_container", p.onPrimaryContainer},
        {"secondary", p.secondary},
        {"on_secondary", p.onSecondary},
        {"secondary_container", p.secondaryContainer},
        {"on_secondary_container", p.onSecondaryContainer},
        {"tertiary", p.tertiary},
        {"on_tertiary", p.onTertiary},
        {"tertiary_container", p.tertiaryContainer},
        {"on_tertiary_container", p.onTertiaryContainer},
        {"on_surface", p.textPrimary},
        {"on_surface_variant", p.textSecondary},
        {"outline", p.outline},
        {"outline_variant", p.outlineVariant},
        {"error", p.danger},
    }};

    for (const auto& t : tokens) {
        const QString key = QString::fromLatin1(t.name);
        content.replace(QStringLiteral("{{%1.hex}}").arg(key), t.color.name(QColor::HexRgb));
        content.replace(QStringLiteral("{{%1.hex_stripped}}").arg(key), hexNoHash(t.color));
        content.replace(QStringLiteral("{{%1.rgb}}").arg(key), rgbComma(t.color));
    }

    for (size_t i = 0; i < p.terminalColors.size(); ++i) {
        const QColor& c = p.terminalColors[i];
        const QString key = QStringLiteral("color%1").arg(i);
        content.replace(QStringLiteral("{{%1.hex}}").arg(key), c.name(QColor::HexRgb));
        content.replace(QStringLiteral("{{%1.hex_stripped}}").arg(key), hexNoHash(c));
        content.replace(QStringLiteral("{{%1.rgb}}").arg(key), rgbComma(c));
    }
    return content;
}

} // namespace

ThemePalette generateMaterial3Palette(
    const QColor& primarySeed,
    const QColor& secondarySeed,
    bool isDark,
    const QString& schemeVariant,
    const QString& id,
    const QString& displayName) {
    const Oklch pLch = srgbToOklch(primarySeed.isValid() ? primarySeed : QColor(80, 145, 115));
    const Oklch sLch = srgbToOklch(secondarySeed.isValid() ? secondarySeed : primarySeed);

    const bool isMono = (schemeVariant == QStringLiteral("monochrome"));
    const bool isTonal = (schemeVariant == QStringLiteral("tonal_spot"));
    const bool isFidelity = (schemeVariant == QStringLiteral("fidelity"));

    const double primaryHue = pLch.hDeg;
    double primaryChroma = isMono ? 0.0 : std::clamp(pLch.C, isFidelity ? 0.08 : 0.12, 0.21);
    if (!isMono && schemeVariant == QStringLiteral("expressive")) {
        primaryChroma = std::max(primaryChroma, 0.135);
    }

    const double secondaryHue = isMono ? primaryHue : (sLch.C > 0.04 ? sLch.hDeg : wrapHue(primaryHue + 28.0));
    const double secondaryChroma = isMono ? 0.0 : (isTonal ? 0.055 : 0.075);

    const double tertiaryHue = wrapHue(primaryHue + (schemeVariant == QStringLiteral("expressive") ? 72.0 : 58.0));
    const double tertiaryChroma = isMono ? 0.0 : (isTonal ? 0.08 : 0.115);

    const double neutralChroma = isMono ? 0.0 : (isFidelity ? 0.018 : (isTonal ? 0.010 : 0.016));
    const double neutralVarChroma = isMono ? 0.0 : (neutralChroma * 1.45);

    ThemePalette p;
    p.id = id;
    p.displayName = displayName;
    p.isDark = isDark;

    if (isDark) {
        p.background = toneColor(primaryHue, neutralChroma, 14.0);
        p.surfaceContainerLowest = toneColor(primaryHue, neutralChroma, 10.0);
        p.surfaceContainerLow = toneColor(primaryHue, neutralChroma, 17.0);
        p.surfaceContainer = toneColor(primaryHue, neutralChroma, 20.0);
        p.surfaceContainerHigh = toneColor(primaryHue, neutralChroma, 24.0);
        p.surfaceContainerHighest = toneColor(primaryHue, neutralChroma, 29.0);
        p.surface = p.surfaceContainer;
        p.surfaceElevated = p.surfaceContainerHigh;

        p.textPrimary = toneColor(primaryHue, neutralVarChroma * 0.5, 91.0);
        p.textSecondary = toneColor(primaryHue, neutralVarChroma, 72.0);
        p.outline = toneColor(primaryHue, neutralVarChroma, 52.0);
        p.outlineVariant = toneColor(primaryHue, neutralVarChroma, 31.0);
        p.borderInactive = p.outlineVariant;

        // Expressive vibrant primary for active pills/workspaces, dark contrasting text on top
        p.accent = toneColor(primaryHue, primaryChroma, 78.0);
        p.accentStrong = toneColor(primaryHue, std::min(0.22, primaryChroma * 1.08), 83.0);
        p.textOnAccent = toneColor(primaryHue, primaryChroma * 0.45, 19.0);
        p.borderActive = p.accentStrong;

        p.primaryContainer = toneColor(primaryHue, primaryChroma * 0.78, 32.0);
        p.onPrimaryContainer = toneColor(primaryHue, primaryChroma * 0.45, 92.0);

        p.secondary = toneColor(secondaryHue, secondaryChroma * 1.25, 76.0);
        p.onSecondary = toneColor(secondaryHue, secondaryChroma * 0.5, 20.0);
        p.secondaryContainer = toneColor(secondaryHue, secondaryChroma, 31.0);
        p.onSecondaryContainer = toneColor(secondaryHue, secondaryChroma * 0.5, 90.0);

        p.tertiary = toneColor(tertiaryHue, tertiaryChroma, 78.0);
        p.onTertiary = toneColor(tertiaryHue, tertiaryChroma * 0.5, 20.0);
        p.tertiaryContainer = toneColor(tertiaryHue, tertiaryChroma * 0.75, 32.0);
        p.onTertiaryContainer = toneColor(tertiaryHue, tertiaryChroma * 0.45, 91.0);

        p.danger = toneColor(24.0, 0.16, 72.0);
        p.errorContainer = toneColor(24.0, 0.13, 30.0);
        p.onErrorContainer = toneColor(24.0, 0.08, 92.0);
    } else {
        p.background = toneColor(primaryHue, neutralChroma * 0.85, 97.5);
        p.surfaceContainerLowest = toneColor(primaryHue, neutralChroma * 0.4, 99.5);
        p.surfaceContainerLow = toneColor(primaryHue, neutralChroma * 0.9, 95.0);
        p.surfaceContainer = toneColor(primaryHue, neutralChroma, 92.5);
        p.surfaceContainerHigh = toneColor(primaryHue, neutralChroma * 1.05, 89.5);
        p.surfaceContainerHighest = toneColor(primaryHue, neutralChroma * 1.1, 86.0);
        p.surface = p.surfaceContainer;
        p.surfaceElevated = p.surfaceContainerHigh;

        p.textPrimary = toneColor(primaryHue, neutralVarChroma * 0.6, 16.0);
        p.textSecondary = toneColor(primaryHue, neutralVarChroma, 40.0);
        p.outline = toneColor(primaryHue, neutralVarChroma, 52.0);
        p.outlineVariant = toneColor(primaryHue, neutralVarChroma, 78.0);
        p.borderInactive = p.outlineVariant;

        p.accent = toneColor(primaryHue, primaryChroma, 46.0);
        p.accentStrong = toneColor(primaryHue, std::min(0.22, primaryChroma * 1.08), 40.0);
        p.textOnAccent = toneColor(primaryHue, primaryChroma * 0.25, 98.0);
        p.borderActive = p.accent;

        p.primaryContainer = toneColor(primaryHue, primaryChroma * 0.65, 87.0);
        p.onPrimaryContainer = toneColor(primaryHue, primaryChroma * 0.75, 18.0);

        p.secondary = toneColor(secondaryHue, secondaryChroma * 1.25, 45.0);
        p.onSecondary = toneColor(secondaryHue, secondaryChroma * 0.25, 98.0);
        p.secondaryContainer = toneColor(secondaryHue, secondaryChroma * 0.85, 87.0);
        p.onSecondaryContainer = toneColor(secondaryHue, secondaryChroma * 0.7, 19.0);

        p.tertiary = toneColor(tertiaryHue, tertiaryChroma, 46.0);
        p.onTertiary = toneColor(tertiaryHue, tertiaryChroma * 0.25, 98.0);
        p.tertiaryContainer = toneColor(tertiaryHue, tertiaryChroma * 0.65, 86.0);
        p.onTertiaryContainer = toneColor(tertiaryHue, tertiaryChroma * 0.7, 19.0);

        p.danger = toneColor(24.0, 0.16, 46.0);
        p.errorContainer = toneColor(24.0, 0.09, 89.0);
        p.onErrorContainer = toneColor(24.0, 0.14, 20.0);
    }

    p.terminalColors = buildTerminalPalette(
        primaryHue, primaryChroma, isDark,
        p.background, p.textPrimary, p.surfaceContainerHighest, p.textSecondary);
    return p;
}

void populateM3TokensFromBase(ThemePalette& palette) {
    ThemePalette gen = generateMaterial3Palette(
        palette.accentStrong.isValid() ? palette.accentStrong : palette.accent,
        palette.accent,
        palette.isDark,
        QStringLiteral("tonal_spot"),
        palette.id,
        palette.displayName);

    palette.primaryContainer = gen.primaryContainer;
    palette.onPrimaryContainer = gen.onPrimaryContainer;
    palette.secondary = gen.secondary;
    palette.onSecondary = gen.onSecondary;
    palette.secondaryContainer = gen.secondaryContainer;
    palette.onSecondaryContainer = gen.onSecondaryContainer;
    palette.tertiary = gen.tertiary;
    palette.onTertiary = gen.onTertiary;
    palette.tertiaryContainer = gen.tertiaryContainer;
    palette.onTertiaryContainer = gen.onTertiaryContainer;
    palette.surfaceContainerLowest = palette.isDark ? palette.background.darker(115) : palette.surfaceElevated;
    palette.surfaceContainerLow = palette.background;
    palette.surfaceContainer = palette.surface;
    palette.surfaceContainerHigh = palette.surfaceElevated;
    palette.surfaceContainerHighest = palette.isDark ? palette.surfaceElevated.lighter(115) : palette.surface.darker(106);
    palette.outline = palette.textSecondary;
    palette.outlineVariant = palette.borderInactive;
    palette.errorContainer = gen.errorContainer;
    palette.onErrorContainer = gen.onErrorContainer;
    palette.terminalColors = buildTerminalPalette(
        srgbToOklch(palette.accent).hDeg,
        srgbToOklch(palette.accent).C,
        palette.isDark,
        palette.background,
        palette.textPrimary,
        palette.surfaceContainerHighest,
        palette.textSecondary);
}

bool pywalCacheAvailable() {
    const QFileInfo fi(pywalCacheDir() + QStringLiteral("/colors.json"));
    return fi.exists() && fi.isFile() && fi.isReadable();
}

ThemePalette loadPywalPalette(const QString& adaptiveTone, const QString& schemeVariant) {
    QFile file(pywalCacheDir() + QStringLiteral("/colors.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        return {};
    }
    const QJsonObject root = doc.object();
    const QJsonObject special = root.value(QStringLiteral("special")).toObject();
    const QJsonObject colors = root.value(QStringLiteral("colors")).toObject();

    const QColor walBg(special.value(QStringLiteral("background")).toString());
    const QColor walFg(special.value(QStringLiteral("foreground")).toString());
    if (!walBg.isValid() || colors.isEmpty()) {
        return {};
    }

    bool isDark = relativeLuminance(walBg) < 0.25;
    if (adaptiveTone == QStringLiteral("dark")) {
        isDark = true;
    } else if (adaptiveTone == QStringLiteral("light")) {
        isDark = false;
    }

    std::array<QColor, 16> walAnsi;
    for (int i = 0; i < 16; ++i) {
        const QColor c(colors.value(QStringLiteral("color%1").arg(i)).toString());
        walAnsi[static_cast<size_t>(i)] = c.isValid() ? c : (i == 0 ? walBg : walFg);
    }

    // Pick the most chromatic accent from color1..color6 as primary seed, second-best as secondary
    QColor primarySeed = walAnsi[4];
    QColor secondarySeed = walAnsi[2];
    double bestScore = -1.0;
    double secondScore = -1.0;
    for (int i = 1; i <= 6; ++i) {
        const Oklch lch = srgbToOklch(walAnsi[static_cast<size_t>(i)]);
        if (lch.C > bestScore) {
            secondScore = bestScore;
            secondarySeed = primarySeed;
            bestScore = lch.C;
            primarySeed = walAnsi[static_cast<size_t>(i)];
        } else if (lch.C > secondScore) {
            secondScore = lch.C;
            secondarySeed = walAnsi[static_cast<size_t>(i)];
        }
    }

    ThemePalette p = generateMaterial3Palette(
        primarySeed,
        secondarySeed,
        isDark,
        schemeVariant,
        QStringLiteral("adaptive"),
        QStringLiteral("Pywal (Material 3)"));

    // Preserve pywal's exact ANSI 16 colors when using pywal source
    p.terminalColors = walAnsi;
    if (adaptiveTone == QStringLiteral("auto") && walBg.isValid() && walFg.isValid()) {
        // Keep pywal's exact bg/fg contrast base while retaining M3 container hierarchy
        p.background = walBg;
        p.textPrimary = walFg;
    }
    return p;
}

void exportPywalFiles(const ThemePalette& palette, bool updateLiveTerminals) {
    const QString walDir = pywalCacheDir();
    QDir().mkpath(walDir);

    // 1. colors.json
    QJsonObject special;
    special.insert(QStringLiteral("background"), palette.background.name(QColor::HexRgb));
    special.insert(QStringLiteral("foreground"), palette.textPrimary.name(QColor::HexRgb));
    special.insert(QStringLiteral("cursor"), palette.accent.name(QColor::HexRgb));

    QJsonObject colorsObj;
    for (size_t i = 0; i < palette.terminalColors.size(); ++i) {
        colorsObj.insert(QStringLiteral("color%1").arg(i), palette.terminalColors[i].name(QColor::HexRgb));
    }

    QJsonObject root;
    root.insert(QStringLiteral("wallpaper"), QStringLiteral("lightwm"));
    root.insert(QStringLiteral("alpha"), QStringLiteral("100"));
    root.insert(QStringLiteral("special"), special);
    root.insert(QStringLiteral("colors"), colorsObj);

    {
        QSaveFile f(walDir + QStringLiteral("/colors.json"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
            f.commit();
        }
    }

    // 2. colors.sh
    {
        QSaveFile f(walDir + QStringLiteral("/colors.sh"));
        if (f.open(QIODevice::WriteOnly)) {
            QString sh;
            sh += QStringLiteral("background='%1'\n").arg(palette.background.name(QColor::HexRgb));
            sh += QStringLiteral("foreground='%1'\n").arg(palette.textPrimary.name(QColor::HexRgb));
            sh += QStringLiteral("cursor='%1'\n").arg(palette.accent.name(QColor::HexRgb));
            for (size_t i = 0; i < palette.terminalColors.size(); ++i) {
                sh += QStringLiteral("color%1='%2'\n").arg(i).arg(palette.terminalColors[i].name(QColor::HexRgb));
            }
            f.write(sh.toUtf8());
            f.commit();
        }
    }

    // 3. colors.css
    {
        QSaveFile f(walDir + QStringLiteral("/colors.css"));
        if (f.open(QIODevice::WriteOnly)) {
            QString css;
            css += QStringLiteral(":root {\n");
            css += QStringLiteral("    --background: %1;\n").arg(palette.background.name(QColor::HexRgb));
            css += QStringLiteral("    --foreground: %1;\n").arg(palette.textPrimary.name(QColor::HexRgb));
            css += QStringLiteral("    --cursor: %1;\n").arg(palette.accent.name(QColor::HexRgb));
            css += QStringLiteral("    --primary: %1;\n").arg(palette.accent.name(QColor::HexRgb));
            css += QStringLiteral("    --surface: %1;\n").arg(palette.surfaceContainer.name(QColor::HexRgb));
            for (size_t i = 0; i < palette.terminalColors.size(); ++i) {
                css += QStringLiteral("    --color%1: %2;\n").arg(i).arg(palette.terminalColors[i].name(QColor::HexRgb));
            }
            css += QStringLiteral("}\n");
            f.write(css.toUtf8());
            f.commit();
        }
    }

    // 4. sequences (OSC 4 / 10 / 11 / 12 / 708)
    QByteArray seq;
    for (size_t i = 0; i < palette.terminalColors.size(); ++i) {
        seq.append(QStringLiteral("\033]4;%1;%2\033\\")
                       .arg(i)
                       .arg(palette.terminalColors[i].name(QColor::HexRgb))
                       .toUtf8());
    }
    seq.append(QStringLiteral("\033]10;%1\033\\").arg(palette.textPrimary.name(QColor::HexRgb)).toUtf8());
    seq.append(QStringLiteral("\033]11;%1\033\\").arg(palette.background.name(QColor::HexRgb)).toUtf8());
    seq.append(QStringLiteral("\033]12;%1\033\\").arg(palette.accent.name(QColor::HexRgb)).toUtf8());
    seq.append(QStringLiteral("\033]708;%1\033\\").arg(palette.background.name(QColor::HexRgb)).toUtf8());

    {
        QSaveFile f(walDir + QStringLiteral("/sequences"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write(seq);
            f.commit();
        }
    }

    if (updateLiveTerminals) {
        const uid_t myUid = ::getuid();
        QDir ptsDir(QStringLiteral("/dev/pts"));
        const QFileInfoList ptsEntries = ptsDir.entryInfoList(QDir::System | QDir::NoDotAndDotDot);
        for (const QFileInfo& entry : ptsEntries) {
            bool ok = false;
            entry.fileName().toInt(&ok);
            if (!ok || entry.ownerId() != myUid) continue;
            const QByteArray devPath = entry.absoluteFilePath().toUtf8();
            const int fd = ::open(devPath.constData(), O_WRONLY | O_NONBLOCK | O_NOCTTY);
            if (fd >= 0) {
                (void)::write(fd, seq.constData(), static_cast<size_t>(seq.size()));
                ::close(fd);
            }
        }
    }
}

void renderUserColorTemplates(const ThemePalette& palette) {
    const QString cfgBase = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    const QString tplDirPath = cfgBase + QStringLiteral("/lightwm/templates");
    QDir tplDir(tplDirPath);
    if (!tplDir.exists()) return;

    const QString outDirPath = lightwmCacheDir() + QStringLiteral("/templates");
    QDir().mkpath(outDirPath);

    const QFileInfoList files = tplDir.entryInfoList(QDir::Files | QDir::Readable);
    for (const QFileInfo& fi : files) {
        QFile in(fi.absoluteFilePath());
        if (!in.open(QIODevice::ReadOnly)) continue;
        const QString rendered = replaceTemplateTokens(QString::fromUtf8(in.readAll()), palette);
        QSaveFile out(outDirPath + QLatin1Char('/') + fi.fileName());
        if (out.open(QIODevice::WriteOnly)) {
            out.write(rendered.toUtf8());
            out.commit();
        }
    }
}

} // namespace lightwm

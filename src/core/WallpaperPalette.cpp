#include "core/WallpaperPalette.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>

namespace lightwm {

namespace {

constexpr int kCacheVersion = 2;
constexpr int kHueBuckets = 72; // 5 degrees per bucket
constexpr double kPi = 3.14159265358979323846;

double srgbToLinear(double c) {
    return (c <= 0.04045) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

double relativeLuminance(const QColor& c) {
    if (!c.isValid()) return 0.0;
    const double r = srgbToLinear(c.redF());
    const double g = srgbToLinear(c.greenF());
    const double b = srgbToLinear(c.blueF());
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

double perceptualLightness(double luminance) {
    if (luminance <= 0.008856) {
        return std::clamp(9.033 * luminance, 0.0, 1.0);
    }
    return std::clamp(1.16 * std::cbrt(luminance) - 0.16, 0.0, 1.0);
}

QColor contrastTextFor(const QColor& bg) {
    return (relativeLuminance(bg) > 0.32) ? QColor(20, 24, 28) : QColor(246, 248, 250);
}

QString diskCachePath() {
    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (cacheDir.isEmpty()) {
        cacheDir = QDir::homePath() + QStringLiteral("/.cache");
    }
    return cacheDir + QStringLiteral("/lightwm/wallpaper-palette.json");
}

QJsonObject seedToJson(const WallpaperSeed& seed, const QString& canonicalPath, qint64 mtimeMs, qint64 size) {
    QJsonObject o;
    o.insert(QStringLiteral("version"), kCacheVersion);
    o.insert(QStringLiteral("path"), canonicalPath);
    o.insert(QStringLiteral("mtimeMs"), mtimeMs);
    o.insert(QStringLiteral("size"), size);
    o.insert(QStringLiteral("valid"), seed.valid);
    o.insert(QStringLiteral("isDark"), seed.isDark);
    o.insert(QStringLiteral("avgLightness"), seed.avgLightness);
    o.insert(QStringLiteral("accentX"), seed.accentX);
    o.insert(QStringLiteral("accentY"), seed.accentY);
    if (seed.accent.isValid()) o.insert(QStringLiteral("accent"), seed.accent.name(QColor::HexRgb));
    if (seed.secondaryAccent.isValid()) o.insert(QStringLiteral("secondaryAccent"), seed.secondaryAccent.name(QColor::HexRgb));
    if (seed.surfaceTint.isValid()) o.insert(QStringLiteral("surfaceTint"), seed.surfaceTint.name(QColor::HexRgb));
    return o;
}

bool seedFromJson(const QJsonObject& o, const QString& canonicalPath, qint64 mtimeMs, qint64 size, WallpaperSeed& out) {
    if (o.value(QStringLiteral("version")).toInt() != kCacheVersion) return false;
    if (o.value(QStringLiteral("path")).toString() != canonicalPath) return false;
    if (o.value(QStringLiteral("mtimeMs")).toVariant().toLongLong() != mtimeMs) return false;
    if (o.value(QStringLiteral("size")).toVariant().toLongLong() != size) return false;

    out.valid = o.value(QStringLiteral("valid")).toBool(false);
    out.isDark = o.value(QStringLiteral("isDark")).toBool(true);
    out.avgLightness = o.value(QStringLiteral("avgLightness")).toDouble(0.25);
    out.accentX = std::clamp(o.value(QStringLiteral("accentX")).toDouble(0.5), 0.0, 1.0);
    out.accentY = std::clamp(o.value(QStringLiteral("accentY")).toDouble(0.5), 0.0, 1.0);
    out.accent = QColor(o.value(QStringLiteral("accent")).toString());
    out.secondaryAccent = QColor(o.value(QStringLiteral("secondaryAccent")).toString());
    out.surfaceTint = QColor(o.value(QStringLiteral("surfaceTint")).toString());
    return out.valid;
}

bool tryLoadDiskCache(const QString& canonicalPath, qint64 mtimeMs, qint64 size, WallpaperSeed& out) {
    QFile f(diskCachePath());
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return false;
    const QJsonArray entries = doc.object().value(QStringLiteral("entries")).toArray();
    for (const QJsonValue& val : entries) {
        if (val.isObject() && seedFromJson(val.toObject(), canonicalPath, mtimeMs, size, out)) {
            return true;
        }
    }
    return false;
}

void saveDiskCache(const WallpaperSeed& seed, const QString& canonicalPath, qint64 mtimeMs, qint64 size) {
    const QString path = diskCachePath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    QJsonArray nextEntries;
    nextEntries.append(seedToJson(seed, canonicalPath, mtimeMs, size));

    QFile existing(path);
    if (existing.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(existing.readAll());
        if (doc.isObject()) {
            const QJsonArray old = doc.object().value(QStringLiteral("entries")).toArray();
            for (const QJsonValue& val : old) {
                if (nextEntries.size() >= 12) break;
                if (!val.isObject()) continue;
                const QJsonObject obj = val.toObject();
                if (obj.value(QStringLiteral("path")).toString() != canonicalPath) {
                    nextEntries.append(obj);
                }
            }
        }
    }

    QJsonObject root;
    root.insert(QStringLiteral("entries"), nextEntries);

    QSaveFile out(path);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        out.commit();
    }
}

struct ImageIdentity {
    bool ok = false;
    QString canonicalPath;
    qint64 mtimeMs = 0;
    qint64 size = 0;
    QString memKey;
};

ImageIdentity resolveIdentity(const QString& wallpaperPath) {
    if (wallpaperPath.trimmed().isEmpty()) return {};
    const QFileInfo fi(wallpaperPath);
    if (!fi.exists() || !fi.isFile() || !fi.isReadable()) return {};

    ImageIdentity id;
    id.ok = true;
    id.canonicalPath = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
    id.mtimeMs = fi.lastModified().toMSecsSinceEpoch();
    id.size = fi.size();
    id.memKey = QStringLiteral("%1|%2|%3|%4")
                    .arg(kCacheVersion)
                    .arg(id.canonicalPath)
                    .arg(id.mtimeMs)
                    .arg(id.size);
    return id;
}

std::mutex& sharedCacheMutex() {
    static std::mutex m;
    return m;
}

// Decodes and caches a 96x96 thumbnail in RAM so interactive eyedropper dragging does zero disk I/O.
QImage loadCachedThumb(const ImageIdentity& id) {
    if (!id.ok) return {};
    static QHash<QString, QImage> thumbCache;
    {
        std::lock_guard<std::mutex> lock(sharedCacheMutex());
        auto it = thumbCache.constFind(id.memKey);
        if (it != thumbCache.constEnd()) {
            return it.value();
        }
    }

    QImageReader reader(id.canonicalPath);
    reader.setAutoTransform(true);
    const QSize declaredSize = reader.size();
    if (declaredSize.isValid() && !declaredSize.isEmpty()) {
        reader.setScaledSize(declaredSize.scaled(96, 96, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    }
    QImage img = reader.read();
    if (img.isNull()) return {};

    if (img.width() > 96 || img.height() > 96) {
        img = img.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (img.format() != QImage::Format_ARGB32 && img.format() != QImage::Format_RGB32) {
        img = img.convertToFormat(QImage::Format_ARGB32);
    }

    {
        std::lock_guard<std::mutex> lock(sharedCacheMutex());
        if (thumbCache.size() > 16) thumbCache.clear();
        thumbCache.insert(id.memKey, img);
    }
    return img;
}

struct BucketAccum {
    double weight = 0.0;
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    double sumX = 0.0;
    double sumY = 0.0;
};

int circularDist(int a, int b) {
    const int d = std::abs(a - b);
    return std::min(d, kHueBuckets - d);
}

QColor weightedBinColor(const std::array<BucketAccum, kHueBuckets>& bins, int centerBin, double& outX, double& outY) {
    double sumW = 0.0;
    double sumR = 0.0;
    double sumG = 0.0;
    double sumB = 0.0;
    double sumX = 0.0;
    double sumY = 0.0;
    for (int delta = -1; delta <= 1; ++delta) {
        const int idx = (centerBin + delta + kHueBuckets) % kHueBuckets;
        const double factor = (delta == 0) ? 1.0 : 0.55;
        const auto& bin = bins[static_cast<size_t>(idx)];
        sumW += bin.weight * factor;
        sumR += bin.r * factor;
        sumG += bin.g * factor;
        sumB += bin.b * factor;
        sumX += bin.sumX * factor;
        sumY += bin.sumY * factor;
    }
    if (sumW <= 1e-6) return {};
    outX = std::clamp(sumX / sumW, 0.0, 1.0);
    outY = std::clamp(sumY / sumW, 0.0, 1.0);
    return QColor::fromRgbF(
        std::clamp(sumR / sumW, 0.0, 1.0),
        std::clamp(sumG / sumW, 0.0, 1.0),
        std::clamp(sumB / sumW, 0.0, 1.0));
}

WallpaperSeed analyzeThumb(const QImage& img) {
    if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
        return {};
    }

    std::array<BucketAccum, kHueBuckets> bins{};
    double totalLightness = 0.0;
    double totalWeight = 0.0;

    double tintWeight = 0.0;
    double tintR = 0.0;
    double tintG = 0.0;
    double tintB = 0.0;

    for (int y = 0; y < img.height(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        const double ny = (y + 0.5) / img.height();
        for (int x = 0; x < img.width(); ++x) {
            const QRgb px = row[x];
            const int alpha = qAlpha(px);
            if (alpha < 32) continue;

            const double nx = (x + 0.5) / img.width();
            const double rf = qRed(px) / 255.0;
            const double gf = qGreen(px) / 255.0;
            const double bf = qBlue(px) / 255.0;
            const double luma = 0.2126 * srgbToLinear(rf) + 0.7152 * srgbToLinear(gf) + 0.0722 * srgbToLinear(bf);
            const double pLig = perceptualLightness(luma);

            const double pw = alpha / 255.0;
            totalLightness += pLig * pw;
            totalWeight += pw;

            const double tW = pw * (0.2 + 0.8 * std::sin(kPi * std::clamp(pLig, 0.05, 0.95)));
            tintWeight += tW;
            tintR += rf * tW;
            tintG += gf * tW;
            tintB += bf * tW;

            const QColor c = QColor::fromRgb(px);
            const double hue = c.hslHueF();
            const double sat = c.hslSaturationF();
            const double lig = c.lightnessF();
            if (hue < 0.0 || sat < 0.08 || lig < 0.06 || lig > 0.94) {
                continue;
            }

            const double midFactor = std::sin(kPi * std::clamp((lig - 0.05) / 0.90, 0.05, 0.95));
            const double chromaW = pw * std::pow(sat, 1.4) * (0.25 + 0.75 * midFactor);
            const int binIdx = std::clamp(static_cast<int>(hue * kHueBuckets) % kHueBuckets, 0, kHueBuckets - 1);
            auto& b = bins[static_cast<size_t>(binIdx)];
            b.weight += chromaW;
            b.r += rf * chromaW;
            b.g += gf * chromaW;
            b.b += bf * chromaW;
            b.sumX += nx * chromaW;
            b.sumY += ny * chromaW;
        }
    }

    if (totalWeight <= 1e-6) {
        return {};
    }

    WallpaperSeed seed;
    seed.valid = true;
    seed.avgLightness = totalLightness / totalWeight;
    seed.isDark = (seed.avgLightness < 0.56);

    if (tintWeight > 1e-6) {
        seed.surfaceTint = QColor::fromRgbF(
            std::clamp(tintR / tintWeight, 0.0, 1.0),
            std::clamp(tintG / tintWeight, 0.0, 1.0),
            std::clamp(tintB / tintWeight, 0.0, 1.0));
    }

    std::array<double, kHueBuckets> smoothed{};
    constexpr std::array<double, 5> kernel{0.12, 0.22, 0.32, 0.22, 0.12};
    int bestBin = -1;
    double bestScore = 0.0;
    for (int i = 0; i < kHueBuckets; ++i) {
        double score = 0.0;
        for (int k = -2; k <= 2; ++k) {
            const int idx = (i + k + kHueBuckets) % kHueBuckets;
            score += bins[static_cast<size_t>(idx)].weight * kernel[static_cast<size_t>(k + 2)];
        }
        smoothed[static_cast<size_t>(i)] = score;
        if (score > bestScore) {
            bestScore = score;
            bestBin = i;
        }
    }

    if (bestBin >= 0 && bestScore > totalWeight * 0.002) {
        seed.accent = weightedBinColor(bins, bestBin, seed.accentX, seed.accentY);

        int secondBin = -1;
        double secondScore = 0.0;
        for (int i = 0; i < kHueBuckets; ++i) {
            if (circularDist(i, bestBin) >= 8 && smoothed[static_cast<size_t>(i)] > secondScore) {
                secondScore = smoothed[static_cast<size_t>(i)];
                secondBin = i;
            }
        }
        if (secondBin >= 0 && secondScore >= bestScore * 0.18) {
            double sx = 0.5, sy = 0.5;
            seed.secondaryAccent = weightedBinColor(bins, secondBin, sx, sy);
        }
    }

    return seed;
}

ThemePalette buildPaletteFromSeed(const WallpaperSeed& seed, const QString& adaptiveTone) {
    bool isDark = true;
    if (adaptiveTone == QStringLiteral("dark")) {
        isDark = true;
    } else if (adaptiveTone == QStringLiteral("light")) {
        isDark = false;
    } else if (seed.valid) {
        isDark = seed.isDark;
    }

    if (!seed.valid) {
        ThemePalette fallback = paletteForName(isDark ? QStringLiteral("pine") : QStringLiteral("cream"));
        fallback.id = QStringLiteral("adaptive");
        fallback.displayName = isDark
            ? QStringLiteral("Adaptive (Dark Fallback)")
            : QStringLiteral("Adaptive (Light Fallback)");
        return fallback;
    }

    double accentHue = 212.0 / 360.0;
    double accentSat = 0.26;
    if (seed.accent.isValid() && seed.accent.hslHueF() >= 0.0 && seed.accent.hslSaturationF() >= 0.08) {
        accentHue = seed.accent.hslHueF();
        accentSat = seed.accent.hslSaturationF();
    }

    double bgHue = accentHue;
    double bgTintScale = 1.0;
    if (seed.surfaceTint.isValid() && seed.surfaceTint.hslHueF() >= 0.0 && seed.surfaceTint.hslSaturationF() >= 0.05) {
        bgHue = seed.surfaceTint.hslHueF();
    } else if (accentSat < 0.14) {
        bgTintScale = 0.35;
    }

    auto makeHsl = [](double h, double s, double l) -> QColor {
        return QColor::fromHslF(
            std::clamp(h, 0.0, 0.9999),
            std::clamp(s, 0.0, 1.0),
            std::clamp(l, 0.0, 1.0));
    };

    if (isDark) {
        const double sNeutral = 0.14 * bgTintScale;
        const double sAcc = std::clamp(accentSat, 0.38, 0.78);
        const double sAccStrong = std::clamp(accentSat + 0.10, 0.46, 0.88);
        const QColor accentCol = makeHsl(accentHue, sAcc, 0.44);
        const QColor accentStrongCol = makeHsl(accentHue, sAccStrong, 0.60);

        return ThemePalette{
            .id = QStringLiteral("adaptive"),
            .displayName = QStringLiteral("Adaptive (Dark)"),
            .isDark = true,
            .background = makeHsl(bgHue, sNeutral, 0.10),
            .surface = makeHsl(bgHue, sNeutral, 0.145),
            .surfaceElevated = makeHsl(bgHue, std::clamp(sNeutral + 0.02, 0.0, 0.20), 0.20),
            .accent = accentCol,
            .accentStrong = accentStrongCol,
            .textPrimary = makeHsl(bgHue, 0.08 * bgTintScale, 0.93),
            .textSecondary = makeHsl(bgHue, 0.10 * bgTintScale, 0.67),
            .textOnAccent = contrastTextFor(accentCol),
            .borderInactive = makeHsl(bgHue, 0.14 * bgTintScale, 0.26),
            .borderActive = accentStrongCol,
            .danger = QColor(224, 92, 88),
        };
    }

    const double sNeutral = 0.22 * bgTintScale;
    const double sAcc = std::clamp(accentSat, 0.42, 0.78);
    const double sAccStrong = std::clamp(accentSat + 0.10, 0.50, 0.88);
    const QColor accentCol = makeHsl(accentHue, sAcc, 0.52);
    const QColor accentStrongCol = makeHsl(accentHue, sAccStrong, 0.40);

    return ThemePalette{
        .id = QStringLiteral("adaptive"),
        .displayName = QStringLiteral("Adaptive (Light)"),
        .isDark = false,
        .background = makeHsl(bgHue, sNeutral, 0.95),
        .surface = makeHsl(bgHue, sNeutral * 0.92, 0.90),
        .surfaceElevated = makeHsl(bgHue, sNeutral * 0.82, 0.97),
        .accent = accentCol,
        .accentStrong = accentStrongCol,
        .textPrimary = makeHsl(bgHue, 0.18 * bgTintScale, 0.14),
        .textSecondary = makeHsl(bgHue, 0.14 * bgTintScale, 0.39),
        .textOnAccent = contrastTextFor(accentCol),
        .borderInactive = makeHsl(bgHue, 0.16 * bgTintScale, 0.77),
        .borderActive = accentStrongCol,
        .danger = QColor(198, 66, 66),
    };
}

} // namespace

WallpaperSeed extractWallpaperSeed(const QString& wallpaperPath) {
    const ImageIdentity id = resolveIdentity(wallpaperPath);
    if (!id.ok) {
        return {};
    }

    static QHash<QString, WallpaperSeed> memCache;
    {
        std::lock_guard<std::mutex> lock(sharedCacheMutex());
        auto it = memCache.constFind(id.memKey);
        if (it != memCache.constEnd()) {
            return it.value();
        }
    }

    WallpaperSeed diskSeed;
    if (tryLoadDiskCache(id.canonicalPath, id.mtimeMs, id.size, diskSeed)) {
        std::lock_guard<std::mutex> lock(sharedCacheMutex());
        if (memCache.size() > 64) memCache.clear();
        memCache.insert(id.memKey, diskSeed);
        return diskSeed;
    }

    const QImage thumb = loadCachedThumb(id);
    const WallpaperSeed computed = analyzeThumb(thumb);
    if (computed.valid) {
        saveDiskCache(computed, id.canonicalPath, id.mtimeMs, id.size);
        std::lock_guard<std::mutex> lock(sharedCacheMutex());
        if (memCache.size() > 64) memCache.clear();
        memCache.insert(id.memKey, computed);
    }
    return computed;
}

WallpaperSeed sampleWallpaperPoint(const QString& wallpaperPath, double normX, double normY) {
    const ImageIdentity id = resolveIdentity(wallpaperPath);
    if (!id.ok) {
        return {};
    }

    const WallpaperSeed base = extractWallpaperSeed(wallpaperPath);
    const QImage img = loadCachedThumb(id);
    if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
        return base;
    }

    const double clampedX = std::clamp(normX, 0.0, 1.0);
    const double clampedY = std::clamp(normY, 0.0, 1.0);
    const double cx = clampedX * (img.width() - 1);
    const double cy = clampedY * (img.height() - 1);
    const int radius = 3;
    const double sigma2 = 2.5;

    double sumW = 0.0;
    double sumR = 0.0;
    double sumG = 0.0;
    double sumB = 0.0;

    for (int dy = -radius; dy <= radius; ++dy) {
        const int py = std::clamp(static_cast<int>(std::lround(cy)) + dy, 0, img.height() - 1);
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(py));
        for (int dx = -radius; dx <= radius; ++dx) {
            const int px = std::clamp(static_cast<int>(std::lround(cx)) + dx, 0, img.width() - 1);
            const QRgb argb = row[px];
            const int alpha = qAlpha(argb);
            if (alpha < 32) continue;

            const QColor col = QColor::fromRgb(argb);
            const double dist2 = static_cast<double>(dx * dx + dy * dy);
            const double spatialW = std::exp(-dist2 / (2.0 * sigma2));
            const double satBoost = 0.35 + 0.65 * std::max<double>(0.0, col.hslSaturationF());
            const double w = spatialW * satBoost * (alpha / 255.0);

            sumW += w;
            sumR += col.redF() * w;
            sumG += col.greenF() * w;
            sumB += col.blueF() * w;
        }
    }

    if (sumW <= 1e-6) {
        return base;
    }

    const QColor sampled = QColor::fromRgbF(
        std::clamp(sumR / sumW, 0.0, 1.0),
        std::clamp(sumG / sumW, 0.0, 1.0),
        std::clamp(sumB / sumW, 0.0, 1.0));

    WallpaperSeed seed = base;
    seed.valid = true;
    seed.accentX = clampedX;
    seed.accentY = clampedY;
    seed.accent = sampled;
    seed.surfaceTint = sampled;
    return seed;
}

ThemePalette paletteFromWallpaper(
    const QString& wallpaperPath,
    const QString& adaptiveTone,
    bool customSample,
    double sampleX,
    double sampleY) {
    const WallpaperSeed seed = customSample
        ? sampleWallpaperPoint(wallpaperPath, sampleX, sampleY)
        : extractWallpaperSeed(wallpaperPath);
    return buildPaletteFromSeed(seed, adaptiveTone);
}

QString nearestGnomeAccentName(const QColor& c) {
    if (!c.isValid() || c.hslSaturationF() < 0.15) {
        return QStringLiteral("slate");
    }

    struct RefColor {
        const char* name;
        int r;
        int g;
        int b;
    };
    static constexpr std::array<RefColor, 8> kRefs{{
        {"blue", 53, 132, 228},
        {"teal", 33, 144, 164},
        {"green", 58, 148, 74},
        {"yellow", 200, 136, 0},
        {"orange", 237, 91, 0},
        {"red", 230, 45, 66},
        {"pink", 213, 97, 153},
        {"purple", 145, 65, 172},
    }};

    const double h = c.hslHueF() * 360.0;
    const char* bestName = "blue";
    double bestCost = 1e12;
    for (const auto& ref : kRefs) {
        const QColor rc(ref.r, ref.g, ref.b);
        const double rh = rc.hslHueF() * 360.0;
        double dh = std::abs(h - rh);
        if (dh > 180.0) dh = 360.0 - dh;
        const double dr = c.redF() - rc.redF();
        const double dg = c.greenF() - rc.greenF();
        const double db = c.blueF() - rc.blueF();
        const double cost = (dh / 180.0) * 3.0 + std::sqrt(dr * dr + dg * dg + db * db);
        if (cost < bestCost) {
            bestCost = cost;
            bestName = ref.name;
        }
    }
    return QString::fromLatin1(bestName);
}

} // namespace lightwm

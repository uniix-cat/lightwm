#include "core/ToolkitTheme.hpp"
#include "core/Material3Palette.hpp"
#include "core/Theme.hpp"
#include "core/WallpaperPalette.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QPluginLoader>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>
#include <algorithm>
#include <cstdlib>

namespace lightwm {

namespace {

QStringList searchDataDirs(const QString& subdir) {
    QStringList dirs;
    const QString home = QDir::homePath();
    if (subdir == QStringLiteral("themes")) {
        dirs << home + QStringLiteral("/.themes");
    } else if (subdir == QStringLiteral("icons")) {
        dirs << home + QStringLiteral("/.icons");
    }
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (!dataHome.isEmpty()) {
        dirs << dataHome + QLatin1Char('/') + subdir;
    }
    const QStringList sysDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString& base : sysDirs) {
        const QString p = base + QLatin1Char('/') + subdir;
        if (!dirs.contains(p)) {
            dirs << p;
        }
    }
    const QString fallback = QStringLiteral("/usr/share/") + subdir;
    if (!dirs.contains(fallback)) {
        dirs << fallback;
    }
    return dirs;
}

QStringList sortUniqueCaseInsensitive(const QSet<QString>& items) {
    QStringList list = items.values();
    std::sort(list.begin(), list.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    return list;
}

bool hasIconDirectories(const QString& indexThemePath) {
    QFile f(indexThemePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith(QStringLiteral("Directories="))) {
            return !line.mid(12).trimmed().isEmpty();
        }
    }
    return false;
}

// Updates or inserts keys inside a single [Section] in an INI file, preserving all other content.
void updateIniKeys(const QString& filePath, const QString& sectionName, const QMap<QString, QString>& updates) {
    if (updates.isEmpty()) return;
    QDir().mkpath(QFileInfo(filePath).absolutePath());

    QStringList lines;
    QFile inFile(filePath);
    if (inFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&inFile);
        while (!in.atEnd()) {
            lines.append(in.readLine());
        }
        inFile.close();
    }

    const QString targetHeader = QStringLiteral("[") + sectionName + QStringLiteral("]");
    QSet<QString> handled;
    QStringList out;
    out.reserve(lines.size() + updates.size() + 2);

    bool inTarget = false;
    bool foundSection = false;

    auto flushRemaining = [&]() {
        for (auto it = updates.constBegin(); it != updates.constEnd(); ++it) {
            if (!handled.contains(it.key())) {
                out.append(it.key() + QLatin1Char('=') + it.value());
                handled.insert(it.key());
            }
        }
    };

    for (const QString& line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1Char('[')) && trimmed.endsWith(QLatin1Char(']'))) {
            if (inTarget) {
                flushRemaining();
                inTarget = false;
            }
            if (trimmed == targetHeader) {
                inTarget = true;
                foundSection = true;
            }
            out.append(line);
            continue;
        }

        if (inTarget && !trimmed.isEmpty() && !trimmed.startsWith(QLatin1Char('#')) && !trimmed.startsWith(QLatin1Char(';'))) {
            const int eq = trimmed.indexOf(QLatin1Char('='));
            if (eq > 0) {
                const QString key = trimmed.left(eq).trimmed();
                if (updates.contains(key)) {
                    out.append(key + QLatin1Char('=') + updates.value(key));
                    handled.insert(key);
                    continue;
                }
            }
        }
        out.append(line);
    }

    if (inTarget) {
        flushRemaining();
    } else if (!foundSection) {
        if (!out.isEmpty() && !out.last().isEmpty()) {
            out.append(QString());
        }
        out.append(targetHeader);
        flushRemaining();
    }

    QFile outFile(filePath);
    if (outFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QTextStream ts(&outFile);
        for (const QString& l : out) {
            ts << l << '\n';
        }
    }
}

QString readIniKey(const QString& filePath, const QString& sectionName, const QString& keyName) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    const QString targetHeader = QStringLiteral("[") + sectionName + QStringLiteral("]");
    bool inTarget = false;
    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString trimmed = in.readLine().trimmed();
        if (trimmed.startsWith(QLatin1Char('[')) && trimmed.endsWith(QLatin1Char(']'))) {
            inTarget = (trimmed == targetHeader);
            continue;
        }
        if (inTarget) {
            const int eq = trimmed.indexOf(QLatin1Char('='));
            if (eq > 0 && trimmed.left(eq).trimmed() == keyName) {
                return trimmed.mid(eq + 1).trimmed();
            }
        }
    }
    return {};
}

QString queryGsetting(const QString& key) {
    if (QStandardPaths::findExecutable(QStringLiteral("gsettings")).isEmpty()) {
        return {};
    }
    QProcess proc;
    proc.start(QStringLiteral("gsettings"), {QStringLiteral("get"), QStringLiteral("org.gnome.desktop.interface"), key});
    if (!proc.waitForFinished(400) || proc.exitCode() != 0) {
        return {};
    }
    QString val = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    if (val.startsWith(QLatin1Char('\'')) && val.endsWith(QLatin1Char('\'')) && val.size() >= 2) {
        val = val.mid(1, val.size() - 2);
    }
    return val;
}

void setGsetting(const QString& key, const QString& value) {
    if (value.isEmpty() || QStandardPaths::findExecutable(QStringLiteral("gsettings")).isEmpty()) {
        return;
    }
    QProcess::startDetached(
        QStringLiteral("gsettings"),
        {QStringLiteral("set"), QStringLiteral("org.gnome.desktop.interface"), key, value});
}

QString rgbStr(const QColor& c) {
    return QStringLiteral("%1,%2,%3").arg(c.red()).arg(c.green()).arg(c.blue());
}

void writeGtkM3Css(const QString& gtkDir, const ThemePalette& p) {
    QDir().mkpath(gtkDir);
    const QString m3Path = gtkDir + QStringLiteral("/lightwm-m3.css");

    QString css;
    css += QStringLiteral("/* Generated by LightWM Material 3 Expressive */\n");
    css += QStringLiteral("@define-color accent_color %1;\n").arg(p.accent.name(QColor::HexRgb));
    css += QStringLiteral("@define-color accent_bg_color %1;\n").arg(p.accent.name(QColor::HexRgb));
    css += QStringLiteral("@define-color accent_fg_color %1;\n").arg(p.textOnAccent.name(QColor::HexRgb));
    css += QStringLiteral("@define-color destructive_color %1;\n").arg(p.danger.name(QColor::HexRgb));
    css += QStringLiteral("@define-color destructive_bg_color %1;\n").arg(p.errorContainer.name(QColor::HexRgb));
    css += QStringLiteral("@define-color destructive_fg_color %1;\n").arg(p.onErrorContainer.name(QColor::HexRgb));
    css += QStringLiteral("@define-color window_bg_color %1;\n").arg(p.background.name(QColor::HexRgb));
    css += QStringLiteral("@define-color window_fg_color %1;\n").arg(p.textPrimary.name(QColor::HexRgb));
    css += QStringLiteral("@define-color view_bg_color %1;\n").arg(p.surfaceContainerLow.name(QColor::HexRgb));
    css += QStringLiteral("@define-color view_fg_color %1;\n").arg(p.textPrimary.name(QColor::HexRgb));
    css += QStringLiteral("@define-color headerbar_bg_color %1;\n").arg(p.surfaceContainer.name(QColor::HexRgb));
    css += QStringLiteral("@define-color headerbar_fg_color %1;\n").arg(p.textPrimary.name(QColor::HexRgb));
    css += QStringLiteral("@define-color headerbar_backdrop_color %1;\n").arg(p.background.name(QColor::HexRgb));
    css += QStringLiteral("@define-color headerbar_border_color %1;\n").arg(p.outlineVariant.name(QColor::HexRgb));
    css += QStringLiteral("@define-color card_bg_color %1;\n").arg(p.surfaceContainerHigh.name(QColor::HexRgb));
    css += QStringLiteral("@define-color card_fg_color %1;\n").arg(p.textPrimary.name(QColor::HexRgb));
    css += QStringLiteral("@define-color dialog_bg_color %1;\n").arg(p.surfaceContainerHigh.name(QColor::HexRgb));
    css += QStringLiteral("@define-color dialog_fg_color %1;\n").arg(p.textPrimary.name(QColor::HexRgb));
    css += QStringLiteral("@define-color popover_bg_color %1;\n").arg(p.surfaceContainerHighest.name(QColor::HexRgb));
    css += QStringLiteral("@define-color popover_fg_color %1;\n").arg(p.textPrimary.name(QColor::HexRgb));
    css += QStringLiteral("@define-color sidebar_bg_color %1;\n").arg(p.surfaceContainerLow.name(QColor::HexRgb));
    css += QStringLiteral("@define-color sidebar_fg_color %1;\n").arg(p.textPrimary.name(QColor::HexRgb));
    css += QStringLiteral("@define-color sidebar_backdrop_color %1;\n").arg(p.background.name(QColor::HexRgb));
    css += QStringLiteral("@define-color secondary_sidebar_bg_color %1;\n").arg(p.surfaceContainerLowest.name(QColor::HexRgb));
    css += QStringLiteral("@define-color shade_color rgba(0, 0, 0, 0.25);\n");

    {
        QSaveFile out(m3Path);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(css.toUtf8());
            out.commit();
        }
    }

    const QString gtkCssPath = gtkDir + QStringLiteral("/gtk.css");
    const QString importLine = QStringLiteral("@import url(\"lightwm-m3.css\");");
    QString existing;
    QFile in(gtkCssPath);
    if (in.open(QIODevice::ReadOnly)) {
        existing = QString::fromUtf8(in.readAll());
        in.close();
    }
    if (!existing.contains(importLine)) {
        QSaveFile out(gtkCssPath);
        if (out.open(QIODevice::WriteOnly)) {
            const QString updated = importLine + QLatin1Char('\n') + existing;
            out.write(updated.toUtf8());
            out.commit();
        }
    }
}

void removeGtkM3Import(const QString& gtkDir) {
    const QString gtkCssPath = gtkDir + QStringLiteral("/gtk.css");
    QFile in(gtkCssPath);
    if (!in.open(QIODevice::ReadOnly)) return;
    QString content = QString::fromUtf8(in.readAll());
    in.close();

    const QString importLine = QStringLiteral("@import url(\"lightwm-m3.css\");");
    if (!content.contains(importLine)) return;
    content.replace(importLine + QLatin1Char('\n'), QString());
    content.replace(importLine, QString());

    QSaveFile out(gtkCssPath);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(content.toUtf8());
        out.commit();
    }
}

void writeQtctColorScheme(const QString& path, const ThemePalette& p) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    auto hex = [](const QColor& c) { return QStringLiteral("#ff") + c.name(QColor::HexRgb).mid(1); };
    const QStringList active = {
        hex(p.textPrimary),             // 0: WindowText
        hex(p.surfaceContainerHigh),    // 1: Button
        hex(p.surfaceContainerHighest), // 2: Light
        hex(p.surfaceContainer),        // 3: Midlight
        hex(p.outlineVariant),          // 4: Dark
        hex(p.surfaceContainerLow),     // 5: Mid
        hex(p.textPrimary),             // 6: Text
        hex(p.textPrimary),             // 7: BrightText
        hex(p.textPrimary),             // 8: ButtonText
        hex(p.surfaceContainerLow),     // 9: Base
        hex(p.background),              // 10: Window
        hex(p.surfaceContainerLowest),  // 11: Shadow
        hex(p.accent),                  // 12: Highlight
        hex(p.textOnAccent),            // 13: HighlightedText
        hex(p.accentStrong),            // 14: Link
        hex(p.tertiary),                // 15: LinkVisited
        hex(p.surfaceContainer),        // 16: AlternateBase
        hex(p.surfaceContainer),        // 17: NoRole
        hex(p.surfaceContainerHighest), // 18: ToolTipBase
        hex(p.textPrimary),             // 19: ToolTipText
        hex(p.textSecondary),           // 20: PlaceholderText
    };
    const QString joined = active.join(QStringLiteral(", "));
    QString conf;
    conf += QStringLiteral("[ColorScheme]\n");
    conf += QStringLiteral("active_colors=%1\n").arg(joined);
    conf += QStringLiteral("disabled_colors=%1\n").arg(joined);
    conf += QStringLiteral("inactive_colors=%1\n").arg(joined);

    QSaveFile out(path);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(conf.toUtf8());
        out.commit();
    }
}

void writeKdeColorScheme(const ThemePalette& p) {
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (dataHome.isEmpty()) return;
    const QString schemePath = dataHome + QStringLiteral("/color-schemes/LightWM.colors");
    QDir().mkpath(QFileInfo(schemePath).absolutePath());

    QString ini;
    ini += QStringLiteral("[General]\nName=LightWM Material 3\nColorScheme=LightWM\n\n");
    auto writeSection = [&](const QString& name, const QColor& bg, const QColor& bgAlt, const QColor& fg) {
        ini += QStringLiteral("[Colors:%1]\n").arg(name);
        ini += QStringLiteral("BackgroundNormal=%1\n").arg(rgbStr(bg));
        ini += QStringLiteral("BackgroundAlternate=%1\n").arg(rgbStr(bgAlt));
        ini += QStringLiteral("ForegroundNormal=%1\n").arg(rgbStr(fg));
        ini += QStringLiteral("ForegroundInactive=%1\n").arg(rgbStr(p.textSecondary));
        ini += QStringLiteral("ForegroundActive=%1\n").arg(rgbStr(p.accent));
        ini += QStringLiteral("ForegroundNegative=%1\n").arg(rgbStr(p.danger));
        ini += QStringLiteral("DecorationFocus=%1\n").arg(rgbStr(p.accent));
        ini += QStringLiteral("DecorationHover=%1\n\n").arg(rgbStr(p.primaryContainer));
    };
    writeSection(QStringLiteral("Window"), p.background, p.surfaceContainerLow, p.textPrimary);
    writeSection(QStringLiteral("View"), p.surfaceContainerLow, p.surfaceContainer, p.textPrimary);
    writeSection(QStringLiteral("Button"), p.surfaceContainerHigh, p.surfaceContainerHighest, p.textPrimary);
    writeSection(QStringLiteral("Selection"), p.accent, p.primaryContainer, p.textOnAccent);
    writeSection(QStringLiteral("Tooltip"), p.surfaceContainerHighest, p.surfaceContainerHigh, p.textPrimary);

    QSaveFile out(schemePath);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(ini.toUtf8());
        out.commit();
    }
}

QStringList scanQtPluginKeys(const QString& subdir, const QStringList& ignoreKeys = {}) {
    QSet<QString> found;
    const QString pluginsDir = QLibraryInfo::path(QLibraryInfo::PluginsPath) + QLatin1Char('/') + subdir;
    QDir dir(pluginsDir);
    if (dir.exists()) {
        for (const QString& fileName : dir.entryList(QDir::Files)) {
            QPluginLoader loader(dir.absoluteFilePath(fileName));
            const QJsonArray keys = loader.metaData().value(QStringLiteral("MetaData")).toObject().value(QStringLiteral("Keys")).toArray();
            for (const QJsonValue& k : keys) {
                const QString name = k.toString();
                if (!name.isEmpty() && !ignoreKeys.contains(name)) {
                    found.insert(name);
                }
            }
        }
    }
    return sortUniqueCaseInsensitive(found);
}

} // namespace

QStringList ToolkitTheme::availableGtkThemes() {
    QSet<QString> themes;
    for (const QString& base : searchDataDirs(QStringLiteral("themes"))) {
        QDir dir(base);
        if (!dir.exists()) continue;
        for (const QFileInfo& fi : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString p = fi.absoluteFilePath();
            if (QDir(p + QStringLiteral("/gtk-3.0")).exists() ||
                QDir(p + QStringLiteral("/gtk-4.0")).exists() ||
                QFileInfo::exists(p + QStringLiteral("/index.theme"))) {
                themes.insert(fi.fileName());
            }
        }
    }
    return sortUniqueCaseInsensitive(themes);
}

QStringList ToolkitTheme::availableIconThemes() {
    QSet<QString> themes;
    for (const QString& base : searchDataDirs(QStringLiteral("icons"))) {
        QDir dir(base);
        if (!dir.exists()) continue;
        for (const QFileInfo& fi : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString name = fi.fileName();
            if (name == QStringLiteral("default") || name == QStringLiteral("hicolor") || name == QStringLiteral("locolor")) {
                continue;
            }
            const QString idx = fi.absoluteFilePath() + QStringLiteral("/index.theme");
            if (QFileInfo::exists(idx) && hasIconDirectories(idx)) {
                themes.insert(name);
            }
        }
    }
    return sortUniqueCaseInsensitive(themes);
}

QStringList ToolkitTheme::availableCursorThemes() {
    QSet<QString> themes;
    for (const QString& base : searchDataDirs(QStringLiteral("icons"))) {
        QDir dir(base);
        if (!dir.exists()) continue;
        for (const QFileInfo& fi : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (fi.fileName() == QStringLiteral("default")) continue;
            if (QDir(fi.absoluteFilePath() + QStringLiteral("/cursors")).exists()) {
                themes.insert(fi.fileName());
            }
        }
    }
    return sortUniqueCaseInsensitive(themes);
}

QStringList ToolkitTheme::availableQtStyles() {
    QSet<QString> styles{QStringLiteral("Fusion"), QStringLiteral("Windows")};
    for (const QString& k : scanQtPluginKeys(QStringLiteral("styles"))) {
        styles.insert(k);
    }
    return sortUniqueCaseInsensitive(styles);
}

QStringList ToolkitTheme::availableQtPlatformThemes() {
    QStringList list{QStringLiteral("auto")};
    const QStringList discovered = scanQtPluginKeys(
        QStringLiteral("platformthemes"),
        {QStringLiteral("flatpak"), QStringLiteral("snap")});
    for (const QString& k : discovered) {
        if (!list.contains(k)) {
            list.append(k);
        }
    }
    return list;
}

void ToolkitTheme::populateSystemDefaults(ConfigData& cfg) {
    const QString cfgBase = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    const QString gtk3Ini = cfgBase + QStringLiteral("/gtk-3.0/settings.ini");

    if (cfg.gtkTheme.isEmpty()) {
        cfg.gtkTheme = queryGsetting(QStringLiteral("gtk-theme"));
        if (cfg.gtkTheme.isEmpty()) {
            cfg.gtkTheme = readIniKey(gtk3Ini, QStringLiteral("Settings"), QStringLiteral("gtk-theme-name"));
        }
    }
    if (cfg.iconTheme.isEmpty()) {
        cfg.iconTheme = queryGsetting(QStringLiteral("icon-theme"));
        if (cfg.iconTheme.isEmpty()) {
            cfg.iconTheme = readIniKey(gtk3Ini, QStringLiteral("Settings"), QStringLiteral("gtk-icon-theme-name"));
        }
    }
    if (cfg.cursorTheme.isEmpty()) {
        cfg.cursorTheme = queryGsetting(QStringLiteral("cursor-theme"));
        if (cfg.cursorTheme.isEmpty()) {
            cfg.cursorTheme = readIniKey(gtk3Ini, QStringLiteral("Settings"), QStringLiteral("gtk-cursor-theme-name"));
        }
    }
}

QString ToolkitTheme::resolvedQtPlatformTheme(const ConfigData& cfg) {
    if (!cfg.qtPlatformTheme.isEmpty() && cfg.qtPlatformTheme != QStringLiteral("auto")) {
        return cfg.qtPlatformTheme;
    }
    const QStringList available = availableQtPlatformThemes();
    if (available.contains(QStringLiteral("gtk3"))) return QStringLiteral("gtk3");
    if (available.contains(QStringLiteral("qt6ct"))) return QStringLiteral("qt6ct");
    if (available.contains(QStringLiteral("xdgdesktopportal"))) return QStringLiteral("xdgdesktopportal");
    if (available.contains(QStringLiteral("kde"))) return QStringLiteral("kde");
    return {};
}

QMap<QString, QString> ToolkitTheme::environmentOverrides(const ConfigData& cfg) {
    QMap<QString, QString> env;
    env.insert(QStringLiteral("QT_QPA_PLATFORMTHEME"), resolvedQtPlatformTheme(cfg));
    env.insert(QStringLiteral("QT_STYLE_OVERRIDE"), cfg.qtStyle);
    if (!cfg.cursorTheme.isEmpty()) {
        env.insert(QStringLiteral("XCURSOR_THEME"), cfg.cursorTheme);
    }
    env.insert(QStringLiteral("XCURSOR_SIZE"), QString::number(qBound(16, cfg.cursorSize, 64)));
    return env;
}

void ToolkitTheme::applyToProcessEnvironment(const ConfigData& cfg) {
    const auto overrides = environmentOverrides(cfg);
    for (auto it = overrides.constBegin(); it != overrides.constEnd(); ++it) {
        const QByteArray key = it.key().toUtf8();
        if (it.value().isEmpty()) {
            ::unsetenv(key.constData());
        } else {
            ::setenv(key.constData(), it.value().toUtf8().constData(), 1);
        }
    }
}

QProcessEnvironment ToolkitTheme::childProcessEnvironment(const ConfigData& cfg) {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const auto overrides = environmentOverrides(cfg);
    for (auto it = overrides.constBegin(); it != overrides.constEnd(); ++it) {
        if (it.value().isEmpty()) {
            env.remove(it.key());
        } else {
            env.insert(it.key(), it.value());
        }
    }
    return env;
}

void ToolkitTheme::apply(const ConfigData& cfg) {
    const QString cfgBase = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    const QString scheme = effectiveColorScheme(cfg);
    const bool preferDark = (scheme != QStringLiteral("prefer-light"));

    // 1. GTK 3 & GTK 4 settings.ini
    QMap<QString, QString> gtkUpdates;
    gtkUpdates.insert(QStringLiteral("gtk-application-prefer-dark-theme"),
                      preferDark ? QStringLiteral("true") : QStringLiteral("false"));
    if (!cfg.gtkTheme.isEmpty()) {
        gtkUpdates.insert(QStringLiteral("gtk-theme-name"), cfg.gtkTheme);
    }
    if (!cfg.iconTheme.isEmpty()) {
        gtkUpdates.insert(QStringLiteral("gtk-icon-theme-name"), cfg.iconTheme);
    }
    if (!cfg.cursorTheme.isEmpty()) {
        gtkUpdates.insert(QStringLiteral("gtk-cursor-theme-name"), cfg.cursorTheme);
    }
    gtkUpdates.insert(QStringLiteral("gtk-cursor-theme-size"), QString::number(qBound(16, cfg.cursorSize, 64)));

    updateIniKeys(cfgBase + QStringLiteral("/gtk-3.0/settings.ini"), QStringLiteral("Settings"), gtkUpdates);
    updateIniKeys(cfgBase + QStringLiteral("/gtk-4.0/settings.ini"), QStringLiteral("Settings"), gtkUpdates);

    // Live update via gsettings (dconf)
    setGsetting(QStringLiteral("color-scheme"), scheme);
    const ThemePalette activePalette = paletteForConfig(cfg);
    if (cfg.themeName == QStringLiteral("adaptive")) {
        setGsetting(QStringLiteral("accent-color"), nearestGnomeAccentName(activePalette.accentStrong));
        writeGtkM3Css(cfgBase + QStringLiteral("/gtk-3.0"), activePalette);
        writeGtkM3Css(cfgBase + QStringLiteral("/gtk-4.0"), activePalette);
    } else {
        removeGtkM3Import(cfgBase + QStringLiteral("/gtk-3.0"));
        removeGtkM3Import(cfgBase + QStringLiteral("/gtk-4.0"));
    }
    setGsetting(QStringLiteral("gtk-theme"), cfg.gtkTheme);
    setGsetting(QStringLiteral("icon-theme"), cfg.iconTheme);
    setGsetting(QStringLiteral("cursor-theme"), cfg.cursorTheme);
    setGsetting(QStringLiteral("cursor-size"), QString::number(qBound(16, cfg.cursorSize, 64)));

    // 2. Qt5 / Qt6 via qt6ct & qt5ct
    const QString qt6Scheme = cfgBase + QStringLiteral("/qt6ct/colors/LightWM.conf");
    const QString qt5Scheme = cfgBase + QStringLiteral("/qt5ct/colors/LightWM.conf");
    writeQtctColorScheme(qt6Scheme, activePalette);
    writeQtctColorScheme(qt5Scheme, activePalette);

    QMap<QString, QString> qt6Updates;
    qt6Updates.insert(QStringLiteral("style"), cfg.qtStyle.isEmpty() ? QStringLiteral("Fusion") : cfg.qtStyle);
    qt6Updates.insert(QStringLiteral("custom_palette"), cfg.themeName == QStringLiteral("adaptive") ? QStringLiteral("true") : QStringLiteral("false"));
    qt6Updates.insert(QStringLiteral("color_scheme_path"), qt6Scheme);
    if (!cfg.iconTheme.isEmpty()) {
        qt6Updates.insert(QStringLiteral("icon_theme"), cfg.iconTheme);
    }
    updateIniKeys(cfgBase + QStringLiteral("/qt6ct/qt6ct.conf"), QStringLiteral("Appearance"), qt6Updates);

    QMap<QString, QString> qt5Updates = qt6Updates;
    qt5Updates.insert(QStringLiteral("color_scheme_path"), qt5Scheme);
    updateIniKeys(cfgBase + QStringLiteral("/qt5ct/qt5ct.conf"), QStringLiteral("Appearance"), qt5Updates);

    // 3. KDE/Breeze platform theme compatibility (~/.config/kdeglobals)
    if (!cfg.iconTheme.isEmpty()) {
        updateIniKeys(cfgBase + QStringLiteral("/kdeglobals"), QStringLiteral("Icons"),
                      {{QStringLiteral("Theme"), cfg.iconTheme}});
    }
    if (!cfg.qtStyle.isEmpty()) {
        updateIniKeys(cfgBase + QStringLiteral("/kdeglobals"), QStringLiteral("KDE"),
                      {{QStringLiteral("widgetStyle"), cfg.qtStyle}});
    }
    if (cfg.themeName == QStringLiteral("adaptive")) {
        writeKdeColorScheme(activePalette);
        updateIniKeys(cfgBase + QStringLiteral("/kdeglobals"), QStringLiteral("General"),
                      {
                          {QStringLiteral("AccentColor"), rgbStr(activePalette.accentStrong)},
                          {QStringLiteral("ColorScheme"), QStringLiteral("LightWM")},
                      });
        updateIniKeys(cfgBase + QStringLiteral("/kdeglobals"), QStringLiteral("Colors:Window"),
                      {
                          {QStringLiteral("BackgroundNormal"), rgbStr(activePalette.background)},
                          {QStringLiteral("BackgroundAlternate"), rgbStr(activePalette.surfaceContainerLow)},
                          {QStringLiteral("ForegroundNormal"), rgbStr(activePalette.textPrimary)},
                      });
        updateIniKeys(cfgBase + QStringLiteral("/kdeglobals"), QStringLiteral("Colors:View"),
                      {
                          {QStringLiteral("BackgroundNormal"), rgbStr(activePalette.surfaceContainerLow)},
                          {QStringLiteral("BackgroundAlternate"), rgbStr(activePalette.surfaceContainer)},
                          {QStringLiteral("ForegroundNormal"), rgbStr(activePalette.textPrimary)},
                      });
        updateIniKeys(cfgBase + QStringLiteral("/kdeglobals"), QStringLiteral("Colors:Button"),
                      {
                          {QStringLiteral("BackgroundNormal"), rgbStr(activePalette.surfaceContainerHigh)},
                          {QStringLiteral("ForegroundNormal"), rgbStr(activePalette.textPrimary)},
                      });
        updateIniKeys(cfgBase + QStringLiteral("/kdeglobals"), QStringLiteral("Colors:Selection"),
                      {
                          {QStringLiteral("BackgroundNormal"), rgbStr(activePalette.accent)},
                          {QStringLiteral("ForegroundNormal"), rgbStr(activePalette.textOnAccent)},
                      });
    }

    // 3b. Pywal export & user color templates
    if (cfg.pywalExportEnabled) {
        if (cfg.adaptiveSource != QStringLiteral("pywal") || cfg.themeName != QStringLiteral("adaptive")) {
            exportPywalFiles(activePalette, true);
        }
        renderUserColorTemplates(activePalette);
    }

    // 4. Default XCursor theme fallback
    if (!cfg.cursorTheme.isEmpty()) {
        updateIniKeys(QDir::homePath() + QStringLiteral("/.icons/default/index.theme"),
                      QStringLiteral("Icon Theme"),
                      {{QStringLiteral("Inherits"), cfg.cursorTheme}});
    }

    // 5. Process & session activation environment
    applyToProcessEnvironment(cfg);

    const auto overrides = environmentOverrides(cfg);
    QStringList setArgs;
    QStringList unsetArgs;
    for (auto it = overrides.constBegin(); it != overrides.constEnd(); ++it) {
        if (it.value().isEmpty()) {
            unsetArgs.append(it.key());
        } else {
            setArgs.append(it.key() + QLatin1Char('=') + it.value());
        }
    }

    if (!setArgs.isEmpty()) {
        if (!QStandardPaths::findExecutable(QStringLiteral("dbus-update-activation-environment")).isEmpty()) {
            QStringList dbusArgs{QStringLiteral("--systemd")};
            dbusArgs.append(setArgs);
            QProcess::startDetached(QStringLiteral("dbus-update-activation-environment"), dbusArgs);
        }
        if (!QStandardPaths::findExecutable(QStringLiteral("systemctl")).isEmpty()) {
            QStringList sysArgs{QStringLiteral("--user"), QStringLiteral("set-environment")};
            sysArgs.append(setArgs);
            QProcess::startDetached(QStringLiteral("systemctl"), sysArgs);
        }
    }
    if (!unsetArgs.isEmpty() && !QStandardPaths::findExecutable(QStringLiteral("systemctl")).isEmpty()) {
        QStringList sysUnset{QStringLiteral("--user"), QStringLiteral("unset-environment")};
        sysUnset.append(unsetArgs);
        QProcess::startDetached(QStringLiteral("systemctl"), sysUnset);
    }
}

void ToolkitTheme::resetAdaptiveAccent() {
    setGsetting(QStringLiteral("accent-color"), QStringLiteral("blue"));
}

} // namespace lightwm

#include "core/Config.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace lightwm {

QList<ShortcutEntry> ConfigData::defaultShortcuts() {
    return {
        {QStringLiteral("spawn_terminal"), QStringLiteral("Super"), QStringLiteral("q"), {}},
        {QStringLiteral("toggle_launcher"), QStringLiteral("Super"), QStringLiteral("r"), {}},
        {QStringLiteral("close_focused"), QStringLiteral("Super"), QStringLiteral("c"), {}},
        {QStringLiteral("toggle_float"), QStringLiteral("Super"), QStringLiteral("v"), {}},
        {QStringLiteral("toggle_fullscreen"), QStringLiteral("Super"), QStringLiteral("f"), {}},
        {QStringLiteral("focus_left"), QStringLiteral("Super"), QStringLiteral("h"), {}},
        {QStringLiteral("focus_down"), QStringLiteral("Super"), QStringLiteral("j"), {}},
        {QStringLiteral("focus_up"), QStringLiteral("Super"), QStringLiteral("k"), {}},
        {QStringLiteral("focus_right"), QStringLiteral("Super"), QStringLiteral("l"), {}},
        {QStringLiteral("cycle_focus"), QStringLiteral("Super"), QStringLiteral("Tab"), {}},
        {QStringLiteral("cycle_focus_prev"), QStringLiteral("Super+Shift"), QStringLiteral("Tab"), {}},
        {QStringLiteral("lock_screen"), QStringLiteral("Super+Shift"), QStringLiteral("l"), {}},
        {QStringLiteral("screenshot"), QString(), QStringLiteral("Print"), {}},
        {QStringLiteral("audio_raise"), QString(), QStringLiteral("XF86AudioRaiseVolume"), {}},
        {QStringLiteral("audio_lower"), QString(), QStringLiteral("XF86AudioLowerVolume"), {}},
        {QStringLiteral("audio_mute"), QString(), QStringLiteral("XF86AudioMute"), {}},
        {QStringLiteral("brightness_up"), QString(), QStringLiteral("XF86MonBrightnessUp"), {}},
        {QStringLiteral("brightness_down"), QString(), QStringLiteral("XF86MonBrightnessDown"), {}},
    };
}

QString ConfigStore::configFilePath() {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return base + QStringLiteral("/lightwm/config.json");
}

ConfigData ConfigStore::load() {
    ConfigData cfg;
    QFile file(configFilePath());
    if (!file.exists()) {
        save(cfg);
        return cfg;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return cfg;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        return cfg;
    }

    const QJsonObject root = doc.object();
    cfg.themeName = root.value(QStringLiteral("theme")).toString(cfg.themeName);
    cfg.adaptiveThemeTone = root.value(QStringLiteral("adaptiveThemeTone")).toString(cfg.adaptiveThemeTone).trimmed();
    if (cfg.adaptiveThemeTone != QStringLiteral("dark") &&
        cfg.adaptiveThemeTone != QStringLiteral("light") &&
        cfg.adaptiveThemeTone != QStringLiteral("auto")) {
        cfg.adaptiveThemeTone = QStringLiteral("auto");
    }
    const QString src = root.value(QStringLiteral("adaptiveSource")).toString(cfg.adaptiveSource).trimmed();
    cfg.adaptiveSource = (src == QStringLiteral("pywal")) ? QStringLiteral("pywal") : QStringLiteral("native");
    const QString var = root.value(QStringLiteral("m3Variant")).toString(cfg.m3Variant).trimmed();
    if (var == QStringLiteral("expressive") || var == QStringLiteral("tonal_spot") ||
        var == QStringLiteral("fidelity") || var == QStringLiteral("monochrome")) {
        cfg.m3Variant = var;
    }
    cfg.pywalExportEnabled = root.value(QStringLiteral("pywalExportEnabled")).toBool(cfg.pywalExportEnabled);
    cfg.adaptiveCustomSample = root.value(QStringLiteral("adaptiveCustomSample")).toBool(cfg.adaptiveCustomSample);
    cfg.adaptiveSampleX = qBound(0.0, root.value(QStringLiteral("adaptiveSampleX")).toDouble(cfg.adaptiveSampleX), 1.0);
    cfg.adaptiveSampleY = qBound(0.0, root.value(QStringLiteral("adaptiveSampleY")).toDouble(cfg.adaptiveSampleY), 1.0);
    cfg.gapsInner = root.value(QStringLiteral("gapsInner")).toInt(cfg.gapsInner);
    cfg.gapsOuter = root.value(QStringLiteral("gapsOuter")).toInt(cfg.gapsOuter);
    cfg.borderWidth = root.value(QStringLiteral("borderWidth")).toInt(cfg.borderWidth);
    cfg.cornerRadius = root.value(QStringLiteral("cornerRadius")).toInt(cfg.cornerRadius);
    cfg.fontFamily = root.value(QStringLiteral("fontFamily")).toString(cfg.fontFamily);
    cfg.iconFontFamily = root.value(QStringLiteral("iconFontFamily")).toString(cfg.iconFontFamily);
    cfg.barHeight = root.value(QStringLiteral("barHeight")).toInt(cfg.barHeight);
    cfg.barFloating = root.value(QStringLiteral("barFloating")).toBool(cfg.barFloating);
    cfg.wallpaperPath = root.value(QStringLiteral("wallpaperPath")).toString(cfg.wallpaperPath);
    cfg.wallpaperMode = root.value(QStringLiteral("wallpaperMode")).toString(cfg.wallpaperMode);
    cfg.blurEnabled = root.value(QStringLiteral("blurEnabled")).toBool(cfg.blurEnabled);
    cfg.blurStrength = qBound(0, root.value(QStringLiteral("blurStrength")).toInt(cfg.blurStrength), 64);
    cfg.glassOpacity = qBound(0.15, root.value(QStringLiteral("glassOpacity")).toDouble(cfg.glassOpacity), 0.95);
    cfg.activeWindowOpacity = qBound(0.20, root.value(QStringLiteral("activeWindowOpacity")).toDouble(cfg.activeWindowOpacity), 1.0);
    cfg.inactiveWindowOpacity = qBound(0.20, root.value(QStringLiteral("inactiveWindowOpacity")).toDouble(cfg.inactiveWindowOpacity), 1.0);
    cfg.terminalOpacity = qBound(0.20, root.value(QStringLiteral("terminalOpacity")).toDouble(cfg.terminalOpacity), 1.0);
    cfg.windowBlurEnabled = root.value(QStringLiteral("windowBlurEnabled")).toBool(cfg.windowBlurEnabled);
    cfg.preferIntegerScaling =
        root.value(QStringLiteral("preferIntegerScaling")).toBool(cfg.preferIntegerScaling);
    cfg.windowBlurPasses = qBound(1, root.value(QStringLiteral("windowBlurPasses")).toInt(cfg.windowBlurPasses), 5);
    cfg.customShaderName = root.value(QStringLiteral("customShaderName")).toString(cfg.customShaderName).trimmed();
    cfg.liquidGlassStrength = qBound(0.0, root.value(QStringLiteral("liquidGlassStrength")).toDouble(cfg.liquidGlassStrength), 1.5);
    cfg.windowAnimationsEnabled = root.value(QStringLiteral("windowAnimationsEnabled")).toBool(cfg.windowAnimationsEnabled);
    cfg.windowAnimDurationMs = qBound(80, root.value(QStringLiteral("windowAnimDurationMs")).toInt(cfg.windowAnimDurationMs), 800);
    cfg.windowAnimCurve = root.value(QStringLiteral("windowAnimCurve")).toString(cfg.windowAnimCurve).trimmed();
    if (cfg.windowAnimCurve.isEmpty()) cfg.windowAnimCurve = QStringLiteral("ease-in");

    cfg.workspaceCount = qBound(1, root.value(QStringLiteral("workspaceCount")).toInt(cfg.workspaceCount), 12);
    cfg.dwindleSplitRatio = qBound(0.2, root.value(QStringLiteral("dwindleSplitRatio")).toDouble(cfg.dwindleSplitRatio), 0.8);
    cfg.focusFollowsMouse = root.value(QStringLiteral("focusFollowsMouse")).toBool(cfg.focusFollowsMouse);
    cfg.cursorFollowsFocus = root.value(QStringLiteral("cursorFollowsFocus")).toBool(cfg.cursorFollowsFocus);

    cfg.keyboardLayouts = root.value(QStringLiteral("keyboardLayouts")).toString(cfg.keyboardLayouts);
    cfg.keyboardOptions = root.value(QStringLiteral("keyboardOptions")).toString(cfg.keyboardOptions);
    cfg.tapToClick = root.value(QStringLiteral("tapToClick")).toBool(cfg.tapToClick);
    cfg.naturalScroll = root.value(QStringLiteral("naturalScroll")).toBool(cfg.naturalScroll);
    cfg.pointerSpeed = qBound(-1.0, root.value(QStringLiteral("pointerSpeed")).toDouble(cfg.pointerSpeed), 1.0);
    cfg.trackpointSpeed = qBound(-1.0, root.value(QStringLiteral("trackpointSpeed")).toDouble(cfg.trackpointSpeed), 1.0);
    const QString tpProfile = root.value(QStringLiteral("trackpointAccelProfile")).toString(cfg.trackpointAccelProfile);
    cfg.trackpointAccelProfile = (tpProfile == QStringLiteral("flat")) ? QStringLiteral("flat") : QStringLiteral("adaptive");
    cfg.trackpointNaturalScroll = root.value(QStringLiteral("trackpointNaturalScroll")).toBool(cfg.trackpointNaturalScroll);
    cfg.trackpointMiddleButtonScroll = root.value(QStringLiteral("trackpointMiddleButtonScroll")).toBool(cfg.trackpointMiddleButtonScroll);

    cfg.terminal = root.value(QStringLiteral("terminal")).toString(cfg.terminal);

    const QJsonValue scalesVal = root.value(QStringLiteral("outputScales"));
    if (scalesVal.isObject()) {
        const QJsonObject scalesObj = scalesVal.toObject();
        for (auto it = scalesObj.constBegin(); it != scalesObj.constEnd(); ++it) {
            if (!it.key().isEmpty() && it.value().isDouble()) {
                const double s = it.value().toDouble(1.0);
                if (s > 0.0) {
                    cfg.outputScales.insert(it.key(), qBound(0.5, s, 4.0));
                }
            }
        }
    }

    const QString defaultScheme = (cfg.themeName == QStringLiteral("cream"))
        ? QStringLiteral("prefer-light")
        : QStringLiteral("prefer-dark");
    cfg.colorScheme = root.value(QStringLiteral("colorScheme")).toString(defaultScheme);
    cfg.gtkTheme = root.value(QStringLiteral("gtkTheme")).toString();
    cfg.iconTheme = root.value(QStringLiteral("iconTheme")).toString();
    cfg.cursorTheme = root.value(QStringLiteral("cursorTheme")).toString();
    cfg.cursorSize = qBound(16, root.value(QStringLiteral("cursorSize")).toInt(cfg.cursorSize), 64);
    cfg.qtPlatformTheme = root.value(QStringLiteral("qtPlatformTheme")).toString(cfg.qtPlatformTheme);
    cfg.qtStyle = root.value(QStringLiteral("qtStyle")).toString();

    const QJsonValue scVal = root.value(QStringLiteral("shortcuts"));
    if (scVal.isArray()) {
        for (const QJsonValue& v : scVal.toArray()) {
            if (!v.isObject()) continue;
            const QJsonObject o = v.toObject();
            ShortcutEntry entry;
            entry.action = o.value(QStringLiteral("action")).toString();
            entry.mods = o.value(QStringLiteral("mods")).toString();
            entry.key = o.value(QStringLiteral("key")).toString();
            entry.command = o.value(QStringLiteral("command")).toString();
            if (!entry.action.isEmpty() && !entry.key.isEmpty()) {
                cfg.shortcuts.append(entry);
            }
        }
        // Backfill newly introduced built-in actions into existing user shortcut lists.
        for (const ShortcutEntry& def : ConfigData::defaultShortcuts()) {
            bool found = false;
            for (const ShortcutEntry& existing : cfg.shortcuts) {
                if (existing.action == def.action) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                cfg.shortcuts.append(def);
            }
        }
    } else {
        cfg.shortcuts = ConfigData::defaultShortcuts();
    }
    return cfg;
}

bool ConfigStore::save(const ConfigData& cfg) {
    const QString path = configFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    QJsonObject root;
    root.insert(QStringLiteral("theme"), cfg.themeName);
    root.insert(QStringLiteral("adaptiveThemeTone"), cfg.adaptiveThemeTone);
    root.insert(QStringLiteral("adaptiveSource"), cfg.adaptiveSource);
    root.insert(QStringLiteral("m3Variant"), cfg.m3Variant);
    root.insert(QStringLiteral("pywalExportEnabled"), cfg.pywalExportEnabled);
    root.insert(QStringLiteral("adaptiveCustomSample"), cfg.adaptiveCustomSample);
    root.insert(QStringLiteral("adaptiveSampleX"), qBound(0.0, cfg.adaptiveSampleX, 1.0));
    root.insert(QStringLiteral("adaptiveSampleY"), qBound(0.0, cfg.adaptiveSampleY, 1.0));
    root.insert(QStringLiteral("gapsInner"), cfg.gapsInner);
    root.insert(QStringLiteral("gapsOuter"), cfg.gapsOuter);
    root.insert(QStringLiteral("borderWidth"), cfg.borderWidth);
    root.insert(QStringLiteral("cornerRadius"), cfg.cornerRadius);
    root.insert(QStringLiteral("fontFamily"), cfg.fontFamily);
    root.insert(QStringLiteral("iconFontFamily"), cfg.iconFontFamily);
    root.insert(QStringLiteral("barHeight"), cfg.barHeight);
    root.insert(QStringLiteral("barFloating"), cfg.barFloating);
    root.insert(QStringLiteral("wallpaperPath"), cfg.wallpaperPath);
    root.insert(QStringLiteral("wallpaperMode"), cfg.wallpaperMode);
    root.insert(QStringLiteral("blurEnabled"), cfg.blurEnabled);
    root.insert(QStringLiteral("blurStrength"), cfg.blurStrength);
    root.insert(QStringLiteral("glassOpacity"), cfg.glassOpacity);
    root.insert(QStringLiteral("activeWindowOpacity"), cfg.activeWindowOpacity);
    root.insert(QStringLiteral("inactiveWindowOpacity"), cfg.inactiveWindowOpacity);
    root.insert(QStringLiteral("terminalOpacity"), cfg.terminalOpacity);
    root.insert(QStringLiteral("windowBlurEnabled"), cfg.windowBlurEnabled);
    root.insert(QStringLiteral("preferIntegerScaling"), cfg.preferIntegerScaling);
    root.insert(QStringLiteral("windowBlurPasses"), cfg.windowBlurPasses);
    root.insert(QStringLiteral("customShaderName"), cfg.customShaderName);
    root.insert(QStringLiteral("liquidGlassStrength"), cfg.liquidGlassStrength);
    root.insert(QStringLiteral("windowAnimationsEnabled"), cfg.windowAnimationsEnabled);
    root.insert(QStringLiteral("windowAnimDurationMs"), cfg.windowAnimDurationMs);
    root.insert(QStringLiteral("windowAnimCurve"), cfg.windowAnimCurve);

    root.insert(QStringLiteral("workspaceCount"), cfg.workspaceCount);
    root.insert(QStringLiteral("dwindleSplitRatio"), cfg.dwindleSplitRatio);
    root.insert(QStringLiteral("focusFollowsMouse"), cfg.focusFollowsMouse);
    root.insert(QStringLiteral("cursorFollowsFocus"), cfg.cursorFollowsFocus);

    root.insert(QStringLiteral("keyboardLayouts"), cfg.keyboardLayouts);
    root.insert(QStringLiteral("keyboardOptions"), cfg.keyboardOptions);
    root.insert(QStringLiteral("tapToClick"), cfg.tapToClick);
    root.insert(QStringLiteral("naturalScroll"), cfg.naturalScroll);
    root.insert(QStringLiteral("pointerSpeed"), cfg.pointerSpeed);
    root.insert(QStringLiteral("trackpointSpeed"), cfg.trackpointSpeed);
    root.insert(QStringLiteral("trackpointAccelProfile"), cfg.trackpointAccelProfile);
    root.insert(QStringLiteral("trackpointNaturalScroll"), cfg.trackpointNaturalScroll);
    root.insert(QStringLiteral("trackpointMiddleButtonScroll"), cfg.trackpointMiddleButtonScroll);

    root.insert(QStringLiteral("terminal"), cfg.terminal);

    QJsonObject scalesObj;
    for (auto it = cfg.outputScales.constBegin(); it != cfg.outputScales.constEnd(); ++it) {
        if (!it.key().isEmpty() && it.value() > 0.0) {
            scalesObj.insert(it.key(), qBound(0.5, it.value(), 4.0));
        }
    }
    root.insert(QStringLiteral("outputScales"), scalesObj);

    root.insert(QStringLiteral("colorScheme"), cfg.colorScheme);
    root.insert(QStringLiteral("gtkTheme"), cfg.gtkTheme);
    root.insert(QStringLiteral("iconTheme"), cfg.iconTheme);
    root.insert(QStringLiteral("cursorTheme"), cfg.cursorTheme);
    root.insert(QStringLiteral("cursorSize"), cfg.cursorSize);
    root.insert(QStringLiteral("qtPlatformTheme"), cfg.qtPlatformTheme);
    root.insert(QStringLiteral("qtStyle"), cfg.qtStyle);

    QJsonArray scArr;
    const QList<ShortcutEntry>& shortcutsToSave = cfg.shortcuts.isEmpty()
        ? ConfigData::defaultShortcuts()
        : cfg.shortcuts;
    for (const ShortcutEntry& entry : shortcutsToSave) {
        QJsonObject o;
        o.insert(QStringLiteral("action"), entry.action);
        o.insert(QStringLiteral("mods"), entry.mods);
        o.insert(QStringLiteral("key"), entry.key);
        if (!entry.command.isEmpty()) {
            o.insert(QStringLiteral("command"), entry.command);
        }
        scArr.append(o);
    }
    root.insert(QStringLiteral("shortcuts"), scArr);

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

} // namespace lightwm

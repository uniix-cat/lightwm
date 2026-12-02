#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace lightwm {

struct ShortcutEntry {
    QString action;  // e.g. "spawn_terminal", "close_focused", ..., "custom"
    QString mods;    // e.g. "Super", "Super+Shift", "Ctrl+Alt", ""
    QString key;     // XKB keysym name, e.g. "q", "Return", "Print"
    QString command; // shell command when action == "custom"
};

struct ConfigData {
    // Appearance & theming
    QString themeName = QStringLiteral("pine"); // "cream", "pine", or "adaptive"
    QString adaptiveThemeTone = QStringLiteral("auto"); // "auto", "dark", "light"
    QString adaptiveSource = QStringLiteral("native");  // "native" (M3 OKLCh) or "pywal" (~/.cache/wal/colors.json)
    QString m3Variant = QStringLiteral("expressive");   // "expressive", "tonal_spot", "fidelity", "monochrome"
    bool pywalExportEnabled = true;                     // export active palette to ~/.cache/wal/* + live PTY OSC
    bool adaptiveCustomSample = false;
    double adaptiveSampleX = 0.5;
    double adaptiveSampleY = 0.5;
    int gapsInner = 8;
    int gapsOuter = 12;
    int borderWidth = 2;
    int cornerRadius = 12;
    QString fontFamily = QStringLiteral("Sans");
    QString iconFontFamily = QStringLiteral("JetBrainsMono Nerd Font Propo");
    int barHeight = 36;
    bool barFloating = false;
    QString wallpaperPath;
    QString wallpaperMode = QStringLiteral("fill"); // "fill", "fit", "stretch", "center"
    bool blurEnabled = true;
    int blurStrength = 48;     // 0..64 (MultiEffect.blurMax)
    double glassOpacity = 0.50; // 0.15..0.95
    double activeWindowOpacity = 1.00;   // 0.20..1.00
    double inactiveWindowOpacity = 0.90; // 0.20..1.00
    double terminalOpacity = 0.88;       // 0.20..1.00
    bool windowBlurEnabled = true;       // Compositor Dual-Kawase blur behind windows
    bool preferIntegerScaling = true;    // Render clients at ceil(scale) and downscale (crisper fractional text)
    int windowBlurPasses = 3;            // 1..5 Kawase pyramid passes
    QString customShaderName = QStringLiteral("liquid_glass"); // "none", "liquid_glass", "frosted", or ~/.config/lightwm/shaders/<name>.frag
    double liquidGlassStrength = 0.65;   // 0.0..1.5 effect intensity uniform
    bool windowAnimationsEnabled = true;
    int windowAnimDurationMs = 260;      // 80..800 ms open/close duration
    QString windowAnimCurve = QStringLiteral("ease-in"); // "ease-in", "ease-in-quint", "ease-out", "ease-in-out", "linear", or "x1,y1,x2,y2"

    // Workspaces & tiling
    int workspaceCount = 9;
    double dwindleSplitRatio = 0.5;
    bool focusFollowsMouse = false;
    bool cursorFollowsFocus = false;

    // Input & keyboard
    QString keyboardLayouts = QStringLiteral("us,ru");
    QString keyboardOptions = QStringLiteral("grp:alt_shift_toggle");
    bool tapToClick = true;
    bool naturalScroll = true;
    double pointerSpeed = 0.0; // [-1.0, 1.0]
    double trackpointSpeed = 0.0; // [-1.0, 1.0]
    QString trackpointAccelProfile = QStringLiteral("adaptive"); // "adaptive", "flat"
    bool trackpointNaturalScroll = false;
    bool trackpointMiddleButtonScroll = true;

    // Applications
    QString terminal = QStringLiteral("foot");

    // Shortcuts
    QList<ShortcutEntry> shortcuts;

    static QList<ShortcutEntry> defaultShortcuts();

    // Displays (per-output fractional scale, keyed by output name e.g. "eDP-1")
    QMap<QString, double> outputScales;

    // Qt & GTK toolkit theming
    QString colorScheme = QStringLiteral("prefer-dark"); // "prefer-dark", "prefer-light", "default"
    QString gtkTheme;
    QString iconTheme;
    QString cursorTheme;
    int cursorSize = 24;
    QString qtPlatformTheme = QStringLiteral("auto"); // "auto", "gtk3", "qt6ct", "kde", "xdgdesktopportal"
    QString qtStyle;                                  // empty = platform default, or "Fusion", "Breeze", etc.
};

class ConfigStore {
public:
    static QString configFilePath();
    static ConfigData load();
    static bool save(const ConfigData& data);
};

} // namespace lightwm

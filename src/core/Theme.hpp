#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>
#include <array>
#include <cstdint>

namespace lightwm {

struct ConfigData;

struct Rgba32 {
    uint32_t r = 0;
    uint32_t g = 0;
    uint32_t b = 0;
    uint32_t a = 0xffffffffu;
};

struct ThemePalette {
    QString id;
    QString displayName;
    bool isDark = true;

    QColor background;
    QColor surface;
    QColor surfaceElevated;
    QColor accent;
    QColor accentStrong;
    QColor textPrimary;
    QColor textSecondary;
    QColor textOnAccent;
    QColor borderInactive;
    QColor borderActive;
    QColor danger;

    // Material 3 Expressive tonal roles
    QColor primaryContainer;
    QColor onPrimaryContainer;
    QColor secondary;
    QColor onSecondary;
    QColor secondaryContainer;
    QColor onSecondaryContainer;
    QColor tertiary;
    QColor onTertiary;
    QColor tertiaryContainer;
    QColor onTertiaryContainer;
    QColor surfaceContainerLowest;
    QColor surfaceContainerLow;
    QColor surfaceContainer;
    QColor surfaceContainerHigh;
    QColor surfaceContainerHighest;
    QColor outline;
    QColor outlineVariant;
    QColor errorContainer;
    QColor onErrorContainer;
    std::array<QColor, 16> terminalColors{};
};

ThemePalette paletteForName(const QString& name);
ThemePalette paletteForConfig(const ConfigData& cfg);
QString effectiveColorScheme(const ConfigData& cfg);
Rgba32 toPremultipliedWaylandRgba(const QColor& c);

class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString themeId READ themeId WRITE setThemeId NOTIFY changed)
    Q_PROPERTY(QString displayName READ displayName NOTIFY changed)
    Q_PROPERTY(bool isDark READ isDark NOTIFY changed)

    Q_PROPERTY(QColor background READ background NOTIFY changed)
    Q_PROPERTY(QColor surface READ surface NOTIFY changed)
    Q_PROPERTY(QColor surfaceElevated READ surfaceElevated NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(QColor accentStrong READ accentStrong NOTIFY changed)
    Q_PROPERTY(QColor textPrimary READ textPrimary NOTIFY changed)
    Q_PROPERTY(QColor textSecondary READ textSecondary NOTIFY changed)
    Q_PROPERTY(QColor textOnAccent READ textOnAccent NOTIFY changed)
    Q_PROPERTY(QColor borderInactive READ borderInactive NOTIFY changed)
    Q_PROPERTY(QColor borderActive READ borderActive NOTIFY changed)
    Q_PROPERTY(QColor danger READ danger NOTIFY changed)

    // Material 3 Expressive roles for QML
    Q_PROPERTY(QColor primary READ accent NOTIFY changed)
    Q_PROPERTY(QColor onPrimary READ textOnAccent NOTIFY changed)
    Q_PROPERTY(QColor primaryContainer READ primaryContainer NOTIFY changed)
    Q_PROPERTY(QColor onPrimaryContainer READ onPrimaryContainer NOTIFY changed)
    Q_PROPERTY(QColor secondary READ secondary NOTIFY changed)
    Q_PROPERTY(QColor onSecondary READ onSecondary NOTIFY changed)
    Q_PROPERTY(QColor secondaryContainer READ secondaryContainer NOTIFY changed)
    Q_PROPERTY(QColor onSecondaryContainer READ onSecondaryContainer NOTIFY changed)
    Q_PROPERTY(QColor tertiary READ tertiary NOTIFY changed)
    Q_PROPERTY(QColor onTertiary READ onTertiary NOTIFY changed)
    Q_PROPERTY(QColor tertiaryContainer READ tertiaryContainer NOTIFY changed)
    Q_PROPERTY(QColor onTertiaryContainer READ onTertiaryContainer NOTIFY changed)
    Q_PROPERTY(QColor surfaceContainerLowest READ surfaceContainerLowest NOTIFY changed)
    Q_PROPERTY(QColor surfaceContainerLow READ surfaceContainerLow NOTIFY changed)
    Q_PROPERTY(QColor surfaceContainer READ surfaceContainer NOTIFY changed)
    Q_PROPERTY(QColor surfaceContainerHigh READ surfaceContainerHigh NOTIFY changed)
    Q_PROPERTY(QColor surfaceContainerHighest READ surfaceContainerHighest NOTIFY changed)
    Q_PROPERTY(QColor outline READ outline NOTIFY changed)
    Q_PROPERTY(QColor outlineVariant READ outlineVariant NOTIFY changed)
    Q_PROPERTY(QColor errorContainer READ errorContainer NOTIFY changed)
    Q_PROPERTY(QColor onErrorContainer READ onErrorContainer NOTIFY changed)

    Q_PROPERTY(int radius READ radius WRITE setRadius NOTIFY changed)
    Q_PROPERTY(int gapsInner READ gapsInner WRITE setGapsInner NOTIFY changed)
    Q_PROPERTY(int barHeight READ barHeight WRITE setBarHeight NOTIFY changed)
    Q_PROPERTY(bool barFloating READ barFloating NOTIFY changed)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY changed)
    Q_PROPERTY(QString iconFontFamily READ iconFontFamily NOTIFY changed)
    Q_PROPERTY(QString wallpaperPath READ wallpaperPath NOTIFY changed)
    Q_PROPERTY(QString wallpaperMode READ wallpaperMode NOTIFY changed)
    Q_PROPERTY(bool blurEnabled READ blurEnabled NOTIFY changed)
    Q_PROPERTY(int blurStrength READ blurStrength NOTIFY changed)
    Q_PROPERTY(double glassOpacity READ glassOpacity NOTIFY changed)

public:
    explicit Theme(QObject* parent = nullptr);

    QString themeId() const { return m_palette.id; }
    void setThemeId(const QString& id);

    QString displayName() const { return m_palette.displayName; }
    bool isDark() const { return m_palette.isDark; }

    QColor background() const { return m_palette.background; }
    QColor surface() const { return m_palette.surface; }
    QColor surfaceElevated() const { return m_palette.surfaceElevated; }
    QColor accent() const { return m_palette.accent; }
    QColor accentStrong() const { return m_palette.accentStrong; }
    QColor textPrimary() const { return m_palette.textPrimary; }
    QColor textSecondary() const { return m_palette.textSecondary; }
    QColor textOnAccent() const { return m_palette.textOnAccent; }
    QColor borderInactive() const { return m_palette.borderInactive; }
    QColor borderActive() const { return m_palette.borderActive; }
    QColor danger() const { return m_palette.danger; }

    QColor primaryContainer() const { return m_palette.primaryContainer; }
    QColor onPrimaryContainer() const { return m_palette.onPrimaryContainer; }
    QColor secondary() const { return m_palette.secondary; }
    QColor onSecondary() const { return m_palette.onSecondary; }
    QColor secondaryContainer() const { return m_palette.secondaryContainer; }
    QColor onSecondaryContainer() const { return m_palette.onSecondaryContainer; }
    QColor tertiary() const { return m_palette.tertiary; }
    QColor onTertiary() const { return m_palette.onTertiary; }
    QColor tertiaryContainer() const { return m_palette.tertiaryContainer; }
    QColor onTertiaryContainer() const { return m_palette.onTertiaryContainer; }
    QColor surfaceContainerLowest() const { return m_palette.surfaceContainerLowest; }
    QColor surfaceContainerLow() const { return m_palette.surfaceContainerLow; }
    QColor surfaceContainer() const { return m_palette.surfaceContainer; }
    QColor surfaceContainerHigh() const { return m_palette.surfaceContainerHigh; }
    QColor surfaceContainerHighest() const { return m_palette.surfaceContainerHighest; }
    QColor outline() const { return m_palette.outline; }
    QColor outlineVariant() const { return m_palette.outlineVariant; }
    QColor errorContainer() const { return m_palette.errorContainer; }
    QColor onErrorContainer() const { return m_palette.onErrorContainer; }

    int radius() const { return m_radius; }
    void setRadius(int radius);

    int gapsInner() const { return m_gapsInner; }
    void setGapsInner(int gaps);

    int barHeight() const { return m_barHeight; }
    void setBarHeight(int height);

    bool barFloating() const { return m_barFloating; }

    QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString& family);

    QString iconFontFamily() const { return m_iconFontFamily; }

    QString wallpaperPath() const { return m_wallpaperPath; }
    QString wallpaperMode() const { return m_wallpaperMode; }
    bool blurEnabled() const { return m_blurEnabled; }
    int blurStrength() const { return m_blurStrength; }
    double glassOpacity() const { return m_glassOpacity; }

    Q_INVOKABLE void reloadFromConfig();

signals:
    void changed();

private:
    QFileSystemWatcher m_watcher;
    QTimer m_reloadDebounce;
    ThemePalette m_palette;
    int m_radius = 12;
    int m_gapsInner = 8;
    int m_barHeight = 36;
    bool m_barFloating = false;
    QString m_fontFamily = QStringLiteral("Sans");
    QString m_iconFontFamily = QStringLiteral("JetBrainsMono Nerd Font Propo");
    QString m_wallpaperPath;
    QString m_wallpaperMode = QStringLiteral("fill");
    bool m_blurEnabled = true;
    int m_blurStrength = 48;
    double m_glassOpacity = 0.50;
};

} // namespace lightwm

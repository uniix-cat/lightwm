#pragma once

#include "core/Config.hpp"
#include <QColor>
#include <QLocalSocket>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

namespace lightwm::settings {

class SettingsBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString themeName READ themeName WRITE setThemeName NOTIFY changed)
    Q_PROPERTY(QString adaptiveThemeTone READ adaptiveThemeTone WRITE setAdaptiveThemeTone NOTIFY changed)
    Q_PROPERTY(QString adaptiveSource READ adaptiveSource WRITE setAdaptiveSource NOTIFY changed)
    Q_PROPERTY(QString m3Variant READ m3Variant WRITE setM3Variant NOTIFY changed)
    Q_PROPERTY(bool pywalExportEnabled READ pywalExportEnabled WRITE setPywalExportEnabled NOTIFY changed)
    Q_PROPERTY(bool pywalAvailable READ pywalAvailable NOTIFY changed)
    Q_PROPERTY(bool adaptiveCustomSample READ adaptiveCustomSample NOTIFY changed)
    Q_PROPERTY(double adaptiveSampleX READ adaptiveSampleX NOTIFY changed)
    Q_PROPERTY(double adaptiveSampleY READ adaptiveSampleY NOTIFY changed)
    Q_PROPERTY(QColor adaptivePreviewBg READ adaptivePreviewBg NOTIFY changed)
    Q_PROPERTY(QColor adaptivePreviewSurface READ adaptivePreviewSurface NOTIFY changed)
    Q_PROPERTY(QColor adaptivePreviewAccent READ adaptivePreviewAccent NOTIFY changed)
    Q_PROPERTY(QColor adaptivePreviewAccentStrong READ adaptivePreviewAccentStrong NOTIFY changed)
    Q_PROPERTY(QColor adaptivePreviewText READ adaptivePreviewText NOTIFY changed)
    Q_PROPERTY(int gapsInner READ gapsInner WRITE setGapsInner NOTIFY changed)
    Q_PROPERTY(int gapsOuter READ gapsOuter WRITE setGapsOuter NOTIFY changed)
    Q_PROPERTY(int borderWidth READ borderWidth WRITE setBorderWidth NOTIFY changed)
    Q_PROPERTY(int cornerRadius READ cornerRadius WRITE setCornerRadius NOTIFY changed)
    Q_PROPERTY(bool barFloating READ barFloating WRITE setBarFloating NOTIFY changed)
    Q_PROPERTY(int workspaceCount READ workspaceCount WRITE setWorkspaceCount NOTIFY changed)
    Q_PROPERTY(QString keyboardLayouts READ keyboardLayouts WRITE setKeyboardLayouts NOTIFY changed)
    Q_PROPERTY(QString keyboardOptions READ keyboardOptions WRITE setKeyboardOptions NOTIFY changed)
    Q_PROPERTY(bool tapToClick READ tapToClick WRITE setTapToClick NOTIFY changed)
    Q_PROPERTY(bool naturalScroll READ naturalScroll WRITE setNaturalScroll NOTIFY changed)
    Q_PROPERTY(double pointerSpeed READ pointerSpeed WRITE setPointerSpeed NOTIFY changed)
    Q_PROPERTY(double trackpointSpeed READ trackpointSpeed WRITE setTrackpointSpeed NOTIFY changed)
    Q_PROPERTY(QString trackpointAccelProfile READ trackpointAccelProfile WRITE setTrackpointAccelProfile NOTIFY changed)
    Q_PROPERTY(bool trackpointNaturalScroll READ trackpointNaturalScroll WRITE setTrackpointNaturalScroll NOTIFY changed)
    Q_PROPERTY(bool trackpointMiddleButtonScroll READ trackpointMiddleButtonScroll WRITE setTrackpointMiddleButtonScroll NOTIFY changed)
    Q_PROPERTY(QString terminal READ terminal WRITE setTerminal NOTIFY changed)
    Q_PROPERTY(QStringList availableTerminals READ availableTerminals CONSTANT)
    Q_PROPERTY(QString wallpaperPath READ wallpaperPath WRITE setWallpaperPath NOTIFY changed)
    Q_PROPERTY(QString wallpaperMode READ wallpaperMode WRITE setWallpaperMode NOTIFY changed)
    Q_PROPERTY(bool blurEnabled READ blurEnabled WRITE setBlurEnabled NOTIFY changed)
    Q_PROPERTY(int blurStrength READ blurStrength WRITE setBlurStrength NOTIFY changed)
    Q_PROPERTY(double glassOpacity READ glassOpacity WRITE setGlassOpacity NOTIFY changed)
    Q_PROPERTY(double activeWindowOpacity READ activeWindowOpacity WRITE setActiveWindowOpacity NOTIFY changed)
    Q_PROPERTY(double inactiveWindowOpacity READ inactiveWindowOpacity WRITE setInactiveWindowOpacity NOTIFY changed)
    Q_PROPERTY(double terminalOpacity READ terminalOpacity WRITE setTerminalOpacity NOTIFY changed)
    Q_PROPERTY(bool windowBlurEnabled READ windowBlurEnabled WRITE setWindowBlurEnabled NOTIFY changed)
    Q_PROPERTY(bool preferIntegerScaling READ preferIntegerScaling WRITE setPreferIntegerScaling NOTIFY changed)
    Q_PROPERTY(int windowBlurPasses READ windowBlurPasses WRITE setWindowBlurPasses NOTIFY changed)
    Q_PROPERTY(QString customShaderName READ customShaderName WRITE setCustomShaderName NOTIFY changed)
    Q_PROPERTY(double liquidGlassStrength READ liquidGlassStrength WRITE setLiquidGlassStrength NOTIFY changed)
    Q_PROPERTY(bool windowAnimationsEnabled READ windowAnimationsEnabled WRITE setWindowAnimationsEnabled NOTIFY changed)
    Q_PROPERTY(int windowAnimDurationMs READ windowAnimDurationMs WRITE setWindowAnimDurationMs NOTIFY changed)
    Q_PROPERTY(QString windowAnimCurve READ windowAnimCurve WRITE setWindowAnimCurve NOTIFY changed)
    Q_PROPERTY(QStringList availableAnimCurves READ availableAnimCurves CONSTANT)
    Q_PROPERTY(bool focusFollowsMouse READ focusFollowsMouse WRITE setFocusFollowsMouse NOTIFY changed)
    Q_PROPERTY(bool cursorFollowsFocus READ cursorFollowsFocus WRITE setCursorFollowsFocus NOTIFY changed)
    Q_PROPERTY(QStringList availableShaders READ availableShaders NOTIFY toolkitListsChanged)
    Q_PROPERTY(QString userShadersDir READ userShadersDir CONSTANT)
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY shortcutsChanged)
    Q_PROPERTY(QString colorScheme READ colorScheme WRITE setColorScheme NOTIFY changed)
    Q_PROPERTY(QString gtkTheme READ gtkTheme WRITE setGtkTheme NOTIFY changed)
    Q_PROPERTY(QString iconTheme READ iconTheme WRITE setIconTheme NOTIFY changed)
    Q_PROPERTY(QString cursorTheme READ cursorTheme WRITE setCursorTheme NOTIFY changed)
    Q_PROPERTY(int cursorSize READ cursorSize WRITE setCursorSize NOTIFY changed)
    Q_PROPERTY(QString qtPlatformTheme READ qtPlatformTheme WRITE setQtPlatformTheme NOTIFY changed)
    Q_PROPERTY(QString qtStyle READ qtStyle WRITE setQtStyle NOTIFY changed)
    Q_PROPERTY(QString resolvedQtPlatformTheme READ resolvedQtPlatformTheme NOTIFY changed)
    Q_PROPERTY(QStringList availableGtkThemes READ availableGtkThemes NOTIFY toolkitListsChanged)
    Q_PROPERTY(QStringList availableIconThemes READ availableIconThemes NOTIFY toolkitListsChanged)
    Q_PROPERTY(QStringList availableCursorThemes READ availableCursorThemes NOTIFY toolkitListsChanged)
    Q_PROPERTY(QStringList availableQtStyles READ availableQtStyles NOTIFY toolkitListsChanged)
    Q_PROPERTY(QStringList availableQtPlatformThemes READ availableQtPlatformThemes NOTIFY toolkitListsChanged)
    Q_PROPERTY(QVariantList displays READ displays NOTIFY displaysChanged)

public:
    explicit SettingsBackend(QObject* parent = nullptr);

    QString themeName() const { return m_cfg.themeName; }
    void setThemeName(const QString& v);

    QString adaptiveThemeTone() const { return m_cfg.adaptiveThemeTone; }
    void setAdaptiveThemeTone(const QString& v);

    QString adaptiveSource() const { return m_cfg.adaptiveSource; }
    void setAdaptiveSource(const QString& v);

    QString m3Variant() const { return m_cfg.m3Variant; }
    void setM3Variant(const QString& v);

    bool pywalExportEnabled() const { return m_cfg.pywalExportEnabled; }
    void setPywalExportEnabled(bool v);

    bool pywalAvailable() const;

    bool adaptiveCustomSample() const { return m_cfg.adaptiveCustomSample; }
    double adaptiveSampleX() const;
    double adaptiveSampleY() const;

    Q_INVOKABLE void previewAdaptiveSamplePoint(double x, double y);
    Q_INVOKABLE void commitAdaptiveSamplePoint(double x, double y);
    Q_INVOKABLE void resetAdaptiveSamplePoint();

    QColor adaptivePreviewBg() const;
    QColor adaptivePreviewSurface() const;
    QColor adaptivePreviewAccent() const;
    QColor adaptivePreviewAccentStrong() const;
    QColor adaptivePreviewText() const;

    int gapsInner() const { return m_cfg.gapsInner; }
    void setGapsInner(int v) { m_cfg.gapsInner = v; applyAndSave(); }

    int gapsOuter() const { return m_cfg.gapsOuter; }
    void setGapsOuter(int v) { m_cfg.gapsOuter = v; applyAndSave(); }

    int borderWidth() const { return m_cfg.borderWidth; }
    void setBorderWidth(int v) { m_cfg.borderWidth = v; applyAndSave(); }

    int cornerRadius() const { return m_cfg.cornerRadius; }
    void setCornerRadius(int v) { m_cfg.cornerRadius = v; applyAndSave(); }

    int workspaceCount() const { return m_cfg.workspaceCount; }
    void setWorkspaceCount(int v) { m_cfg.workspaceCount = v; applyAndSave(); }

    bool focusFollowsMouse() const { return m_cfg.focusFollowsMouse; }
    void setFocusFollowsMouse(bool v) { m_cfg.focusFollowsMouse = v; applyAndSave(); }

    bool cursorFollowsFocus() const { return m_cfg.cursorFollowsFocus; }
    void setCursorFollowsFocus(bool v) { m_cfg.cursorFollowsFocus = v; applyAndSave(); }

    QString keyboardLayouts() const { return m_cfg.keyboardLayouts; }
    void setKeyboardLayouts(const QString& v) { m_cfg.keyboardLayouts = v; applyAndSave(); }

    QString keyboardOptions() const { return m_cfg.keyboardOptions; }
    void setKeyboardOptions(const QString& v) { m_cfg.keyboardOptions = v; applyAndSave(); }

    bool tapToClick() const { return m_cfg.tapToClick; }
    void setTapToClick(bool v) { m_cfg.tapToClick = v; applyAndSave(); }

    bool naturalScroll() const { return m_cfg.naturalScroll; }
    void setNaturalScroll(bool v) { m_cfg.naturalScroll = v; applyAndSave(); }

    double pointerSpeed() const { return m_cfg.pointerSpeed; }
    void setPointerSpeed(double v) { m_cfg.pointerSpeed = qBound(-1.0, v, 1.0); applyAndSave(); }

    bool barFloating() const { return m_cfg.barFloating; }
    void setBarFloating(bool v) { m_cfg.barFloating = v; applyAndSave(); }

    double trackpointSpeed() const { return m_cfg.trackpointSpeed; }
    void setTrackpointSpeed(double v) { m_cfg.trackpointSpeed = qBound(-1.0, v, 1.0); applyAndSave(); }

    QString trackpointAccelProfile() const { return m_cfg.trackpointAccelProfile; }
    void setTrackpointAccelProfile(const QString& v) {
        m_cfg.trackpointAccelProfile = (v == QStringLiteral("flat")) ? QStringLiteral("flat") : QStringLiteral("adaptive");
        applyAndSave();
    }

    bool trackpointNaturalScroll() const { return m_cfg.trackpointNaturalScroll; }
    void setTrackpointNaturalScroll(bool v) { m_cfg.trackpointNaturalScroll = v; applyAndSave(); }

    bool trackpointMiddleButtonScroll() const { return m_cfg.trackpointMiddleButtonScroll; }
    void setTrackpointMiddleButtonScroll(bool v) { m_cfg.trackpointMiddleButtonScroll = v; applyAndSave(); }

    QString terminal() const { return m_cfg.terminal; }
    void setTerminal(const QString& v) { m_cfg.terminal = v.trimmed(); applyAndSave(); }
    QStringList availableTerminals() const;

    QString wallpaperPath() const { return m_cfg.wallpaperPath; }
    void setWallpaperPath(const QString& v);

    QString wallpaperMode() const { return m_cfg.wallpaperMode; }
    void setWallpaperMode(const QString& v) { m_cfg.wallpaperMode = v; applyAndSave(); }

    bool blurEnabled() const { return m_cfg.blurEnabled; }
    void setBlurEnabled(bool v) { m_cfg.blurEnabled = v; applyAndSave(); }

    int blurStrength() const { return m_cfg.blurStrength; }
    void setBlurStrength(int v) { m_cfg.blurStrength = qBound(0, v, 64); applyAndSave(); }

    double glassOpacity() const { return m_cfg.glassOpacity; }
    void setGlassOpacity(double v) { m_cfg.glassOpacity = qBound(0.15, v, 0.95); applyAndSave(); }

    double activeWindowOpacity() const { return m_cfg.activeWindowOpacity; }
    void setActiveWindowOpacity(double v) { m_cfg.activeWindowOpacity = qBound(0.20, v, 1.0); applyAndSave(); }

    double inactiveWindowOpacity() const { return m_cfg.inactiveWindowOpacity; }
    void setInactiveWindowOpacity(double v) { m_cfg.inactiveWindowOpacity = qBound(0.20, v, 1.0); applyAndSave(); }

    double terminalOpacity() const { return m_cfg.terminalOpacity; }
    void setTerminalOpacity(double v) { m_cfg.terminalOpacity = qBound(0.20, v, 1.0); applyAndSave(); }

    bool windowBlurEnabled() const { return m_cfg.windowBlurEnabled; }
    void setWindowBlurEnabled(bool v) { m_cfg.windowBlurEnabled = v; applyAndSave(); }

    bool preferIntegerScaling() const { return m_cfg.preferIntegerScaling; }
    void setPreferIntegerScaling(bool v) { m_cfg.preferIntegerScaling = v; applyAndSave(); }

    int windowBlurPasses() const { return m_cfg.windowBlurPasses; }
    void setWindowBlurPasses(int v) { m_cfg.windowBlurPasses = qBound(1, v, 5); applyAndSave(); }

    QString customShaderName() const { return m_cfg.customShaderName; }
    void setCustomShaderName(const QString& v) { m_cfg.customShaderName = v.trimmed(); applyAndSave(); }

    double liquidGlassStrength() const { return m_cfg.liquidGlassStrength; }
    void setLiquidGlassStrength(double v) { m_cfg.liquidGlassStrength = qBound(0.0, v, 1.5); applyAndSave(); }

    bool windowAnimationsEnabled() const { return m_cfg.windowAnimationsEnabled; }
    void setWindowAnimationsEnabled(bool v) { m_cfg.windowAnimationsEnabled = v; applyAndSave(); }

    int windowAnimDurationMs() const { return m_cfg.windowAnimDurationMs; }
    void setWindowAnimDurationMs(int v) { m_cfg.windowAnimDurationMs = qBound(80, v, 800); applyAndSave(); }

    QString windowAnimCurve() const { return m_cfg.windowAnimCurve; }
    void setWindowAnimCurve(const QString& v) { m_cfg.windowAnimCurve = v.trimmed(); applyAndSave(); }
    QStringList availableAnimCurves() const {
        return {QStringLiteral("ease-in"), QStringLiteral("ease-in-quint"), QStringLiteral("ease-out"),
                QStringLiteral("ease-in-out"), QStringLiteral("linear")};
    }

    QStringList availableShaders() const;
    QString userShadersDir() const;
    Q_INVOKABLE void refreshShaders() { emit toolkitListsChanged(); }

    QVariantList shortcuts() const;
    Q_INVOKABLE void updateShortcut(int index, const QString& mods, const QString& key);
    Q_INVOKABLE void addCustomShortcut(const QString& mods, const QString& key, const QString& command);
    Q_INVOKABLE void removeShortcut(int index);
    Q_INVOKABLE void resetShortcuts();
    Q_INVOKABLE QString formatModifiers(int qtModifiers) const;
    Q_INVOKABLE QString qtKeyToXkbName(int qtKey) const;

    QString colorScheme() const { return m_cfg.colorScheme; }
    void setColorScheme(const QString& v) { m_cfg.colorScheme = v; applyToolkitAndSave(); }

    QString gtkTheme() const { return m_cfg.gtkTheme; }
    void setGtkTheme(const QString& v) { m_cfg.gtkTheme = v; applyToolkitAndSave(); }

    QString iconTheme() const { return m_cfg.iconTheme; }
    void setIconTheme(const QString& v) { m_cfg.iconTheme = v; applyToolkitAndSave(); }

    QString cursorTheme() const { return m_cfg.cursorTheme; }
    void setCursorTheme(const QString& v) { m_cfg.cursorTheme = v; applyToolkitAndSave(); }

    int cursorSize() const { return m_cfg.cursorSize; }
    void setCursorSize(int v) { m_cfg.cursorSize = qBound(16, v, 64); applyToolkitAndSave(); }

    QString qtPlatformTheme() const { return m_cfg.qtPlatformTheme; }
    void setQtPlatformTheme(const QString& v) { m_cfg.qtPlatformTheme = v; applyToolkitAndSave(); }

    QString qtStyle() const { return m_cfg.qtStyle; }
    void setQtStyle(const QString& v) { m_cfg.qtStyle = v; applyToolkitAndSave(); }

    QString resolvedQtPlatformTheme() const;
    QStringList availableGtkThemes() const { return m_gtkThemes; }
    QStringList availableIconThemes() const { return m_iconThemes; }
    QStringList availableCursorThemes() const { return m_cursorThemes; }
    QStringList availableQtStyles() const { return m_qtStyles; }
    QStringList availableQtPlatformThemes() const { return m_qtPlatformThemes; }

    Q_INVOKABLE void refreshToolkitThemes();
    Q_INVOKABLE void setWallpaperFromUrl(const QUrl& url);
    Q_INVOKABLE void setOutputScale(const QString& outputName, double scale);

    QVariantList displays() const;

signals:
    void changed();
    void displaysChanged();
    void toolkitListsChanged();
    void shortcutsChanged();

private slots:
    void tryConnectIpc();
    void onIpcReadyRead();

private:
    void applyAndSave();
    void applyToolkitAndSave();
    void notifyWmReload();

    ConfigData m_cfg;
    QStringList m_gtkThemes;
    QStringList m_iconThemes;
    QStringList m_cursorThemes;
    QStringList m_qtStyles;
    QStringList m_qtPlatformThemes;
    QLocalSocket m_ipcSocket;
    QTimer m_reconnectTimer;
    QByteArray m_ipcBuffer;
    QVariantList m_ipcOutputs;
};

} // namespace lightwm::settings

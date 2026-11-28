#pragma once

#include "core/Theme.hpp"
#include <QImage>
#include <QString>
#include <cstdint>
#include <unordered_map>
#include <vector>

struct wl_buffer;
struct wl_compositor;
struct wl_region;
struct wl_shm;
struct wl_surface;

namespace lightwm::wm {

struct CornerBufferSlot;

// Renders per-window anti-aliased rounded corner overlay buffers for river_decoration_v1,
// sampling the configured output wallpaper (or built-in gradient) seamlessly behind outer caps.
class CornerDecorations {
public:
    CornerDecorations() = default;
    ~CornerDecorations();

    void init(wl_compositor* compositor, wl_shm* shm);
    void rebuild(
        int radius,
        int borderWidth,
        const ThemePalette& palette,
        const QString& wallpaperPath,
        const QString& wallpaperMode);
    void destroyBuffers();

    bool isReady() const { return m_compositor && m_shm && m_size > 0; }
    int radius() const { return m_radius; }
    int patchSize() const { return m_size; }
    int pixelSize(uint32_t scale120 = 120) const;
    int borderWidth() const { return m_borderWidth; }
    uint64_t version() const { return m_version; }

    wl_surface* createClickThroughSurface() const;

    // Creates a corner overlay buffer for a specific window corner position relative to its output.
    // Returns an opaque slot pointer whose wl_buffer is safely retired via retireBuffer().
    CornerBufferSlot* createWindowCornerBuffer(
        int cornerIndex,
        bool active,
        uint32_t scale120,
        int relPatchX,
        int relPatchY,
        int outLogW,
        int outLogH);
    wl_buffer* slotBuffer(const CornerBufferSlot* slot) const;
    void retireBuffer(CornerBufferSlot* slot);

    // Called from wl_buffer.release callback
    void onBufferReleased(CornerBufferSlot* slot);

private:
    const QImage& ensureOutputWallpaper(int outLogW, int outLogH, uint32_t scale120);
    void destroySlot(CornerBufferSlot* slot);

    wl_compositor* m_compositor = nullptr;
    wl_shm* m_shm = nullptr;

    int m_radius = 0;
    int m_size = 0;
    int m_borderWidth = 0;
    uint64_t m_version = 0;
    ThemePalette m_palette;
    QString m_wallpaperPath;
    QString m_wallpaperMode = QStringLiteral("fill");

    QString m_loadedSourcePath;
    qint64 m_loadedSourceMtimeMs = -1;
    qint64 m_loadedSourceSize = -1;
    QImage m_sourceImage;

    // Keyed by packed (outPxW, outPxH, outLogW, outLogH) hash or simple vector of small entries
    struct OutputWallpaperEntry {
        int outLogW = 0;
        int outLogH = 0;
        int outPxW = 0;
        int outPxH = 0;
        QImage image; // Format_RGB32
    };
    std::vector<OutputWallpaperEntry> m_outputWallpapers;
    std::vector<CornerBufferSlot*> m_liveSlots;
};

} // namespace lightwm::wm

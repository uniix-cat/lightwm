#include "wm/CornerDecorations.hpp"

#include <QDateTime>
#include <QFileInfo>
#include <QImageReader>
#include <QLinearGradient>
#include <QPainter>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

namespace lightwm::wm {

struct CornerBufferSlot {
    CornerDecorations* owner = nullptr;
    wl_buffer* wl = nullptr;
    bool released = false;
    bool retired = false;
};

namespace {

int createShmFile(size_t size) {
    int fd = ::memfd_create("lightwm-corners", MFD_CLOEXEC);
    if (fd < 0) return -1;
    if (::ftruncate(fd, static_cast<off_t>(size)) < 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

uint32_t premulArgb(double a, double r, double g, double b) {
    auto ch = [](double v) -> uint32_t {
        return static_cast<uint32_t>(std::clamp(std::lround(v * 255.0), 0l, 255l));
    };
    const double ac = std::clamp(a, 0.0, 1.0);
    return (ch(ac) << 24) | (ch(r * ac) << 16) | (ch(g * ac) << 8) | ch(b * ac);
}

void sampleWallpaperRgbBilinear(
    const QImage& wall,
    double wx,
    double wy,
    double& outR,
    double& outG,
    double& outB) {
    const int W = wall.width();
    const int H = wall.height();
    if (W <= 0 || H <= 0) {
        outR = outG = outB = 0.0;
        return;
    }

    const double cx = std::clamp(wx, 0.0, static_cast<double>(W - 1));
    const double cy = std::clamp(wy, 0.0, static_cast<double>(H - 1));
    const int x0 = static_cast<int>(std::floor(cx));
    const int y0 = static_cast<int>(std::floor(cy));
    const int x1 = std::min(x0 + 1, W - 1);
    const int y1 = std::min(y0 + 1, H - 1);
    const double fx = cx - static_cast<double>(x0);
    const double fy = cy - static_cast<double>(y0);

    const auto* row0 = reinterpret_cast<const QRgb*>(wall.constScanLine(y0));
    const auto* row1 = reinterpret_cast<const QRgb*>(wall.constScanLine(y1));
    const QRgb p00 = row0[x0];
    const QRgb p10 = row0[x1];
    const QRgb p01 = row1[x0];
    const QRgb p11 = row1[x1];

    const double w00 = (1.0 - fx) * (1.0 - fy);
    const double w10 = fx * (1.0 - fy);
    const double w01 = (1.0 - fx) * fy;
    const double w11 = fx * fy;

    constexpr double inv255 = 1.0 / 255.0;
    outR = (qRed(p00) * w00 + qRed(p10) * w10 + qRed(p01) * w01 + qRed(p11) * w11) * inv255;
    outG = (qGreen(p00) * w00 + qGreen(p10) * w10 + qGreen(p01) * w01 + qGreen(p11) * w11) * inv255;
    outB = (qBlue(p00) * w00 + qBlue(p10) * w10 + qBlue(p01) * w01 + qBlue(p11) * w11) * inv255;
}

void cornerBufferRelease(void* data, wl_buffer*) {
    auto* slot = static_cast<CornerBufferSlot*>(data);
    if (slot && slot->owner) {
        slot->owner->onBufferReleased(slot);
    } else if (slot) {
        if (slot->wl) wl_buffer_destroy(slot->wl);
        delete slot;
    }
}

const wl_buffer_listener kCornerBufferListener = {
    .release = cornerBufferRelease,
};

} // namespace

CornerDecorations::~CornerDecorations() {
    destroyBuffers();
}

void CornerDecorations::init(wl_compositor* compositor, wl_shm* shm) {
    m_compositor = compositor;
    m_shm = shm;
}

void CornerDecorations::destroyBuffers() {
    for (CornerBufferSlot* slot : m_liveSlots) {
        if (!slot) continue;
        if (slot->wl) {
            wl_buffer_destroy(slot->wl);
            slot->wl = nullptr;
        }
        delete slot;
    }
    m_liveSlots.clear();
    m_outputWallpapers.clear();
    m_size = 0;
}

void CornerDecorations::rebuild(
    int radius,
    int borderWidth,
    const ThemePalette& palette,
    const QString& wallpaperPath,
    const QString& wallpaperMode) {
    m_borderWidth = std::max(0, borderWidth);
    m_radius = std::clamp(radius, 0, 24);

    const bool visualBackgroundChanged =
        (m_palette.id != palette.id) ||
        (m_palette.background != palette.background) ||
        (m_palette.surface != palette.surface) ||
        (m_palette.accent != palette.accent) ||
        (m_wallpaperPath != wallpaperPath) ||
        (m_wallpaperMode != wallpaperMode);

    m_palette = palette;
    m_wallpaperPath = wallpaperPath;
    m_wallpaperMode = wallpaperMode.isEmpty() ? QStringLiteral("fill") : wallpaperMode;

    if (m_wallpaperPath.isEmpty()) {
        m_sourceImage = QImage();
        m_loadedSourcePath.clear();
        m_loadedSourceMtimeMs = -1;
        m_loadedSourceSize = -1;
    } else {
        const QFileInfo fi(m_wallpaperPath);
        const qint64 mtime = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : -1;
        const qint64 fsize = fi.exists() ? fi.size() : -1;
        if (m_loadedSourcePath != m_wallpaperPath ||
            m_loadedSourceMtimeMs != mtime ||
            m_loadedSourceSize != fsize) {
            QImageReader reader(m_wallpaperPath);
            reader.setAutoTransform(true);
            QImage loaded = reader.read();
            if (!loaded.isNull()) {
                m_sourceImage = loaded.convertToFormat(QImage::Format_RGB32);
            } else {
                m_sourceImage = QImage();
            }
            m_loadedSourcePath = m_wallpaperPath;
            m_loadedSourceMtimeMs = mtime;
            m_loadedSourceSize = fsize;
            m_outputWallpapers.clear();
        }
    }

    if (visualBackgroundChanged) {
        m_outputWallpapers.clear();
    }

    if (!m_compositor || !m_shm || m_radius <= 0) {
        m_size = 0;
        ++m_version;
        return;
    }

    m_size = m_radius + m_borderWidth;
    ++m_version;
}

int CornerDecorations::pixelSize(uint32_t scale120) const {
    if (m_size <= 0) return 0;
    const uint32_t clamped = std::clamp(scale120 ? scale120 : 120u, 60u, 480u);
    const double scale = static_cast<double>(clamped) / 120.0;
    return std::max(1, static_cast<int>(std::lround(static_cast<double>(m_size) * scale)));
}

const QImage& CornerDecorations::ensureOutputWallpaper(int outLogW, int outLogH, uint32_t scale120) {
    const int safeLogW = std::max(1, outLogW);
    const int safeLogH = std::max(1, outLogH);
    const uint32_t clamped = std::clamp(scale120 ? scale120 : 120u, 60u, 480u);
    const double scale = static_cast<double>(clamped) / 120.0;
    const int pxW = std::max(1, static_cast<int>(std::lround(static_cast<double>(safeLogW) * scale)));
    const int pxH = std::max(1, static_cast<int>(std::lround(static_cast<double>(safeLogH) * scale)));

    for (const auto& entry : m_outputWallpapers) {
        if (entry.outLogW == safeLogW &&
            entry.outLogH == safeLogH &&
            entry.outPxW == pxW &&
            entry.outPxH == pxH) {
            return entry.image;
        }
    }

    QImage canvas(pxW, pxH, QImage::Format_RGB32);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    if (!m_sourceImage.isNull()) {
        p.fillRect(0, 0, pxW, pxH, m_palette.background);
        const qreal srcW = m_sourceImage.width();
        const qreal srcH = m_sourceImage.height();
        if (m_wallpaperMode == QStringLiteral("stretch")) {
            p.drawImage(QRectF(0, 0, pxW, pxH), m_sourceImage);
        } else if (m_wallpaperMode == QStringLiteral("fit")) {
            const qreal sc = std::min(pxW / srcW, pxH / srcH);
            const qreal dw = srcW * sc;
            const qreal dh = srcH * sc;
            p.drawImage(QRectF((pxW - dw) * 0.5, (pxH - dh) * 0.5, dw, dh), m_sourceImage);
        } else if (m_wallpaperMode == QStringLiteral("center")) {
            const qreal dw = srcW * scale;
            const qreal dh = srcH * scale;
            p.drawImage(QRectF((pxW - dw) * 0.5, (pxH - dh) * 0.5, dw, dh), m_sourceImage);
        } else {
            // Default "fill": PreserveAspectCrop centered
            const qreal sc = std::max(pxW / srcW, pxH / srcH);
            const qreal dw = srcW * sc;
            const qreal dh = srcH * sc;
            p.drawImage(QRectF((pxW - dw) * 0.5, (pxH - dh) * 0.5, dw, dh), m_sourceImage);
        }
    } else {
        // Matches WallpaperWindow.qml fallback vertical gradient
        QLinearGradient grad(0.0, 0.0, 0.0, static_cast<qreal>(pxH));
        grad.setColorAt(0.0, m_palette.background);
        grad.setColorAt(0.72, m_palette.surface);
        constexpr qreal tintA = 0.25;
        const QColor endCol = QColor::fromRgbF(
            m_palette.surface.redF() * (1.0 - tintA) + m_palette.accent.redF() * tintA,
            m_palette.surface.greenF() * (1.0 - tintA) + m_palette.accent.greenF() * tintA,
            m_palette.surface.blueF() * (1.0 - tintA) + m_palette.accent.blueF() * tintA,
            1.0);
        grad.setColorAt(1.0, endCol);
        p.fillRect(0, 0, pxW, pxH, grad);
    }
    p.end();

    m_outputWallpapers.push_back(OutputWallpaperEntry{
        .outLogW = safeLogW,
        .outLogH = safeLogH,
        .outPxW = pxW,
        .outPxH = pxH,
        .image = std::move(canvas),
    });
    return m_outputWallpapers.back().image;
}

CornerBufferSlot* CornerDecorations::createWindowCornerBuffer(
    int cornerIndex,
    bool active,
    uint32_t scale120,
    int relPatchX,
    int relPatchY,
    int outLogW,
    int outLogH) {
    if (cornerIndex < 0 || cornerIndex >= 4 || !isReady() || outLogW <= 0 || outLogH <= 0) {
        return nullptr;
    }

    const int P = pixelSize(scale120);
    if (P <= 0) return nullptr;

    const QImage& wall = ensureOutputWallpaper(outLogW, outLogH, scale120);
    const int W = wall.width();
    const int H = wall.height();
    const QColor& borderCol = active ? m_palette.borderActive : m_palette.borderInactive;

    const size_t stride = static_cast<size_t>(P) * 4;
    const size_t byteSize = stride * static_cast<size_t>(P);

    const int fd = createShmFile(byteSize);
    if (fd < 0) return nullptr;

    void* mem = ::mmap(nullptr, byteSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) {
        ::close(fd);
        return nullptr;
    }

    auto* pixels = static_cast<uint32_t*>(mem);

    // Inner arc center in buffer pixel coordinates
    const double cx = (cornerIndex == 0 || cornerIndex == 2) ? static_cast<double>(P) : 0.0;
    const double cy = (cornerIndex == 0 || cornerIndex == 1) ? static_cast<double>(P) : 0.0;

    const int logicalS = m_size;
    const double effScale = (logicalS > 0) ? (static_cast<double>(P) / static_cast<double>(logicalS)) : 1.0;
    const double rIn = static_cast<double>(m_radius) * effScale;
    const double rOut = static_cast<double>(logicalS) * effScale;

    const double br = borderCol.redF();
    const double bg = borderCol.greenF();
    const double bb = borderCol.blueF();

    const double invP = 1.0 / static_cast<double>(P);
    const double scaleX = static_cast<double>(W) / static_cast<double>(outLogW);
    const double scaleY = static_cast<double>(H) / static_cast<double>(outLogH);

    for (int y = 0; y < P; ++y) {
        const double logY = static_cast<double>(relPatchY) + ((y + 0.5) * invP) * static_cast<double>(logicalS);
        const double wy = logY * scaleY - 0.5;
        for (int x = 0; x < P; ++x) {
            const double dx = (x + 0.5) - cx;
            const double dy = (y + 0.5) - cy;
            const double d = std::hypot(dx, dy);

            uint32_t px = 0x00000000u;
            if (d <= rIn - 0.5) {
                // Inside window content: transparent
                px = 0x00000000u;
            } else if (d < rIn + 0.5) {
                // Anti-aliased inner edge between transparent content and border (or wallpaper if bw==0)
                const double t = std::clamp(d - (rIn - 0.5), 0.0, 1.0);
                if (m_borderWidth > 0) {
                    px = premulArgb(t, br, bg, bb);
                } else {
                    const double logX = static_cast<double>(relPatchX) + ((x + 0.5) * invP) * static_cast<double>(logicalS);
                    double mr = 0.0, mg = 0.0, mb = 0.0;
                    sampleWallpaperRgbBilinear(wall, logX * scaleX - 0.5, wy, mr, mg, mb);
                    px = premulArgb(t, mr, mg, mb);
                }
            } else if (d <= rOut - 0.5) {
                // Solid rounded border
                px = premulArgb(1.0, br, bg, bb);
            } else if (d < rOut + 0.5) {
                // Anti-aliased outer edge blending border seamlessly into exact wallpaper pixel behind corner
                const double logX = static_cast<double>(relPatchX) + ((x + 0.5) * invP) * static_cast<double>(logicalS);
                double mr = 0.0, mg = 0.0, mb = 0.0;
                sampleWallpaperRgbBilinear(wall, logX * scaleX - 0.5, wy, mr, mg, mb);

                const double t = std::clamp(d - (rOut - 0.5), 0.0, 1.0);
                const double rMix = br * (1.0 - t) + mr * t;
                const double gMix = bg * (1.0 - t) + mg * t;
                const double bMix = bb * (1.0 - t) + mb * t;
                px = premulArgb(1.0, rMix, gMix, bMix);
            } else {
                // Outer corner cap matching exact wallpaper pixel underneath
                const double logX = static_cast<double>(relPatchX) + ((x + 0.5) * invP) * static_cast<double>(logicalS);
                double mr = 0.0, mg = 0.0, mb = 0.0;
                sampleWallpaperRgbBilinear(wall, logX * scaleX - 0.5, wy, mr, mg, mb);
                px = premulArgb(1.0, mr, mg, mb);
            }

            pixels[y * P + x] = px;
        }
    }

    ::munmap(mem, byteSize);

    wl_shm_pool* pool = wl_shm_create_pool(m_shm, fd, static_cast<int32_t>(byteSize));
    wl_buffer* buf = wl_shm_pool_create_buffer(
        pool, 0, P, P, static_cast<int32_t>(stride), WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    ::close(fd);
    if (!buf) return nullptr;

    auto* slot = new CornerBufferSlot{
        .owner = this,
        .wl = buf,
        .released = false,
        .retired = false,
    };
    wl_buffer_add_listener(buf, &kCornerBufferListener, slot);
    m_liveSlots.push_back(slot);
    return slot;
}

wl_buffer* CornerDecorations::slotBuffer(const CornerBufferSlot* slot) const {
    return slot ? slot->wl : nullptr;
}

void CornerDecorations::destroySlot(CornerBufferSlot* slot) {
    if (!slot) return;
    if (slot->wl) {
        wl_buffer_destroy(slot->wl);
        slot->wl = nullptr;
    }
    m_liveSlots.erase(std::remove(m_liveSlots.begin(), m_liveSlots.end(), slot), m_liveSlots.end());
    delete slot;
}

void CornerDecorations::retireBuffer(CornerBufferSlot* slot) {
    if (!slot) return;
    slot->retired = true;
    if (slot->released) {
        destroySlot(slot);
    }
}

void CornerDecorations::onBufferReleased(CornerBufferSlot* slot) {
    if (!slot) return;
    slot->released = true;
    if (slot->retired) {
        destroySlot(slot);
    }
}

wl_surface* CornerDecorations::createClickThroughSurface() const {
    if (!m_compositor) return nullptr;
    wl_surface* surf = wl_compositor_create_surface(m_compositor);
    if (!surf) return nullptr;

    // Empty input region so clicks pass straight through the corners to the window
    wl_region* emptyRegion = wl_compositor_create_region(m_compositor);
    wl_surface_set_input_region(surf, emptyRegion);
    wl_region_destroy(emptyRegion);
    return surf;
}

} // namespace lightwm::wm

#pragma once

#include "compositor/WlrCompat.hpp"

#include <GLES2/gl2.h>
#include <array>
#include <functional>
#include <string>
#include <unordered_map>

namespace lightwm::comp {

// Dual-pass Kawase blur pyramid per output, maintaining both a full-res sharp
// backdrop snapshot (sceneTex) and a down/upsampled blurred texture (blurredTex).
class BlurPipeline {
public:
    using SourceLoaderFn = std::function<std::string(const char* filename, const char* fallback)>;

    BlurPipeline() = default;
    ~BlurPipeline() = default;

    bool init(const SourceLoaderFn& loader);
    void shutdown();
    void releaseOutput(wlr_output* output);

    bool isReady() const { return m_ready; }

    // Captures srcTex into snapshotTex and builds a Kawase blur pyramid when blurEnabled is true.
    bool build(
        wlr_output* output,
        GLuint srcTex,
        GLuint quadVbo,
        int width,
        int height,
        bool blurEnabled,
        int passes,
        float offset,
        GLuint restoreFbo);

    GLuint blurredTexture(wlr_output* output) const;
    GLuint snapshotTexture(wlr_output* output) const;

private:
    static constexpr int kMaxMips = 6;

    struct FboLevel {
        GLuint fbo = 0;
        GLuint tex = 0;
        int width = 0;
        int height = 0;
    };

    struct OutputTargets {
        FboLevel snapshot;
        std::array<FboLevel, kMaxMips> mips{};
    };

    struct Program {
        GLuint id = 0;
        GLint aPos = -1;
        GLint uViewport = -1;
        GLint uRect = -1;
        GLint uSrcUv = -1;
        GLint uClipOrigin = -1;
        GLint uTex = -1;
        GLint uTexelSize = -1;
        GLint uOffset = -1;
    };

    bool compileProgram(Program& p, const std::string& vertSrc, const std::string& fragSrc);
    void destroyProgram(Program& p);
    bool ensureLevel(FboLevel& lvl, int width, int height);
    void destroyTargets(OutputTargets& t);
    void drawQuadPass(
        const Program& prog,
        const FboLevel& dst,
        GLuint srcTex,
        int srcW,
        int srcH,
        float offset);

    bool m_ready = false;
    Program m_copy;
    Program m_down;
    Program m_up;
    std::unordered_map<wlr_output*, OutputTargets> m_targets;
};

} // namespace lightwm::comp

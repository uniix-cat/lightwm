#pragma once

#include "compositor/BlurPipeline.hpp"
#include "compositor/ShaderWatcher.hpp"
#include "compositor/WlrCompat.hpp"
#include "core/Config.hpp"
#include "core/Theme.hpp"

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <QString>
#include <unordered_map>

namespace lightwm::comp {

struct CompositorOutput;
class WorkspaceManager;

// Custom GLES2 offscreen-FBO renderer replacing wlr_scene_output_commit.
// Orchestrates SDF rounded corners/borders, window opacity, Dual Kawase blur,
// and hot-reloaded custom .frag effects (liquid glass / frosted / user presets).
class ShaderRenderer {
public:
    ShaderRenderer() = default;
    ~ShaderRenderer();

    bool init(wlr_renderer* renderer, const QString& activeEffectName);
    void shutdown();
    bool isAvailable() const { return m_ready; }

    // Recompiles surface shaders with activeEffectName (keeps working shader on GLSL errors).
    bool reloadShaders(const QString& activeEffectName);
    void releaseOutput(wlr_output* output);

    bool renderOutput(
        CompositorOutput* out,
        wlr_scene_tree* bgLayer,
        wlr_scene_tree* bottomLayer,
        wlr_scene_tree* windowLayer,
        wlr_scene_tree* unmanagedLayer,
        wlr_scene_tree* topLayer,
        wlr_scene_tree* overlayLayer,
        wlr_scene_tree* lockLayer,
        bool sessionLocked,
        WorkspaceManager& workspaces,
        const ConfigData& config,
        const ThemePalette& palette);

private:
    struct GlProgram {
        GLuint id = 0;
        GLint aPos = -1;
        GLint uViewport = -1;
        GLint uRect = -1;
        GLint uSrcUv = -1;
        GLint uClipOrigin = -1;
        GLint uClipSize = -1;
        GLint uRadius = -1;
        GLint uOpacity = -1;
        GLint uAnimAlpha = -1;
        GLint uForceOpaque = -1;
        GLint uTime = -1;
        GLint uEffectStrength = -1;
        GLint uWindowBlurEnabled = -1;
        GLint uHasBackdrop = -1;
        GLint uBoxSize = -1;
        GLint uBorderWidth = -1;
        GLint uBorderColor = -1;
        GLint uTex = -1;
        GLint uBlurTex = -1;
        GLint uSceneTex = -1;
    };

    struct OutputFbo {
        GLuint fbo = 0;
        GLuint tex = 0;
        int width = 0;
        int height = 0;
    };

    bool compileCorePrograms(const QString& effectName);
    void destroyProgram(GlProgram& p);
    bool ensureOutputFbo(OutputFbo& target, int width, int height);
    void destroyOutputFbo(OutputFbo& target);

    void drawSceneBuffer(
        wlr_scene_buffer* sceneBuf,
        float scaleX,
        float scaleY,
        float offsetX,
        float offsetY,
        float animScale,
        float originX,
        float originY,
        const CompositorOutput* out,
        float clipX,
        float clipY,
        float clipW,
        float clipH,
        float radiusPx,
        float opacity,
        float animAlpha,
        bool hasBackdrop,
        GLuint blurTex,
        GLuint sceneTex,
        float timeSec,
        const ConfigData& config,
        float viewW,
        float viewH,
        float geomScaleX = 1.0f,
        float geomScaleY = 1.0f);

    void drawSurfaceQuad(
        const GlProgram& prog,
        GLenum texTarget,
        GLuint texId,
        GLint filter,
        const float dstRect[4],
        const float uvRect[4],
        float clipX,
        float clipY,
        float clipW,
        float clipH,
        float radiusPx,
        float opacity,
        float animAlpha,
        bool forceOpaque,
        bool hasBackdrop,
        GLuint blurTex,
        GLuint sceneTex,
        float timeSec,
        const ConfigData& config,
        float viewW,
        float viewH);

    void drawTreeBuffers(
        wlr_scene_tree* tree,
        float scaleX,
        float scaleY,
        const CompositorOutput* out,
        float viewW,
        float viewH);

    void drawBorder(
        float x,
        float y,
        float w,
        float h,
        float bw,
        float radiusPx,
        const float color[4],
        float viewW,
        float viewH);

    static GLuint compileShader(GLenum type, const std::string& source);
    bool linkProgram(GlProgram& prog, const std::string& vertSrc, const std::string& fragSrc);

    wlr_renderer* m_renderer = nullptr;
    wlr_egl* m_wlrEgl = nullptr;
    EGLDisplay m_eglDisplay = EGL_NO_DISPLAY;
    EGLContext m_eglContext = EGL_NO_CONTEXT;

    bool m_ready = false;
    bool m_hasExternalOes = false;
    GLuint m_quadVbo = 0;

    QString m_activeEffect = QStringLiteral("liquid_glass");
    ShaderWatcher m_shaderLoader;
    BlurPipeline m_blur;

    GlProgram m_surface2d;
    GlProgram m_surfaceOes;
    GlProgram m_border;
    GlProgram m_blit;

    std::unordered_map<wlr_output*, OutputFbo> m_outputFbos;
    std::unordered_map<uint64_t, OutputFbo> m_windowSnapshots;
};

} // namespace lightwm::comp

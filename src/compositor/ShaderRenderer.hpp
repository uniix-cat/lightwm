#pragma once

#include "compositor/WlrCompat.hpp"
#include "core/Config.hpp"
#include "core/Theme.hpp"

#include <GLES2/gl2.h>
#include <EGL/egl.h>
#include <memory>
#include <string>
#include <unordered_map>

namespace lightwm::comp {

struct CompositorOutput;
class LayerShellController;
class WorkspaceManager;

// Custom GLES2 offscreen-FBO renderer replacing wlr_scene_output_commit.
// Renders layers, SDF rounded windows, active/inactive/terminal opacity, and SDF rounded borders.
class ShaderRenderer {
public:
    ShaderRenderer() = default;
    ~ShaderRenderer();

    bool init(wlr_renderer* renderer);
    void shutdown();
    bool isAvailable() const { return m_ready; }

    void releaseOutput(wlr_output* output);

    bool renderOutput(
        CompositorOutput* out,
        wlr_scene_tree* bgLayer,
        wlr_scene_tree* bottomLayer,
        wlr_scene_tree* windowLayer,
        wlr_scene_tree* topLayer,
        wlr_scene_tree* overlayLayer,
        const WorkspaceManager& workspaces,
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
        GLint uForceOpaque = -1;
        GLint uBoxSize = -1;
        GLint uBorderWidth = -1;
        GLint uBorderColor = -1;
        GLint uTex = -1;
    };

    struct OutputFbo {
        GLuint fbo = 0;
        GLuint tex = 0;
        int width = 0;
        int height = 0;
    };

    bool compileAllPrograms();
    void destroyProgram(GlProgram& p);
    bool ensureOutputFbo(OutputFbo& target, int width, int height);
    void destroyOutputFbo(OutputFbo& target);

    void drawSceneBuffer(
        wlr_scene_buffer* sceneBuf,
        float scaleX,
        float scaleY,
        const CompositorOutput* out,
        float clipX,
        float clipY,
        float clipW,
        float clipH,
        float radiusPx,
        float opacity,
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

    std::string loadShaderSource(const char* filename, const char* fallback) const;
    static GLuint compileShader(GLenum type, const std::string& source);
    bool linkProgram(GlProgram& prog, const std::string& vertSrc, const std::string& fragSrc);

    wlr_renderer* m_renderer = nullptr;
    wlr_egl* m_wlrEgl = nullptr;
    EGLDisplay m_eglDisplay = EGL_NO_DISPLAY;
    EGLContext m_eglContext = EGL_NO_CONTEXT;

    bool m_ready = false;
    bool m_hasExternalOes = false;
    GLuint m_quadVbo = 0;

    GlProgram m_surface2d;
    GlProgram m_surfaceOes;
    GlProgram m_border;
    GlProgram m_blit;

    std::unordered_map<wlr_output*, OutputFbo> m_outputFbos;
};

} // namespace lightwm::comp

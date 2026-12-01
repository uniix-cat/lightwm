#include "compositor/ShaderRenderer.hpp"
#include "compositor/OutputPipeline.hpp"
#include "compositor/WorkspaceManager.hpp"

#include <GLES2/gl2ext.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <vector>

namespace lightwm::comp {

namespace {

constexpr const char* kFallbackQuadVert = R"(
attribute vec2 aPos;
uniform vec2 uViewport;
uniform vec4 uRect;
uniform vec4 uSrcUv;
uniform vec2 uClipOrigin;
varying vec2 vUv;
varying vec2 vLocalPos;
varying vec2 vScreenUv;
void main() {
    vec2 px = uRect.xy + aPos * uRect.zw;
    vec2 ndc = (px / uViewport) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUv = uSrcUv.xy + aPos * uSrcUv.zw;
    vLocalPos = px - uClipOrigin;
    vScreenUv = px / uViewport;
}
)";

constexpr const char* kFallbackSurfaceFrag = R"(
#ifdef USE_EXTERNAL_OES
#extension GL_OES_EGL_image_external : require
precision mediump float;
uniform samplerExternalOES uTex;
#else
precision mediump float;
uniform sampler2D uTex;
#endif
uniform sampler2D uBlurTex;
uniform sampler2D uSceneTex;
uniform vec2 uClipSize;
uniform float uRadius;
uniform float uOpacity;
uniform float uAnimAlpha;
uniform float uForceOpaque;
uniform float uTime;
uniform float uEffectStrength;
uniform float uWindowBlurEnabled;
uniform float uHasBackdrop;
varying vec2 vUv;
varying vec2 vLocalPos;
varying vec2 vScreenUv;
float sdRoundedBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}
void main() {
    vec4 col = texture2D(uTex, vUv);
    if (uForceOpaque > 0.5) col.a = 1.0;
    float mask = 1.0;
    if (uClipSize.x > 0.0 && uClipSize.y > 0.0) {
        vec2 h = 0.5 * uClipSize;
        float r = (uRadius > 0.0) ? min(uRadius, min(h.x, h.y)) : 0.0;
        float d = sdRoundedBox(vLocalPos - h, h, r);
        mask = (uRadius > 0.0) ? (1.0 - smoothstep(-0.6, 0.6, d)) : step(d, 0.5);
    }
    vec4 fg = col * uOpacity;
    if (uHasBackdrop > 0.5 && uWindowBlurEnabled > 0.5 && fg.a < 0.999) {
        vec4 bg = texture2D(uBlurTex, clamp(vScreenUv, 0.001, 0.999));
        fg = vec4(fg.rgb + bg.rgb * (1.0 - fg.a), 1.0);
    }
    gl_FragColor = fg * (mask * uAnimAlpha);
}
)";

constexpr const char* kFallbackBorderFrag = R"(
precision mediump float;
uniform vec2 uBoxSize;
uniform float uRadius;
uniform float uBorderWidth;
uniform vec4 uBorderColor;
varying vec2 vLocalPos;
float sdRoundedBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}
void main() {
    if (uBorderWidth <= 0.0 || uBoxSize.x <= 0.0 || uBoxSize.y <= 0.0) discard;
    vec2 h = 0.5 * uBoxSize;
    float innerR = (uRadius > 0.0) ? min(uRadius, min(h.x, h.y)) : 0.0;
    float outerR = (uRadius > 0.0) ? (innerR + uBorderWidth) : 0.0;
    float dIn = sdRoundedBox(vLocalPos - h, h, innerR);
    float dOut = sdRoundedBox(vLocalPos - h, h + vec2(uBorderWidth), outerR);
    float a = (1.0 - smoothstep(-0.6, 0.6, dOut)) * smoothstep(-0.6, 0.6, dIn);
    if (a <= 0.001) discard;
    gl_FragColor = uBorderColor * a;
}
)";

constexpr const char* kFallbackBlitFrag = R"(
precision mediump float;
uniform sampler2D uTex;
varying vec2 vUv;
void main() { gl_FragColor = texture2D(uTex, vUv); }
)";

class EglContextGuard {
public:
    EglContextGuard(EGLDisplay dpy, EGLContext ctx)
        : m_prevDpy(eglGetCurrentDisplay()),
          m_prevDraw(eglGetCurrentSurface(EGL_DRAW)),
          m_prevRead(eglGetCurrentSurface(EGL_READ)),
          m_prevCtx(eglGetCurrentContext()) {
        if (dpy != EGL_NO_DISPLAY && ctx != EGL_NO_CONTEXT) {
            m_ok = eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx) == EGL_TRUE;
        }
    }
    ~EglContextGuard() {
        if (m_prevDpy != EGL_NO_DISPLAY) {
            eglMakeCurrent(m_prevDpy, m_prevDraw, m_prevRead, m_prevCtx);
        } else if (m_ok) {
            EGLDisplay cur = eglGetCurrentDisplay();
            if (cur != EGL_NO_DISPLAY) {
                eglMakeCurrent(cur, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            }
        }
    }
    bool ok() const { return m_ok; }

private:
    EGLDisplay m_prevDpy = EGL_NO_DISPLAY;
    EGLSurface m_prevDraw = EGL_NO_SURFACE;
    EGLSurface m_prevRead = EGL_NO_SURFACE;
    EGLContext m_prevCtx = EGL_NO_CONTEXT;
    bool m_ok = false;
};

bool isTerminalView(const ToplevelView* view, const QString& configuredTerminal) {
    if (!view) return false;
    const QString appId = view->appIdString().toLower();
    if (appId.isEmpty()) return false;
    const QString cfgTerm = QString::fromStdString(
        std::filesystem::path(configuredTerminal.toStdString()).filename().string()).toLower();
    if (!cfgTerm.isEmpty() && appId.contains(cfgTerm)) return true;
    for (const char* k : {"kitty", "foot", "alacritty", "wezterm", "ghostty", "konsole", "xterm", "urxvt", "st"}) {
        if (appId.contains(QLatin1String(k))) return true;
    }
    return false;
}

bool isPopupSurfaceNode(wlr_scene_surface* sceneSurf) {
    if (!sceneSurf || !sceneSurf->surface) return false;
    wlr_surface* root = wlr_surface_get_root_surface(sceneSurf->surface);
    return root && wlr_xdg_popup_try_from_wlr_surface(root) != nullptr;
}

void computeUvRect(const wlr_scene_buffer* sb, const wlr_texture* tex, float outUv[4]) {
    float u0 = 0.0f, v0 = 0.0f, du = 1.0f, dv = 1.0f;
    if (sb->src_box.width > 0.0 && sb->src_box.height > 0.0 && tex->width > 0 && tex->height > 0) {
        u0 = static_cast<float>(sb->src_box.x / tex->width);
        v0 = static_cast<float>(sb->src_box.y / tex->height);
        du = static_cast<float>(sb->src_box.width / tex->width);
        dv = static_cast<float>(sb->src_box.height / tex->height);
    }
    if (sb->transform == WL_OUTPUT_TRANSFORM_FLIPPED || sb->transform == WL_OUTPUT_TRANSFORM_180) {
        u0 += du;
        du = -du;
    }
    if (sb->transform == WL_OUTPUT_TRANSFORM_FLIPPED_180 || sb->transform == WL_OUTPUT_TRANSFORM_180) {
        v0 += dv;
        dv = -dv;
    }
    outUv[0] = u0;
    outUv[1] = v0;
    outUv[2] = du;
    outUv[3] = dv;
}

struct WindowBufferVisitCtx {
    ShaderRenderer* renderer = nullptr;
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float animScale = 1.0f;
    float originX = 0.0f;
    float originY = 0.0f;
    const CompositorOutput* out = nullptr;
    float clipX = 0.0f;
    float clipY = 0.0f;
    float clipW = 0.0f;
    float clipH = 0.0f;
    float radiusPx = 0.0f;
    float opacity = 1.0f;
    float animAlpha = 1.0f;
    bool hasBackdrop = false;
    GLuint blurTex = 0;
    GLuint sceneTex = 0;
    float timeSec = 0.0f;
    const ConfigData* config = nullptr;
    float viewW = 1.0f;
    float viewH = 1.0f;
    float geomScaleX = 1.0f;
    float geomScaleY = 1.0f;
};

struct DrawnRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

} // namespace

ShaderRenderer::~ShaderRenderer() {
    shutdown();
}

bool ShaderRenderer::init(wlr_renderer* renderer, const QString& activeEffectName) {
    shutdown();
    if (!renderer || !wlr_renderer_is_gles2(renderer)) {
        wlr_log(WLR_INFO, "ShaderRenderer disabled: renderer is not GLES2");
        return false;
    }

    m_renderer = renderer;
    m_wlrEgl = wlr_gles2_renderer_get_egl(renderer);
    if (!m_wlrEgl) return false;
    m_eglDisplay = wlr_egl_get_display(m_wlrEgl);
    m_eglContext = wlr_egl_get_context(m_wlrEgl);
    if (m_eglDisplay == EGL_NO_DISPLAY || m_eglContext == EGL_NO_CONTEXT) return false;

    m_hasExternalOes = wlr_gles2_renderer_check_ext(renderer, "GL_OES_EGL_image_external");
    m_activeEffect = activeEffectName.isEmpty() ? QStringLiteral("none") : activeEffectName;

    EglContextGuard guard(m_eglDisplay, m_eglContext);
    if (!guard.ok()) {
        wlr_log(WLR_ERROR, "ShaderRenderer failed to bind EGL context");
        return false;
    }

    static constexpr GLfloat kQuadVerts[8] = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
    glGenBuffers(1, &m_quadVbo);
    glBindBuffer(GL_ARRAY_BUFFER, m_quadVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVerts), kQuadVerts, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    if (!compileCorePrograms(m_activeEffect)) {
        shutdown();
        return false;
    }
    m_blur.init([this](const char* file, const char* fallback) {
        return m_shaderLoader.loadBaseShader(file, fallback);
    });

    m_ready = true;
    wlr_log(WLR_INFO, "ShaderRenderer GLES2 pipeline ready (effect=%s, external_oes=%s, kawase=%s)",
            m_activeEffect.toUtf8().constData(),
            m_hasExternalOes ? "yes" : "no",
            m_blur.isReady() ? "yes" : "no");
    return true;
}

void ShaderRenderer::shutdown() {
    if (m_eglDisplay != EGL_NO_DISPLAY && m_eglContext != EGL_NO_CONTEXT) {
        EglContextGuard guard(m_eglDisplay, m_eglContext);
        if (guard.ok()) {
            m_blur.shutdown();
            for (auto& [out, fbo] : m_outputFbos) {
                (void)out;
                destroyOutputFbo(fbo);
            }
            for (auto& [id, snap] : m_windowSnapshots) {
                (void)id;
                destroyOutputFbo(snap);
            }
            destroyProgram(m_surface2d);
            destroyProgram(m_surfaceOes);
            destroyProgram(m_border);
            destroyProgram(m_blit);
            if (m_quadVbo) {
                glDeleteBuffers(1, &m_quadVbo);
                m_quadVbo = 0;
            }
        }
    }
    m_outputFbos.clear();
    m_windowSnapshots.clear();
    m_ready = false;
    m_renderer = nullptr;
    m_wlrEgl = nullptr;
    m_eglDisplay = EGL_NO_DISPLAY;
    m_eglContext = EGL_NO_CONTEXT;
}

void ShaderRenderer::releaseOutput(wlr_output* output) {
    auto it = m_outputFbos.find(output);
    if (m_eglDisplay != EGL_NO_DISPLAY && m_eglContext != EGL_NO_CONTEXT) {
        EglContextGuard guard(m_eglDisplay, m_eglContext);
        if (guard.ok()) {
            m_blur.releaseOutput(output);
            if (it != m_outputFbos.end()) {
                destroyOutputFbo(it->second);
            }
        }
    }
    if (it != m_outputFbos.end()) m_outputFbos.erase(it);
}

bool ShaderRenderer::reloadShaders(const QString& activeEffectName) {
    if (!m_ready || m_eglDisplay == EGL_NO_DISPLAY || m_eglContext == EGL_NO_CONTEXT) return false;
    const QString next = activeEffectName.isEmpty() ? QStringLiteral("none") : activeEffectName;

    EglContextGuard guard(m_eglDisplay, m_eglContext);
    if (!guard.ok()) return false;

    const std::string vert = m_shaderLoader.loadBaseShader("quad.vert", kFallbackQuadVert);
    const std::string frag = m_shaderLoader.buildSurfaceFragSource(next, kFallbackSurfaceFrag);

    GlProgram next2d{};
    if (!linkProgram(next2d, vert, frag)) {
        wlr_log(WLR_ERROR, "Keeping previous shaders after compile error in effect '%s'",
                next.toUtf8().constData());
        return false;
    }

    GlProgram nextOes{};
    if (m_hasExternalOes && !linkProgram(nextOes, vert, std::string("#define USE_EXTERNAL_OES\n") + frag)) {
        destroyProgram(next2d);
        wlr_log(WLR_ERROR, "Keeping previous shaders after OES compile error in effect '%s'",
                next.toUtf8().constData());
        return false;
    }

    destroyProgram(m_surface2d);
    destroyProgram(m_surfaceOes);
    m_surface2d = next2d;
    m_surfaceOes = nextOes;
    m_activeEffect = next;
    wlr_log(WLR_INFO, "Hot-reloaded window shader effect '%s'", m_activeEffect.toUtf8().constData());
    return true;
}

GLuint ShaderRenderer::compileShader(GLenum type, const std::string& source) {
    GLuint shader = glCreateShader(type);
    if (!shader) return 0;
    const char* ptr = source.c_str();
    const GLint len = static_cast<GLint>(source.size());
    glShaderSource(shader, 1, &ptr, &len);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        char logBuf[512]{};
        glGetShaderInfoLog(shader, sizeof(logBuf), nullptr, logBuf);
        wlr_log(WLR_ERROR, "Shader compile error: %s", logBuf);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool ShaderRenderer::linkProgram(GlProgram& prog, const std::string& vertSrc, const std::string& fragSrc) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vertSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }

    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char logBuf[512]{};
        glGetProgramInfoLog(program, sizeof(logBuf), nullptr, logBuf);
        wlr_log(WLR_ERROR, "Shader link error: %s", logBuf);
        glDeleteProgram(program);
        return false;
    }

    prog.id = program;
    prog.aPos = glGetAttribLocation(program, "aPos");
    prog.uViewport = glGetUniformLocation(program, "uViewport");
    prog.uRect = glGetUniformLocation(program, "uRect");
    prog.uSrcUv = glGetUniformLocation(program, "uSrcUv");
    prog.uClipOrigin = glGetUniformLocation(program, "uClipOrigin");
    prog.uClipSize = glGetUniformLocation(program, "uClipSize");
    prog.uRadius = glGetUniformLocation(program, "uRadius");
    prog.uOpacity = glGetUniformLocation(program, "uOpacity");
    prog.uAnimAlpha = glGetUniformLocation(program, "uAnimAlpha");
    prog.uForceOpaque = glGetUniformLocation(program, "uForceOpaque");
    prog.uTime = glGetUniformLocation(program, "uTime");
    prog.uEffectStrength = glGetUniformLocation(program, "uEffectStrength");
    prog.uWindowBlurEnabled = glGetUniformLocation(program, "uWindowBlurEnabled");
    prog.uHasBackdrop = glGetUniformLocation(program, "uHasBackdrop");
    prog.uBoxSize = glGetUniformLocation(program, "uBoxSize");
    prog.uBorderWidth = glGetUniformLocation(program, "uBorderWidth");
    prog.uBorderColor = glGetUniformLocation(program, "uBorderColor");
    prog.uTex = glGetUniformLocation(program, "uTex");
    prog.uBlurTex = glGetUniformLocation(program, "uBlurTex");
    prog.uSceneTex = glGetUniformLocation(program, "uSceneTex");
    return true;
}

bool ShaderRenderer::compileCorePrograms(const QString& effectName) {
    const std::string vert = m_shaderLoader.loadBaseShader("quad.vert", kFallbackQuadVert);
    const std::string surfFrag = m_shaderLoader.buildSurfaceFragSource(effectName, kFallbackSurfaceFrag);
    const std::string borderFrag = m_shaderLoader.loadBaseShader("border.frag", kFallbackBorderFrag);
    const std::string blitFrag = m_shaderLoader.loadBaseShader("blit.frag", kFallbackBlitFrag);

    if (!linkProgram(m_surface2d, vert, surfFrag)) return false;
    if (m_hasExternalOes && !linkProgram(m_surfaceOes, vert, std::string("#define USE_EXTERNAL_OES\n") + surfFrag)) {
        m_hasExternalOes = false;
    }
    if (!linkProgram(m_border, vert, borderFrag)) return false;
    if (!linkProgram(m_blit, vert, blitFrag)) return false;
    return true;
}

void ShaderRenderer::destroyProgram(GlProgram& p) {
    if (p.id) {
        glDeleteProgram(p.id);
        p.id = 0;
    }
}

bool ShaderRenderer::ensureOutputFbo(OutputFbo& target, int width, int height) {
    if (width <= 0 || height <= 0) return false;
    if (target.fbo && target.tex && target.width == width && target.height == height) return true;
    destroyOutputFbo(target);

    glGenTextures(1, &target.tex);
    glBindTexture(GL_TEXTURE_2D, target.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &target.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.tex, 0);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        destroyOutputFbo(target);
        return false;
    }
    target.width = width;
    target.height = height;
    return true;
}

void ShaderRenderer::destroyOutputFbo(OutputFbo& target) {
    if (target.fbo) glDeleteFramebuffers(1, &target.fbo);
    if (target.tex) glDeleteTextures(1, &target.tex);
    target = {};
}

void ShaderRenderer::drawSurfaceQuad(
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
    float viewH) {
    glUseProgram(prog.id);
    glUniform2f(prog.uViewport, viewW, viewH);
    glUniform4f(prog.uRect, dstRect[0], dstRect[1], dstRect[2], dstRect[3]);
    glUniform4f(prog.uSrcUv, uvRect[0], uvRect[1], uvRect[2], uvRect[3]);
    glUniform2f(prog.uClipOrigin, clipX, clipY);
    glUniform2f(prog.uClipSize, clipW, clipH);
    glUniform1f(prog.uRadius, radiusPx);
    glUniform1f(prog.uOpacity, std::clamp(opacity, 0.0f, 1.0f));
    if (prog.uAnimAlpha >= 0) glUniform1f(prog.uAnimAlpha, std::clamp(animAlpha, 0.0f, 1.0f));
    glUniform1f(prog.uForceOpaque, forceOpaque ? 1.0f : 0.0f);
    if (prog.uTime >= 0) glUniform1f(prog.uTime, timeSec);
    if (prog.uEffectStrength >= 0) glUniform1f(prog.uEffectStrength, static_cast<float>(config.liquidGlassStrength));
    if (prog.uWindowBlurEnabled >= 0) {
        glUniform1f(prog.uWindowBlurEnabled, (hasBackdrop && config.windowBlurEnabled && blurTex != 0) ? 1.0f : 0.0f);
    }
    if (prog.uHasBackdrop >= 0) {
        glUniform1f(prog.uHasBackdrop, (hasBackdrop && sceneTex != 0) ? 1.0f : 0.0f);
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(texTarget, texId);
    glTexParameteri(texTarget, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(texTarget, GL_TEXTURE_MAG_FILTER, filter);
    glUniform1i(prog.uTex, 0);

    if (prog.uBlurTex >= 0) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, blurTex ? blurTex : sceneTex);
        glUniform1i(prog.uBlurTex, 1);
    }
    if (prog.uSceneTex >= 0) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, sceneTex ? sceneTex : blurTex);
        glUniform1i(prog.uSceneTex, 2);
    }

    glEnableVertexAttribArray(static_cast<GLuint>(prog.aPos));
    glVertexAttribPointer(static_cast<GLuint>(prog.aPos), 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(static_cast<GLuint>(prog.aPos));

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(texTarget, 0);
}

void ShaderRenderer::drawSceneBuffer(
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
    float geomScaleX,
    float geomScaleY) {
    if (!sceneBuf || !out) return;
    wlr_scene_surface* sceneSurf = wlr_scene_surface_try_from_buffer(sceneBuf);
    if (!sceneSurf || !sceneSurf->surface) return;

    wlr_texture* tex = wlr_surface_get_texture(sceneSurf->surface);
    if (!tex || !wlr_texture_is_gles2(tex)) return;

    wlr_gles2_texture_attribs attribs{};
    wlr_gles2_texture_get_attribs(tex, &attribs);
    if (!attribs.tex) return;

    const bool isExternal = (attribs.target == GL_TEXTURE_EXTERNAL_OES);
    if (isExternal && !m_hasExternalOes) return;
    const GlProgram& prog = isExternal ? m_surfaceOes : m_surface2d;

    int lx = 0, ly = 0;
    if (!wlr_scene_node_coords(&sceneBuf->node, &lx, &ly)) return;

    const int logicalW = (sceneBuf->dst_width > 0) ? sceneBuf->dst_width : sceneSurf->surface->current.width;
    const int logicalH = (sceneBuf->dst_height > 0) ? sceneBuf->dst_height : sceneSurf->surface->current.height;
    if (logicalW <= 0 || logicalH <= 0) return;

    float dstX = static_cast<float>(lx - out->fullBox.x) * scaleX + offsetX;
    float dstY = static_cast<float>(ly - out->fullBox.y) * scaleY + offsetY;
    float dstW = static_cast<float>(logicalW) * scaleX;
    float dstH = static_cast<float>(logicalH) * scaleY;
    if (animScale != 1.0f) {
        dstX = originX + (dstX - originX) * animScale;
        dstY = originY + (dstY - originY) * animScale;
        dstW *= animScale;
        dstH *= animScale;
    }
    // Layout-transition scaling: map the window's content (which is already at
    // its configured size) onto the interpolated on-screen rect. Anchored at
    // the clip rect's top-left so the content always fills it exactly.
    if (geomScaleX != 1.0f || geomScaleY != 1.0f) {
        dstX = clipX + (dstX - clipX) * geomScaleX;
        dstY = clipY + (dstY - clipY) * geomScaleY;
        dstW *= geomScaleX;
        dstH *= geomScaleY;
    }

    const float dstRect[4] = {dstX, dstY, dstW, dstH};
    float uv[4]{};
    computeUvRect(sceneBuf, tex, uv);
    const GLint filter = (sceneBuf->filter_mode == WLR_SCALE_FILTER_NEAREST) ? GL_NEAREST : GL_LINEAR;

    drawSurfaceQuad(
        prog, attribs.target, attribs.tex, filter, dstRect, uv,
        clipX, clipY, clipW, clipH, radiusPx, opacity * sceneBuf->opacity, animAlpha,
        !attribs.has_alpha, hasBackdrop, blurTex, sceneTex, timeSec, config, viewW, viewH);
}

void ShaderRenderer::drawTreeBuffers(
    wlr_scene_tree* tree,
    float scaleX,
    float scaleY,
    const CompositorOutput* out,
    float viewW,
    float viewH) {
    if (!tree) return;
    static const ConfigData kDefaultCfg{};
    struct TreeCtx {
        ShaderRenderer* self;
        float sx, sy;
        const CompositorOutput* out;
        float vw, vh;
    } ctx{this, scaleX, scaleY, out, viewW, viewH};

    wlr_scene_node_for_each_buffer(
        &tree->node,
        [](wlr_scene_buffer* sb, int, int, void* data) {
            auto* c = static_cast<TreeCtx*>(data);
            c->self->drawSceneBuffer(
                sb, c->sx, c->sy, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, c->out,
                0.0f, 0.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 1.0f, false, 0, 0, 0.0f, kDefaultCfg, c->vw, c->vh);
        },
        &ctx);
}

void ShaderRenderer::drawBorder(
    float x,
    float y,
    float w,
    float h,
    float bw,
    float radiusPx,
    const float color[4],
    float viewW,
    float viewH) {
    if (bw <= 0.0f || w <= 0.0f || h <= 0.0f) return;

    glUseProgram(m_border.id);
    glUniform2f(m_border.uViewport, viewW, viewH);
    glUniform4f(m_border.uRect, x - bw, y - bw, w + 2.0f * bw, h + 2.0f * bw);
    glUniform4f(m_border.uSrcUv, 0.0f, 0.0f, 1.0f, 1.0f);
    glUniform2f(m_border.uClipOrigin, x, y);
    glUniform2f(m_border.uBoxSize, w, h);
    glUniform1f(m_border.uRadius, radiusPx);
    glUniform1f(m_border.uBorderWidth, bw);
    glUniform4f(m_border.uBorderColor, color[0], color[1], color[2], color[3]);

    glEnableVertexAttribArray(static_cast<GLuint>(m_border.aPos));
    glVertexAttribPointer(static_cast<GLuint>(m_border.aPos), 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(static_cast<GLuint>(m_border.aPos));
}

bool ShaderRenderer::renderOutput(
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
    const ThemePalette& palette) {
    if (!m_ready || !out || !out->wl || out->fullBox.width <= 0 || out->fullBox.height <= 0) return false;

    wlr_output_state outState{};
    wlr_output_state_init(&outState);
    if (!wlr_output_configure_primary_swapchain(out->wl, &outState, &out->swapchain)) {
        wlr_output_state_finish(&outState);
        return false;
    }
    wlr_buffer* outBuf = wlr_swapchain_acquire(out->swapchain);
    if (!outBuf) {
        wlr_output_state_finish(&outState);
        return false;
    }

    const int bufW = outBuf->width;
    const int bufH = outBuf->height;
    const float viewW = static_cast<float>(bufW);
    const float viewH = static_cast<float>(bufH);
    const float scaleX = viewW / static_cast<float>(out->fullBox.width);
    const float scaleY = viewH / static_cast<float>(out->fullBox.height);
    const float scaleAvg = 0.5f * (scaleX + scaleY);

    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const float timeSec = static_cast<float>((ts.tv_sec % 3600) + ts.tv_nsec * 1e-9);

    {
        EglContextGuard guard(m_eglDisplay, m_eglContext);
        if (!guard.ok()) {
            wlr_buffer_unlock(outBuf);
            wlr_output_state_finish(&outState);
            return false;
        }

        OutputFbo& sceneTarget = m_outputFbos[out->wl];
        const GLuint outFbo = ensureOutputFbo(sceneTarget, bufW, bufH)
                                  ? wlr_gles2_renderer_get_buffer_fbo(m_renderer, outBuf)
                                  : 0;
        if (!outFbo) {
            wlr_buffer_unlock(outBuf);
            wlr_output_state_finish(&outState);
            return false;
        }

        for (uint64_t expiredId : workspaces.takeExpiredSnapshotIds()) {
            auto sit = m_windowSnapshots.find(expiredId);
            if (sit != m_windowSnapshots.end()) {
                destroyOutputFbo(sit->second);
                m_windowSnapshots.erase(sit);
            }
        }

        glBindBuffer(GL_ARRAY_BUFFER, m_quadVbo);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

        // Collect visible windows early so raw snapshots can be updated before scene compositing
        std::vector<const ToplevelView*> ordered;
        if (!sessionLocked && windowLayer) {
            wlr_scene_node* child = nullptr;
            wl_list_for_each(child, &windowLayer->children, link) {
                auto* v = static_cast<const ToplevelView*>(child->data);
                if (v && v->mapped && v->output == out->wl &&
                    workspaces.isWorkspaceVisible(out, v->workspace)) {
                    ordered.push_back(v);
                }
            }
            if (config.windowAnimationsEnabled) {
                for (const ToplevelView* v : ordered) {
                    if (!v->surfaceTree || v->fullscreen) continue;
                    const Rect r = workspaces.viewRect(v, out);
                    const wlr_box geo = v->contentGeometry(r);
                    const int cw = (geo.width > 0) ? geo.width : r.width;
                    const int ch = (geo.height > 0) ? geo.height : r.height;
                    const int cwPx = std::clamp(static_cast<int>(std::lround(cw * scaleX)), 1, bufW);
                    const int chPx = std::clamp(static_cast<int>(std::lround(ch * scaleY)), 1, bufH);
                    OutputFbo& snap = m_windowSnapshots[v->id];
                    if (v->snapshotDirty || !snap.tex || snap.width != cwPx || snap.height != chPx) {
                        if (ensureOutputFbo(snap, cwPx, chPx)) {
                            glBindFramebuffer(GL_FRAMEBUFFER, snap.fbo);
                            glViewport(0, 0, cwPx, chPx);
                            glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
                            glClear(GL_COLOR_BUFFER_BIT);
                            const float localOffX = -static_cast<float>(r.x - out->fullBox.x) * scaleX;
                            const float localOffY = -static_cast<float>(r.y - out->fullBox.y) * scaleY;
                            WindowBufferVisitCtx cap{
                                this, scaleX, scaleY, localOffX, localOffY, 1.0f, 0.0f, 0.0f, out,
                                0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, false, 0, 0, timeSec, &config,
                                static_cast<float>(cwPx), static_cast<float>(chPx)};
                            wlr_scene_node_for_each_buffer(
                                &v->surfaceTree->node,
                                [](wlr_scene_buffer* sb, int, int, void* data) {
                                    auto* ctx = static_cast<WindowBufferVisitCtx*>(data);
                                    wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                                    if (!ss || isPopupSurfaceNode(ss)) return;
                                    ctx->renderer->drawSceneBuffer(
                                        sb, ctx->scaleX, ctx->scaleY, ctx->offsetX, ctx->offsetY,
                                        1.0f, 0.0f, 0.0f, ctx->out,
                                        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, false,
                                        0, 0, ctx->timeSec, *ctx->config, ctx->viewW, ctx->viewH);
                                },
                                &cap);
                            v->snapshotDirty = false;
                        }
                    }
                }
            }
        }

        glBindFramebuffer(GL_FRAMEBUFFER, sceneTarget.fbo);
        glViewport(0, 0, bufW, bufH);

        glClearColor(
            static_cast<float>(palette.background.redF()),
            static_cast<float>(palette.background.greenF()),
            static_cast<float>(palette.background.blueF()),
            1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        if (sessionLocked) {
            // Isolate screen content while locked: only draw lock surfaces above solid backdrop.
            drawTreeBuffers(lockLayer, scaleX, scaleY, out, viewW, viewH);
        } else {
            // 1. Wallpaper & bottom layer-shell surfaces
            drawTreeBuffers(bgLayer, scaleX, scaleY, out, viewW, viewH);
            drawTreeBuffers(bottomLayer, scaleX, scaleY, out, viewW, viewH);

            // 2. Build backdrop snapshot + Dual Kawase blur pyramid for translucent/effect windows
            const float blurOffset = 0.5f + (std::clamp(config.blurStrength, 0, 64) / 64.0f) * 1.25f;
            const bool hasClosingOnOut = std::any_of(
                workspaces.closingWindows().begin(), workspaces.closingWindows().end(),
                [&](const ClosingWindowAnim& c) {
                    return c.output == out->wl && workspaces.isWorkspaceVisible(out, c.workspace);
                });
            const bool wantBackdrop = (!ordered.empty() || hasClosingOnOut) && m_blur.isReady() &&
                                      (config.windowBlurEnabled || m_activeEffect != QStringLiteral("none"));
            if (wantBackdrop) {
                m_blur.build(out->wl, sceneTarget.tex, m_quadVbo, bufW, bufH,
                             config.windowBlurEnabled, config.windowBlurPasses, blurOffset, sceneTarget.fbo);
            }

            const float activeCol[4] = {
                static_cast<float>(palette.borderActive.redF()),
                static_cast<float>(palette.borderActive.greenF()),
                static_cast<float>(palette.borderActive.blueF()),
                1.0f,
            };
            const float inactiveCol[4] = {
                static_cast<float>(palette.borderInactive.redF()),
                static_cast<float>(palette.borderInactive.greenF()),
                static_cast<float>(palette.borderInactive.blueF()),
                1.0f,
            };

            std::vector<DrawnRect> drawnBoxes;
            for (const ToplevelView* v : ordered) {
                if (!v->surfaceTree) continue;
                const Rect r = workspaces.viewRect(v, out);
                const wlr_box geo = v->contentGeometry(r);
                const int contentW = (geo.width > 0) ? geo.width : r.width;
                const int contentH = (geo.height > 0) ? geo.height : r.height;
                // During a layout transition the clip rect is the interpolated
                // rect and the live buffers are stretched to fill it.
                const bool geomAnim = workspaces.isGeometryAnimating(v);
                const int cw = geomAnim ? r.width : contentW;
                const int ch = geomAnim ? r.height : contentH;
                const float geomScaleX =
                    (geomAnim && contentW > 0) ? static_cast<float>(cw) / static_cast<float>(contentW) : 1.0f;
                const float geomScaleY =
                    (geomAnim && contentH > 0) ? static_cast<float>(ch) / static_cast<float>(contentH) : 1.0f;
                const float xShiftPx = workspaces.workspaceShiftLogicalX(out, v->workspace) * scaleX;
                const float baseClipX = static_cast<float>(r.x - out->fullBox.x) * scaleX + xShiftPx;
                const float baseClipY = static_cast<float>(r.y - out->fullBox.y) * scaleY;
                const float baseClipW = static_cast<float>(cw) * scaleX;
                const float baseClipH = static_cast<float>(ch) * scaleY;

                const float animScale = v->openAnimActive ? (0.76f + 0.24f * v->openAnimProgress) : 1.0f;
                const float animAlpha = v->openAnimActive
                                            ? std::clamp(0.08f + 0.92f * v->openAnimProgress, 0.0f, 1.0f)
                                            : 1.0f;
                const float originX = baseClipX + 0.5f * baseClipW;
                const float originY = baseClipY + 0.5f * baseClipH;
                const float clipW = baseClipW * animScale;
                const float clipH = baseClipH * animScale;
                const float clipX = originX - 0.5f * clipW;
                const float clipY = originY - 0.5f * clipH;
                const float radiusPx = v->fullscreen ? 0.0f
                                                     : std::max(0, config.cornerRadius) * scaleAvg * animScale;

                const bool isFocused = (v == workspaces.focused());
                float opacity = isFocused
                                    ? static_cast<float>(config.activeWindowOpacity)
                                    : static_cast<float>(config.inactiveWindowOpacity);
                if (!v->fullscreen && isTerminalView(v, config.terminal)) {
                    opacity = std::min(opacity, static_cast<float>(config.terminalOpacity));
                }
                if (v->fullscreen) opacity = 1.0f;

                // Refresh blur pyramid if this window overlaps previously drawn windows (floating over tiled).
                if (wantBackdrop && !v->fullscreen) {
                    const bool overlapsLower = std::any_of(drawnBoxes.begin(), drawnBoxes.end(), [&](const DrawnRect& p) {
                        return clipX < p.x + p.w && clipX + clipW > p.x &&
                               clipY < p.y + p.h && clipY + clipH > p.y;
                    });
                    if (overlapsLower) {
                        m_blur.build(out->wl, sceneTarget.tex, m_quadVbo, bufW, bufH,
                                     config.windowBlurEnabled, config.windowBlurPasses, blurOffset, sceneTarget.fbo);
                    }
                }

                const GLuint blurTex = wantBackdrop ? m_blur.blurredTexture(out->wl) : 0;
                const GLuint sceneTex = wantBackdrop ? m_blur.snapshotTexture(out->wl) : 0;

                WindowBufferVisitCtx visit{
                    this, scaleX, scaleY, xShiftPx, 0.0f, animScale, originX, originY,
                    out, clipX, clipY, clipW, clipH,
                    radiusPx, opacity, animAlpha, wantBackdrop && !v->fullscreen,
                    blurTex, sceneTex, timeSec, &config, viewW, viewH, geomScaleX, geomScaleY};
                wlr_scene_node_for_each_buffer(
                    &v->surfaceTree->node,
                    [](wlr_scene_buffer* sb, int, int, void* data) {
                        auto* ctx = static_cast<WindowBufferVisitCtx*>(data);
                        wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                        if (!ss || isPopupSurfaceNode(ss)) return;
                        ctx->renderer->drawSceneBuffer(
                            sb, ctx->scaleX, ctx->scaleY, ctx->offsetX, ctx->offsetY,
                            ctx->animScale, ctx->originX, ctx->originY, ctx->out,
                            ctx->clipX, ctx->clipY, ctx->clipW, ctx->clipH,
                            ctx->radiusPx, ctx->opacity, ctx->animAlpha, ctx->hasBackdrop,
                            ctx->blurTex, ctx->sceneTex, ctx->timeSec, *ctx->config,
                            ctx->viewW, ctx->viewH, ctx->geomScaleX, ctx->geomScaleY);
                    },
                    &visit);

                const float bw = v->fullscreen ? 0.0f : std::max(0, config.borderWidth) * scaleAvg * animScale;
                const float* baseCol = isFocused ? activeCol : inactiveCol;
                const float borderCol[4] = {
                    baseCol[0] * animAlpha, baseCol[1] * animAlpha,
                    baseCol[2] * animAlpha, baseCol[3] * animAlpha};
                drawBorder(clipX, clipY, clipW, clipH, bw, radiusPx, borderCol, viewW, viewH);
                drawnBoxes.push_back(DrawnRect{clipX, clipY, clipW, clipH});
            }

            // 2b. Render closing window snapshot animations along the configured curve
            for (const ClosingWindowAnim& c : workspaces.closingWindows()) {
                if (c.output != out->wl || !workspaces.isWorkspaceVisible(out, c.workspace)) continue;
                auto snapIt = m_windowSnapshots.find(c.viewId);
                if (snapIt == m_windowSnapshots.end() || !snapIt->second.tex) continue;

                const float xShiftPx = workspaces.workspaceShiftLogicalX(out, c.workspace) * scaleX;
                const float baseX = static_cast<float>(c.rect.x - out->fullBox.x) * scaleX + xShiftPx;
                const float baseY = static_cast<float>(c.rect.y - out->fullBox.y) * scaleY;
                const float baseW = static_cast<float>(c.contentW) * scaleX;
                const float baseH = static_cast<float>(c.contentH) * scaleY;

                const float animScale = std::max(0.05f, 1.0f - 0.30f * c.progress);
                const float animAlpha = std::clamp(1.0f - c.progress, 0.0f, 1.0f);
                const float cw = baseW * animScale;
                const float ch = baseH * animScale;
                const float cx = baseX + 0.5f * baseW - 0.5f * cw;
                const float cy = baseY + 0.5f * baseH - 0.5f * ch;
                const float rad = c.radiusPx * scaleAvg * animScale;

                if (wantBackdrop) {
                    const bool overlapsLower = std::any_of(drawnBoxes.begin(), drawnBoxes.end(), [&](const DrawnRect& p) {
                        return cx < p.x + p.w && cx + cw > p.x && cy < p.y + p.h && cy + ch > p.y;
                    });
                    if (overlapsLower) {
                        m_blur.build(out->wl, sceneTarget.tex, m_quadVbo, bufW, bufH,
                                     config.windowBlurEnabled, config.windowBlurPasses, blurOffset, sceneTarget.fbo);
                    }
                }

                const GLuint blurTex = wantBackdrop ? m_blur.blurredTexture(out->wl) : 0;
                const GLuint sceneTex = wantBackdrop ? m_blur.snapshotTexture(out->wl) : 0;
                const float dstRect[4] = {cx, cy, cw, ch};
                static constexpr float kUnitUv[4] = {0.0f, 0.0f, 1.0f, 1.0f};
                drawSurfaceQuad(
                    m_surface2d, GL_TEXTURE_2D, snapIt->second.tex, GL_LINEAR, dstRect, kUnitUv,
                    cx, cy, cw, ch, rad, c.baseOpacity, animAlpha, false, wantBackdrop,
                    blurTex, sceneTex, timeSec, config, viewW, viewH);

                const float bw = std::max(0, config.borderWidth) * scaleAvg * animScale;
                const float* baseCol = c.focused ? activeCol : inactiveCol;
                const float borderCol[4] = {
                    baseCol[0] * animAlpha, baseCol[1] * animAlpha,
                    baseCol[2] * animAlpha, baseCol[3] * animAlpha};
                drawBorder(cx, cy, cw, ch, bw, rad, borderCol, viewW, viewH);
                drawnBoxes.push_back(DrawnRect{cx, cy, cw, ch});
            }

            // 3. Unclipped XDG popups & unmanaged X11 menus above windows
            for (const ToplevelView* v : ordered) {
                if (!v->surfaceTree) continue;
                const float xShiftPx = workspaces.workspaceShiftLogicalX(out, v->workspace) * scaleX;
                WindowBufferVisitCtx visit{
                    this, scaleX, scaleY, xShiftPx, 0.0f, 1.0f, 0.0f, 0.0f,
                    out, 0.0f, 0.0f, 0.0f, 0.0f,
                    0.0f, 1.0f, 1.0f, false, 0, 0, timeSec, &config, viewW, viewH};
                wlr_scene_node_for_each_buffer(
                    &v->surfaceTree->node,
                    [](wlr_scene_buffer* sb, int, int, void* data) {
                        auto* ctx = static_cast<WindowBufferVisitCtx*>(data);
                        wlr_scene_surface* ss = wlr_scene_surface_try_from_buffer(sb);
                        if (!ss || !isPopupSurfaceNode(ss)) return;
                        ctx->renderer->drawSceneBuffer(
                            sb, ctx->scaleX, ctx->scaleY, ctx->offsetX, ctx->offsetY,
                            1.0f, 0.0f, 0.0f, ctx->out,
                            0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, false,
                            0, 0, ctx->timeSec, *ctx->config, ctx->viewW, ctx->viewH);
                    },
                    &visit);
            }

            drawTreeBuffers(unmanagedLayer, scaleX, scaleY, out, viewW, viewH);

            // 4. Top & Overlay LayerShell layers
            drawTreeBuffers(topLayer, scaleX, scaleY, out, viewW, viewH);
            drawTreeBuffers(overlayLayer, scaleX, scaleY, out, viewW, viewH);
        }

        // 5. Blit offscreen FBO texture -> output swapchain buffer FBO
        glBindFramebuffer(GL_FRAMEBUFFER, outFbo);
        glViewport(0, 0, bufW, bufH);
        glDisable(GL_BLEND);

        glUseProgram(m_blit.id);
        glUniform2f(m_blit.uViewport, viewW, viewH);
        glUniform4f(m_blit.uRect, 0.0f, 0.0f, viewW, viewH);
        glUniform4f(m_blit.uSrcUv, 0.0f, 0.0f, 1.0f, 1.0f);
        glUniform2f(m_blit.uClipOrigin, 0.0f, 0.0f);

        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneTarget.tex);
        glUniform1i(m_blit.uTex, 0);

        glEnableVertexAttribArray(static_cast<GLuint>(m_blit.aPos));
        glVertexAttribPointer(static_cast<GLuint>(m_blit.aPos), 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(static_cast<GLuint>(m_blit.aPos));
        glBindTexture(GL_TEXTURE_2D, 0);

        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glUseProgram(0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glFlush();
    }

    if (wlr_render_pass* pass = wlr_renderer_begin_buffer_pass(m_renderer, outBuf, nullptr)) {
        wlr_output_add_software_cursors_to_render_pass(out->wl, pass, nullptr);
        wlr_render_pass_submit(pass);
    }

    wlr_output_state_set_buffer(&outState, outBuf);
    const bool committed = wlr_output_commit_state(out->wl, &outState);
    wlr_buffer_unlock(outBuf);
    wlr_output_state_finish(&outState);
    return committed;
}

} // namespace lightwm::comp

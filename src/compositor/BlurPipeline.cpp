#include "compositor/BlurPipeline.hpp"

#include <algorithm>
#include <vector>

namespace lightwm::comp {

namespace {

constexpr const char* kFallbackVert = R"(
attribute vec2 aPos;
uniform vec2 uViewport;
uniform vec4 uRect;
uniform vec4 uSrcUv;
uniform vec2 uClipOrigin;
varying vec2 vUv;
varying vec2 vLocalPos;
void main() {
    vec2 px = uRect.xy + aPos * uRect.zw;
    vec2 ndc = (px / uViewport) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUv = uSrcUv.xy + aPos * uSrcUv.zw;
    vLocalPos = px - uClipOrigin;
}
)";

constexpr const char* kFallbackBlit = R"(
precision mediump float;
uniform sampler2D uTex;
varying vec2 vUv;
void main() {
    gl_FragColor = texture2D(uTex, vUv);
}
)";

constexpr const char* kFallbackDown = R"(
precision mediump float;
uniform sampler2D uTex;
uniform vec2 uTexelSize;
uniform float uOffset;
varying vec2 vUv;
void main() {
    vec2 hp = uTexelSize * uOffset;
    vec4 sum = texture2D(uTex, vUv) * 4.0;
    sum += texture2D(uTex, vUv - hp);
    sum += texture2D(uTex, vUv + hp);
    sum += texture2D(uTex, vUv + vec2(hp.x, -hp.y));
    sum += texture2D(uTex, vUv - vec2(hp.x, -hp.y));
    gl_FragColor = sum * 0.125;
}
)";

constexpr const char* kFallbackUp = R"(
precision mediump float;
uniform sampler2D uTex;
uniform vec2 uTexelSize;
uniform float uOffset;
varying vec2 vUv;
void main() {
    vec2 hp = uTexelSize * uOffset;
    vec4 sum = texture2D(uTex, vUv + vec2(-hp.x * 2.0, 0.0));
    sum += texture2D(uTex, vUv + vec2(-hp.x, hp.y)) * 2.0;
    sum += texture2D(uTex, vUv + vec2(0.0, hp.y * 2.0));
    sum += texture2D(uTex, vUv + vec2(hp.x, hp.y)) * 2.0;
    sum += texture2D(uTex, vUv + vec2(hp.x * 2.0, 0.0));
    sum += texture2D(uTex, vUv + vec2(hp.x, -hp.y)) * 2.0;
    sum += texture2D(uTex, vUv + vec2(0.0, -hp.y * 2.0));
    sum += texture2D(uTex, vUv + vec2(-hp.x, -hp.y)) * 2.0;
    gl_FragColor = sum / 12.0;
}
)";

GLuint compileStage(GLenum type, const std::string& src) {
    GLuint s = glCreateShader(type);
    if (!s) return 0;
    const char* p = src.c_str();
    const GLint len = static_cast<GLint>(src.size());
    glShaderSource(s, 1, &p, &len);
    glCompileShader(s);
    GLint ok = GL_FALSE;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[512]{};
        glGetShaderInfoLog(s, sizeof(buf), nullptr, buf);
        wlr_log(WLR_ERROR, "BlurPipeline shader error: %s", buf);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

} // namespace

bool BlurPipeline::init(const SourceLoaderFn& loader) {
    shutdown();
    const std::string vert = loader ? loader("quad.vert", kFallbackVert) : kFallbackVert;
    const std::string blit = loader ? loader("blit.frag", kFallbackBlit) : kFallbackBlit;
    const std::string down = loader ? loader("kawase_down.frag", kFallbackDown) : kFallbackDown;
    const std::string up = loader ? loader("kawase_up.frag", kFallbackUp) : kFallbackUp;

    if (!compileProgram(m_copy, vert, blit) ||
        !compileProgram(m_down, vert, down) ||
        !compileProgram(m_up, vert, up)) {
        shutdown();
        return false;
    }
    m_ready = true;
    return true;
}

void BlurPipeline::shutdown() {
    for (auto& [out, t] : m_targets) {
        (void)out;
        destroyTargets(t);
    }
    m_targets.clear();
    destroyProgram(m_copy);
    destroyProgram(m_down);
    destroyProgram(m_up);
    m_ready = false;
}

void BlurPipeline::releaseOutput(wlr_output* output) {
    auto it = m_targets.find(output);
    if (it == m_targets.end()) return;
    destroyTargets(it->second);
    m_targets.erase(it);
}

bool BlurPipeline::compileProgram(Program& p, const std::string& vertSrc, const std::string& fragSrc) {
    GLuint vs = compileStage(GL_VERTEX_SHADER, vertSrc);
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[512]{};
        glGetProgramInfoLog(prog, sizeof(buf), nullptr, buf);
        wlr_log(WLR_ERROR, "BlurPipeline link error: %s", buf);
        glDeleteProgram(prog);
        return false;
    }

    p.id = prog;
    p.aPos = glGetAttribLocation(prog, "aPos");
    p.uViewport = glGetUniformLocation(prog, "uViewport");
    p.uRect = glGetUniformLocation(prog, "uRect");
    p.uSrcUv = glGetUniformLocation(prog, "uSrcUv");
    p.uClipOrigin = glGetUniformLocation(prog, "uClipOrigin");
    p.uTex = glGetUniformLocation(prog, "uTex");
    p.uTexelSize = glGetUniformLocation(prog, "uTexelSize");
    p.uOffset = glGetUniformLocation(prog, "uOffset");
    return true;
}

void BlurPipeline::destroyProgram(Program& p) {
    if (p.id) {
        glDeleteProgram(p.id);
        p.id = 0;
    }
}

bool BlurPipeline::ensureLevel(FboLevel& lvl, int width, int height) {
    const int w = std::max(1, width);
    const int h = std::max(1, height);
    if (lvl.fbo && lvl.tex && lvl.width == w && lvl.height == h) return true;

    if (lvl.fbo) glDeleteFramebuffers(1, &lvl.fbo);
    if (lvl.tex) glDeleteTextures(1, &lvl.tex);
    lvl.fbo = 0;
    lvl.tex = 0;

    glGenTextures(1, &lvl.tex);
    glBindTexture(GL_TEXTURE_2D, lvl.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &lvl.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, lvl.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lvl.tex, 0);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        glDeleteFramebuffers(1, &lvl.fbo);
        glDeleteTextures(1, &lvl.tex);
        lvl.fbo = 0;
        lvl.tex = 0;
        return false;
    }
    lvl.width = w;
    lvl.height = h;
    return true;
}

void BlurPipeline::destroyTargets(OutputTargets& t) {
    auto kill = [](FboLevel& l) {
        if (l.fbo) glDeleteFramebuffers(1, &l.fbo);
        if (l.tex) glDeleteTextures(1, &l.tex);
        l = {};
    };
    kill(t.snapshot);
    for (auto& m : t.mips) kill(m);
}

void BlurPipeline::drawQuadPass(
    const Program& prog,
    const FboLevel& dst,
    GLuint srcTex,
    int srcW,
    int srcH,
    float offset) {
    glBindFramebuffer(GL_FRAMEBUFFER, dst.fbo);
    glViewport(0, 0, dst.width, dst.height);

    const float vw = static_cast<float>(dst.width);
    const float vh = static_cast<float>(dst.height);

    glUseProgram(prog.id);
    glUniform2f(prog.uViewport, vw, vh);
    glUniform4f(prog.uRect, 0.0f, 0.0f, vw, vh);
    glUniform4f(prog.uSrcUv, 0.0f, 0.0f, 1.0f, 1.0f);
    glUniform2f(prog.uClipOrigin, 0.0f, 0.0f);
    if (prog.uTexelSize >= 0) {
        glUniform2f(prog.uTexelSize, 1.0f / std::max(1, srcW), 1.0f / std::max(1, srcH));
    }
    if (prog.uOffset >= 0) {
        glUniform1f(prog.uOffset, offset);
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, srcTex);
    glUniform1i(prog.uTex, 0);

    glEnableVertexAttribArray(static_cast<GLuint>(prog.aPos));
    glVertexAttribPointer(static_cast<GLuint>(prog.aPos), 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(static_cast<GLuint>(prog.aPos));
    glBindTexture(GL_TEXTURE_2D, 0);
}

bool BlurPipeline::build(
    wlr_output* output,
    GLuint srcTex,
    GLuint quadVbo,
    int width,
    int height,
    bool blurEnabled,
    int passes,
    float offset,
    GLuint restoreFbo) {
    if (!m_ready || !output || !srcTex || width <= 0 || height <= 0) return false;

    OutputTargets& tgt = m_targets[output];
    if (!ensureLevel(tgt.snapshot, width, height)) return false;

    glDisable(GL_BLEND);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo);

    // Capture full-res sharp backdrop snapshot for zero-feedback sampling.
    drawQuadPass(m_copy, tgt.snapshot, srcTex, width, height, 0.0f);

    if (blurEnabled) {
        const int steps = std::clamp(passes, 1, kMaxMips - 1);
        for (int i = 0; i <= steps; ++i) {
            const int mw = std::max(1, width >> (i + 1));
            const int mh = std::max(1, height >> (i + 1));
            if (!ensureLevel(tgt.mips[i], mw, mh)) return false;
        }

        // Downsample pyramid: snapshot -> mips[0] -> ... -> mips[steps]
        drawQuadPass(m_down, tgt.mips[0], tgt.snapshot.tex, tgt.snapshot.width, tgt.snapshot.height, offset);
        for (int i = 1; i <= steps; ++i) {
            drawQuadPass(m_down, tgt.mips[i], tgt.mips[i - 1].tex, tgt.mips[i - 1].width, tgt.mips[i - 1].height, offset);
        }

        // Upsample pyramid: mips[steps] -> ... -> mips[0]
        for (int i = steps; i >= 1; --i) {
            drawQuadPass(m_up, tgt.mips[i - 1], tgt.mips[i].tex, tgt.mips[i].width, tgt.mips[i].height, offset);
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, restoreFbo);
    glViewport(0, 0, width, height);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    return true;
}

GLuint BlurPipeline::blurredTexture(wlr_output* output) const {
    auto it = m_targets.find(output);
    if (it == m_targets.end()) return 0;
    return it->second.mips[0].tex ? it->second.mips[0].tex : it->second.snapshot.tex;
}

GLuint BlurPipeline::snapshotTexture(wlr_output* output) const {
    auto it = m_targets.find(output);
    if (it == m_targets.end()) return 0;
    return it->second.snapshot.tex;
}

} // namespace lightwm::comp

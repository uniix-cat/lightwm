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

// @EFFECT_HOOK
#ifndef LIGHTWM_EFFECT_HOOK
vec4 applyWindowEffect(vec4 surfaceCol, vec2 screenUv, vec2 localPos, vec2 clipSize, float radius, float dist) {
    vec4 fg = surfaceCol * uOpacity;
    if (uWindowBlurEnabled > 0.5 && fg.a < 0.999) {
        vec4 bg = texture2D(uBlurTex, clamp(screenUv, 0.001, 0.999));
        return vec4(fg.rgb + bg.rgb * (1.0 - fg.a), 1.0);
    }
    return fg;
}
#endif

void main() {
    vec4 col = texture2D(uTex, vUv);
    if (uForceOpaque > 0.5) {
        col.a = 1.0;
    }

    float dist = -100.0;
    float mask = 1.0;
    if (uClipSize.x > 0.0 && uClipSize.y > 0.0) {
        vec2 halfSize = 0.5 * uClipSize;
        float r = (uRadius > 0.0) ? min(uRadius, min(halfSize.x, halfSize.y)) : 0.0;
        dist = sdRoundedBox(vLocalPos - halfSize, halfSize, r);
        if (uRadius > 0.0) {
            mask = 1.0 - smoothstep(-0.6, 0.6, dist);
        } else {
            mask = step(dist, 0.5);
        }
    }

    vec4 shaded = (uHasBackdrop > 0.5)
        ? applyWindowEffect(col, vScreenUv, vLocalPos, uClipSize, uRadius, dist)
        : (col * uOpacity);

    gl_FragColor = shaded * (mask * uAnimAlpha);
}

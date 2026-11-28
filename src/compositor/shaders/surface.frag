#ifdef USE_EXTERNAL_OES
#extension GL_OES_EGL_image_external : require
precision mediump float;
uniform samplerExternalOES uTex;
#else
precision mediump float;
uniform sampler2D uTex;
#endif

uniform vec2 uClipSize;
uniform float uRadius;
uniform float uOpacity;
uniform float uForceOpaque;

varying vec2 vUv;
varying vec2 vLocalPos;

float sdRoundedBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

void main() {
    vec4 col = texture2D(uTex, vUv);
    if (uForceOpaque > 0.5) {
        col.a = 1.0;
    }

    float mask = 1.0;
    if (uClipSize.x > 0.0 && uClipSize.y > 0.0 && uRadius > 0.0) {
        vec2 halfSize = 0.5 * uClipSize;
        float r = min(uRadius, min(halfSize.x, halfSize.y));
        float dist = sdRoundedBox(vLocalPos - halfSize, halfSize, r);
        mask = 1.0 - smoothstep(-0.6, 0.6, dist);
    }

    gl_FragColor = col * (uOpacity * mask);
}

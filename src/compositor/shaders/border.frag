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
    if (uBorderWidth <= 0.0 || uBoxSize.x <= 0.0 || uBoxSize.y <= 0.0) {
        discard;
    }

    vec2 halfInner = 0.5 * uBoxSize;
    vec2 p = vLocalPos - halfInner;
    float innerR = (uRadius > 0.0) ? min(uRadius, min(halfInner.x, halfInner.y)) : 0.0;
    float outerR = (uRadius > 0.0) ? (innerR + uBorderWidth) : 0.0;

    float dInner = sdRoundedBox(p, halfInner, innerR);
    float dOuter = sdRoundedBox(p, halfInner + vec2(uBorderWidth), outerR);

    float outerCov = 1.0 - smoothstep(-0.6, 0.6, dOuter);
    float innerCov = smoothstep(-0.6, 0.6, dInner);
    float alpha = outerCov * innerCov;
    if (alpha <= 0.001) {
        discard;
    }

    gl_FragColor = uBorderColor * alpha;
}

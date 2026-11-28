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

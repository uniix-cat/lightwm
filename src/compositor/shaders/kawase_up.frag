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

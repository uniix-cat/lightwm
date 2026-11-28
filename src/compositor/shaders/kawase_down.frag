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

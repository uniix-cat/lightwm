vec4 applyWindowEffect(vec4 surfaceCol, vec2 screenUv, vec2 localPos, vec2 clipSize, float radius, float dist) {
    vec4 fg = surfaceCol * uOpacity;
    if (uWindowBlurEnabled > 0.5 && fg.a < 0.999) {
        vec4 bg = texture2D(uBlurTex, clamp(screenUv, 0.001, 0.999));
        return vec4(fg.rgb + bg.rgb * (1.0 - fg.a), 1.0);
    }
    return fg;
}

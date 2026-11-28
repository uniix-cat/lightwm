vec4 applyWindowEffect(vec4 surfaceCol, vec2 screenUv, vec2 localPos, vec2 clipSize, float radius, float dist) {
    vec4 fg = surfaceCol * uOpacity;
    float sheen = smoothstep(-3.5, -0.5, dist) * 0.10 * clamp(uEffectStrength, 0.0, 1.5);
    if (fg.a < 0.999 && uWindowBlurEnabled > 0.5) {
        vec4 blurBg = texture2D(uBlurTex, clamp(screenUv, 0.001, 0.999));
        vec3 rgb = fg.rgb + blurBg.rgb * (1.0 - fg.a) + vec3(1.0) * sheen;
        return vec4(clamp(rgb, 0.0, 1.0), 1.0);
    }
    return vec4(clamp(fg.rgb + vec3(1.0) * (sheen * fg.a), 0.0, 1.0), fg.a);
}

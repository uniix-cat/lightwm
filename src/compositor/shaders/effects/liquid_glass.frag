vec4 applyWindowEffect(vec4 surfaceCol, vec2 screenUv, vec2 localPos, vec2 clipSize, float radius, float dist) {
    vec4 fg = surfaceCol * uOpacity;
    float s = clamp(uEffectStrength, 0.0, 1.5);

    vec2 halfS = max(vec2(1.0), 0.5 * clipSize);
    float r = (radius > 0.0) ? min(radius, min(halfS.x, halfS.y)) : 0.0;
    vec2 rel = localPos - halfS;
    float dX = sdRoundedBox(rel + vec2(1.0, 0.0), halfS, r) - dist;
    float dY = sdRoundedBox(rel + vec2(0.0, 1.0), halfS, r) - dist;
    vec2 normal = vec2(dX, dY);
    float nLen = length(normal);
    normal = (nLen > 0.0001) ? (normal / nLen) : vec2(0.0);

    float rimWidth = clamp(28.0, 10.0, 0.28 * min(clipSize.x, clipSize.y));
    float rimT = smoothstep(-rimWidth, 0.0, dist);
    vec2 refrUv = screenUv - normal * (rimT * rimT * 0.022 * s);

    float rimEdge = smoothstep(-14.0, -1.0, dist) * (1.0 - smoothstep(-1.5, 0.5, dist));
    float lightAlign = abs(dot(normal, normalize(vec2(-0.65, -0.76))));
    float specular = (0.12 + 0.34 * lightAlign * lightAlign) * rimEdge * s;
    float fresnel = pow(rimT, 2.4) * 0.10 * s;

    if (fg.a < 0.999) {
        vec4 blurBg = texture2D(uBlurTex, clamp(refrUv, 0.001, 0.999));
        vec4 sharpRefr = texture2D(uSceneTex, clamp(refrUv, 0.001, 0.999));
        vec4 glassBg = (uWindowBlurEnabled > 0.5)
            ? mix(blurBg, sharpRefr, rimT * 0.42)
            : sharpRefr;
        vec3 rgb = fg.rgb + glassBg.rgb * (1.0 - fg.a);
        rgb += vec3(1.0) * (specular * 0.55 + fresnel);
        return vec4(clamp(rgb, 0.0, 1.0), 1.0);
    }

    vec3 opaqueRgb = fg.rgb + vec3(1.0) * (specular * 0.32);
    return vec4(clamp(opaqueRgb, 0.0, 1.0), fg.a);
}

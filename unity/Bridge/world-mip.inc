// Fetch only complete, opaque blocks inside this polygon's atlas bounds.
// Keep coverage and PS1 transparency class from the exact level-zero texel.
vec3 worldMip(sampler2D imageHD, vec2 coord, vec2 dx, vec2 dy,
              vec4 region, ivec4 bounds, vec3 base) {
    ivec2 size0 = textureSize(imageHD, 0);
    vec2 scale = vec2(size0) / region.zw;
    vec2 a = dx * scale, b = dy * scale;
    float footprint = max(dot(a,a), dot(b,b));
    if (footprint < 4.0) return base;
    int level = footprint >= 64.0 ? 3 : (footprint >= 16.0 ? 2 : 1);
    // Both uploaders support exact 2x2 reductions. Avoid fractional atlas
    // boundaries on odd-sized images and do not sample absent levels.
    int mask = size0.x | size0.y;
    if ((mask & 1) != 0) return base;
    level = min(level, (mask & 2) != 0 ? 1 : ((mask & 4) != 0 ? 2 : 3));
    int block = 1 << level;
    ivec2 texel = ivec2(floor(coord * vec2(size0 / block)));
    vec2 lo = vec2(texel * block);
    if (any(lessThan(lo, max(vec2(0), (vec2(bounds.xy)-region.xy)*scale))) ||
        any(greaterThan(lo+float(block), min(vec2(size0), (vec2(bounds.zw)+1.0-region.xy)*scale))))
        return base;
    vec4 coarse = texelFetch(imageHD, texel, level);
    return coarse.a == 1.0 ? coarse.rgb : base;
}

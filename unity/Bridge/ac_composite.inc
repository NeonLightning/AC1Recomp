// A composition uses native VRAM under each surviving replacement region.
// Pixel x takes source floor((2*x+1)*n/(2*w)). Inverting that integer
// inequality gives the first destination in each span, even for odd scales.
static uint32_t ac_span_edge(uint32_t i, uint32_t n, uint32_t w) {
    return (2u*i*w+n-1u)/(2u*n);
}

static void ac_expand_native(const HdTextureDrawQuery& query,
                             const std::array<uint16_t,256>& palette,
                             uint32_t width, uint32_t height, uint8_t* dst) {
    const uint32_t nw = query.u_last-query.u_first+1u;
    const uint32_t nh = query.v_last-query.v_first+1u;
    // native coordinates are 8 bit. compose() only enlarges the image,
    // and caps both output dimensions before entering this routine.
    uint32_t edges[257];
    for (uint32_t u=0; u<=nw; ++u) edges[u]=ac_span_edge(u,nw,width);
    const size_t stride = static_cast<size_t>(width)*4;
    for (uint32_t v=0; v<nh; ++v) {
        const uint32_t first=ac_span_edge(v,nh,height);
        const uint32_t limit=ac_span_edge(v+1,nh,height);
        uint8_t* row=dst+first*stride;
        for (uint32_t u=0; u<nw; ++u) {
            uint8_t color[4];
            native_pixel(query,palette,query.u_first+u,query.v_first+v,color);
            for (uint32_t x=edges[u]; x<edges[u+1]; ++x)
                std::memcpy(row+x*4,color,4);
        }
        for (uint32_t y=first+1; y<limit; ++y)
            std::memcpy(dst+y*stride,row,stride);
    }
}

// When the two grids agree, a sample is exactly at the center of one
// source pixel. Power-of-two enlargement makes that exact in double too.
// Linear filtering then has only one nonzero weight. Keep the original
// class conversion, including transparent RGB and PSX semitransparency.
template<bool Semi>
static void ac_replace_row(uint8_t* dst, const uint8_t* src, uint32_t count) {
    for (uint32_t x=0; x<count; ++x) {
        const uint8_t* p=src+4*x;
        const uint8_t a=replacement_class(p,Semi);
        dst[x*4+0]=a ? p[0] : 0;
        dst[x*4+1]=a ? p[1] : 0;
        dst[x*4+2]=a ? p[2] : 0;
        dst[x*4+3]=a;
    }
}
static bool ac_place_aligned(const HdTextureDrawQuery& query, const DuckTextureMatch& match,
                             const DuckTexturePixels& image,
                             uint32_t width, uint32_t height, uint8_t* dst) {
    const uint32_t nw=query.u_last-query.u_first+1u;
    const uint32_t nh=query.v_last-query.v_first+1u;
    const uint32_t sx=width/nw, sy=height/nh;
    if (!sx || !sy || (sx&(sx-1)) || (sy&(sy-1)) ||
        width!=sx*nw || height!=sy*nh ||
        image.width!=sx*match.source_width || image.height!=sy*match.source_height ||
        image.stride < static_cast<uint64_t>(image.width)*4) return false;
    const int64_t l=match.clip_u, t=match.clip_v;
    const int64_t r=l+match.clip_width, b=t+match.clip_height;
    if (l<query.u_first || t<query.v_first || r>query.u_last+1 || b>query.v_last+1 ||
        l<match.origin_u || t<match.origin_v ||
        r-match.origin_u>match.source_width || b-match.origin_v>match.source_height)
        return false;
    if (!match.clip_width || !match.clip_height) return true;
    const size_t dx=static_cast<size_t>(l-query.u_first)*sx;
    const size_t dy=static_cast<size_t>(t-query.v_first)*sy;
    const size_t ix=static_cast<size_t>(l-match.origin_u)*sx;
    const size_t iy=static_cast<size_t>(t-match.origin_v)*sy;
    for (uint32_t y=0; y<sy*match.clip_height; ++y) {
        const uint8_t* in=image.rgba+(iy+y)*image.stride+ix*4;
        uint8_t* out=dst+((dy+y)*width+dx)*4;
        if (match.key.semitransparent) ac_replace_row<true>(out,in,sx*match.clip_width);
        else ac_replace_row<false>(out,in,sx*match.clip_width);
    }
    return true;
}

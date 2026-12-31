// The same render thread that owns the normal cache accepts at most one
// candidate per present. Use only already pinned, immutable replacement data.
#include "ac_preload_render.hpp"
#include "ac_preload_hd_plan.hpp"

extern "C" uint64_t duck_texture_pack_pinned_page(DuckTexturePack*,uint64_t);
namespace {
namespace Hints=AcPreload::HD;
namespace Window=AcPreload::Render;
using UploadPage=int (*)(const GpuHdTextureImage*);
struct WarmPages {
    static constexpr size_t directLimit=48u<<20, regionLimit=24u<<20, totalLimit=64u<<20;
    const Hints::Job* plan=nullptr;
    uint64_t epoch=0;
    uint32_t window=0;
    size_t direct=0,cropped=0;
    unsigned next=0,cursor=0,prepared=0;
    std::array<bool,192> used{};
    std::array<uint64_t,192> accepted{};
    unsigned acceptedCount=0;
    bool current() const {
        return window==Window::job.load(std::memory_order_acquire);
    }
    void begin(uint32_t id) {
        *this={};
        epoch=generation;
        window=id;
        for (const auto& candidate:Hints::jobs) {
            if (candidate.revision!=Window::revision(id) || candidate.request!=Window::request(id)) continue;
            if (candidate.pages.offset+candidate.pages.count<=std::size(Hints::pageRefs) &&
                candidate.regions.offset+candidate.regions.count<=std::size(Hints::cropRefs) &&
                candidate.regions.count<=used.size()) plan=&candidate;
            break;
        }
    }
    void page(UploadPage upload) {
        const auto idx=Hints::pageRefs[plan->pages.offset+next++];
        if (idx>=std::size(Hints::pageKeys)) return;
        const auto key=duck_texture_pack_pinned_page(session->duck,Hints::pageKeys[idx]);
        if (!key) return;
        Lease lease;
        auto& px=lease.duck;
        if (duck_texture_pack_acquire_decoded(session->duck,key,&px)!=HD_TEXTURE_LOOKUP_FOUND ||
            !px.rgba || !px.height || !px.width || px.stride!=uint64_t(px.width)*4u) return;
        const auto size=uint64_t(px.stride)*px.height;
        if (size>directLimit-direct || !current()) return;
        GpuHdTextureImage image{};
        image.rgba=px.rgba;
        image.width=image.source_width=px.width;
        image.height=image.source_height=px.height;
        image.stride=px.stride;
        image.cache_key=key;
        image.generation=generation;
        image.alpha_mode=2;
        if (upload(&image)) direct+=size;
    }
    // A different mod or palette should continue through ordinary matching.
    // Missing and mixed-resolution parts never create an on-demand decode here.
    bool crop(const Hints::Region& r,UploadPage upload,bool& tried) {
        if (!r.bytes || r.bytes>regionLimit-cropped || r.bytes>totalLimit-direct-cropped) return false;
        const int limits[]={r.uv[0],r.uv[1],r.uv[2],r.uv[3]};
        HdTextureDrawQuery q{};
        if (!make_query(r.tp,r.cx,r.cy,limits,0,q) ||
            q.page_x+q.u_last/(4u>>q.depth)>=1024 || q.page_y+q.v_last>=512) return false;
        std::array<uint16_t,256> palette{};
        const auto header=composition_header(q,palette);
        if (header[2]!=r.source || header[3]!=r.palette) return false;
        std::array<DuckTextureMatch,kMaxParts> parts{};
        size_t count=0;
        if (duck_texture_pack_match_parts(session->duck,&q,r.semi,parts.data(),parts.size(),&count)
                !=HD_TEXTURE_LOOKUP_FOUND || !count || count>kMaxParts ||
            !duck_texture_pack_uniform_scale(session->duck,parts.data(),count)) return false;
        const auto& last=parts[count-1];
        if (last.clip_u<=q.u_first && last.clip_v<=q.v_first &&
            last.clip_u+last.clip_width>q.u_last && last.clip_v+last.clip_height>q.v_last) return false;
        DecodedParts pixels;
        for (size_t i=0;i<count;++i)
            if (duck_texture_pack_acquire_decoded(session->duck,parts[i].entry_id,&pixels.pixels[i])
                    !=HD_TEXTURE_LOOKUP_FOUND || !pixels.pixels[i].rgba) return false;
        const uint32_t w=q.u_last-q.u_first+1,h=q.v_last-q.v_first+1;
        const uint64_t sw=pixels.pixels[0].width/parts[0].source_width;
        const uint64_t sh=pixels.pixels[0].height/parts[0].source_height;
        if (w*sw>kCompositionDimension || h*sh>kCompositionDimension ||
            w*sw*h*sh*4!=r.bytes || !current()) return false;
        tried=true;
        auto sig=composition_signature(q,parts,count,palette);
        if (sig[2]!=r.source || sig[3]!=r.palette || !current()) return false;
        auto composed=compose(q,parts,pixels,count,std::move(sig),palette);
        if (!composed || composed->rgba.size()!=r.bytes || !current()) return false;
        // Blend rules can select different entries in another pack. Only
        // collapse two queries after both have resolved to the same image.
        const auto end=accepted.begin()+acceptedCount;
        if (std::find(accepted.begin(),end,composed->cache_key)!=end) return true;
        if (acceptedCount>=accepted.size()) return false;
        GpuHdTextureImage image{};
        image.rgba=composed->rgba.data();
        image.width=composed->width;
        image.height=composed->height;
        image.stride=image.width*4u;
        image.source_width=w;
        image.source_height=h;
        image.cache_key=composed->cache_key;
        image.generation=generation;
        image.alpha_mode=4;
        if (!upload(&image)) return false;
        accepted[acceptedCount++]=image.cache_key;
        cropped+=r.bytes;
        return true;
    }
    void pump(uint32_t id,UploadPage upload) {
        if (epoch!=generation || window!=id) begin(id);
        if (!plan) return;
        if (next<plan->pages.count) { page(upload); return; }
        // The first tick can also grant control, leaving no upload window.
        // Try during load and let each exact source and palette match decide
        // when the crop is usable. Unmatched cells stay on the normal path.
        if (!native_vram || prepared==plan->regions.count) return;
        using namespace std::chrono;
        const auto start=steady_clock::now();
        for (unsigned i=0;i<std::min<unsigned>(12,plan->regions.count);++i) {
            if (steady_clock::now()-start>=microseconds(350)) return;
            const auto slot=cursor++%plan->regions.count;
            if (used[slot]) continue;
            const auto index=Hints::cropRefs[plan->regions.offset+slot];
            bool tried=false;
            if (index<std::size(Hints::crops) && crop(Hints::crops[index],upload,tried)) {
                used[slot]=true;
                ++prepared;
                return;
            }
            if (tried) return;
        }
    }
};
} // namespace

extern "C" void ac_preload_hd_pump(int (*upload)(const GpuHdTextureImage*)) {
    const auto id=Window::job.load(std::memory_order_acquire);
    if (!id || !upload || !session || !session->duck || !session->replacements ||
        session->dump || session->beetle) return;
    static WarmPages hints;
    try { hints.pump(id,upload); }
    catch (...) { hints.plan=nullptr; }
}

// Standalone renderer-side acceptance test. Uses a synthetic split upload.
// Compile only this translation unit for the renderer so the private matching
// functions can be exercised without exporting a testing API in the player.
#include "../psxrecomp/runtime/src/gpu_hd_textures.cpp"
#include "../psxrecomp/runtime/src/png_write.h"
#include <cassert>
#include <fstream>
#include <iostream>

// The fixture has no GL thread. Verify the mode request and exercise the
// real mod index, image decoder, preload, reload and lookup code below.
static bool hd_active;
extern "C" void gl_renderer_set_hd_texture_mode(int enabled) { hd_active = enabled != 0; }
extern "C" void gl_renderer_clear_hd_texture_cache() {}
extern "C" void gl_renderer_render_thread_sync(const char*) {}

namespace {
FILE* open_texture(const std::filesystem::path& path) {
#ifdef _WIN32
    return _wfopen(path.c_str(),L"wb");
#else
    return std::fopen(path.c_str(),"wb");
#endif
}

uint64_t uploaded=0;
unsigned transfers=0;
std::vector<uint8_t> pixels;
int take(const GpuHdTextureImage* image) {
    assert(image && image->rgba && image->alpha_mode==4);
    assert(image->width==16 && image->height==16 && image->stride==64);
    ++transfers;
    uploaded=image->cache_key;
    pixels.assign(image->rgba,image->rgba+image->height*image->stride);
    return 1;
}

void coordinates() {
    for (unsigned axis=0;axis<2;++axis)
        for (int mask=0;mask<32;++mask)
            for (int offset=0;offset<32;++offset)
                for (const auto limits: {std::array<int,4>{0,0,255,255},
                                        std::array<int,4>{1,12,52,145},
                                        std::array<int,4>{13,19,13,19}}) {
                    int window=(mask<<(5*axis))|(offset<<(10+5*axis));
                    HdTextureDrawQuery q{};
                    assert(make_query(0,0,400,limits.data(),window,q));
                    int lo=255,hi=0;
                    for (int x=limits[axis];x<=limits[axis+2];++x) {
                        lo=std::min(lo,window_coord(x,mask,offset));
                        hi=std::max(hi,window_coord(x,mask,offset));
                    }
                    assert(lo==(axis?q.v_first:q.u_first) && hi==(axis?q.v_last:q.u_last));
                    assert((axis?q.u_first:q.v_first)==limits[1-axis]);
                    assert((axis?q.u_last:q.v_last)==limits[3-axis]);
                }
}
}

int main(int argc,char** argv) {
    namespace fs=std::filesystem;
    assert(argc==2);
    const auto root=fs::path(argv[1])/"fixture";
    assert(fs::create_directory(root));
    assert(fs::create_directory(root/"replacements"));
    std::ofstream(root/"config.yaml")<<"MaxVRAMWriteSplits: 2\n";
    std::vector<uint16_t> vram(1024*512);
    for (int y=0;y<16;++y) std::fill_n(vram.data()+1024*y,4,0x3210);
    vram[400*1024+1]=31;
    vram[400*1024+2]=992;
    vram[400*1024+3]=31744;
    gpu_hd_textures_bind_vram(vram.data());
    coordinates();
    DuckTextureKey key{};
    key.source_width_words=4;
    key.source_height=key.height=key.width=16;
    key.source_hash=duck_texture_hash_rect(vram.data(),vram.size(),0,0,4,16);
    key.palette_hash=duck_texture_hash_words_le(vram.data()+400*1024,4);
    key.palette_max=3;
    char name[192]{},error[512]{};
    assert(duck_texture_format_name(&key,name,sizeof(name)));
    const auto path=root/"replacements"/(std::string(name)+".png");
    FILE* file=open_texture(path);
    std::vector<uint8_t> original(16*16*4,255);
    original[3]=0;
    assert(file && png_write_rgba(file,original.data(),16,16)==1);
    assert(!std::fclose(file));

    session=std::make_unique<Session>();
    session->replacements=true;
    assert(duck_texture_pack_create(psx_path::utf8(root).c_str(),&session->duck,error,sizeof(error))==1);
    HdTexturePreloadResult result{};
    assert(duck_texture_pack_preload(session->duck,1u<<20,1,&result)==1);
    duck_texture_pack_track_upload(session->duck,0,0,4,16,vram.data(),vram.size());
    vram[1024]=0;
    duck_texture_pack_invalidate(session->duck,0,1,1,1);
    const int box[]={0,0,15,15};
    HdTextureDrawQuery q{};
    assert(make_query(0,0,400,box,0,q));
    std::array<uint16_t,256> palette{};
    const auto h=composition_header(q,palette);
    Hints::Region r{0,0,400,{0,0,15,15},0,1024,h[2],h[3]};
    Window::start(10,36);
    WarmPages batch;
    batch.begin(Window::job.load());
    bool tried=false;
    vram[0]^=1;
    assert(!batch.crop(r,take,tried) && !tried);
    vram[0]^=1;
    vram[400*1024+1]^=1;
    assert(!batch.crop(r,take,tried) && !tried);
    vram[400*1024+1]^=1;
    assert(batch.crop(r,take,tried) && tried && uploaded && pixels.size()==1024);
    assert(batch.cropped==1024 && session->diag.composition_builds==1 && transfers==1);
    auto alias=r;
    alias.tp|=0x60;
    alias.semi=1;
    assert(batch.crop(alias,take,tried));
    assert(batch.cropped==1024 && batch.acceptedCount==1 && transfers==1);
    batch.begin(Window::job.load());
    auto refuse=[](const GpuHdTextureImage*)->int{return 0;};
    assert(!batch.crop(alias,refuse,tried) && !batch.acceptedCount && !batch.cropped);
    assert(batch.crop(alias,take,tried));
    assert(batch.cropped==1024 && batch.acceptedCount==1 && transfers==2);
    GpuHdTextureImage drawn{};
    assert(gpu_hd_textures_acquire_draw(0,0,400,box,0,0,&drawn));
    assert(drawn.alpha_mode==4 && drawn.cache_key==uploaded);
    assert(!std::memcmp(pixels.data(),drawn.rgba,pixels.size()));
    assert(session->diag.composition_builds==1);
    gpu_hd_textures_release_image(&drawn);
    Window::clear();
    tried=false;
    assert(!batch.crop(r,take,tried) && !tried);
    // A pack with distinct semitransparent art must still receive both.
    session.reset();
    key.semitransparent=1;
    assert(duck_texture_format_name(&key,name,sizeof(name)));
    const auto other=root/"replacements"/(std::string(name)+".png");
    assert(other!=path);
    file=open_texture(other);
    for (size_t i=0;i<original.size();i+=4) original[i]=0;
    assert(file && png_write_rgba(file,original.data(),16,16)==1);
    assert(!std::fclose(file));
    session=std::make_unique<Session>();
    session->replacements=true;
    assert(duck_texture_pack_create(psx_path::utf8(root).c_str(),&session->duck,error,sizeof(error))==1);
    assert(duck_texture_pack_preload(session->duck,1u<<20,1,&result)==1);
    vram[1024]=0x3210;
    duck_texture_pack_track_upload(session->duck,0,0,4,16,vram.data(),vram.size());
    vram[1024]=0;
    duck_texture_pack_invalidate(session->duck,0,1,1,1);
    Window::start(10,50);
    batch.begin(Window::job.load());
    assert(batch.crop(r,take,tried));
    const auto first=uploaded;
    const auto opaque=pixels;
    assert(batch.crop(alias,take,tried));
    assert(uploaded!=first && pixels!=opaque && batch.cropped==2048);
    assert(batch.acceptedCount==2 && transfers==4);
    Window::clear();
    session.reset();
    // Two installed packages can supply different images. Dump output must
    // stay separate from their read-only roots, including after a reload.
    const auto a = root / "first", b = root / "second", c = root / "conflict";
    for (const auto& dir : {a,b,c}) fs::create_directory(dir);
    fs::copy_file(path, a / path.filename());
    fs::copy_file(other, b / other.filename());
    fs::copy_file(path, c / path.filename());
    const auto one = psx_path::utf8(a), two = psx_path::utf8(b), three = psx_path::utf8(c);
    const auto captures = psx_path::utf8(root / "captures");
    const char* mods[] = {one.c_str(),two.c_str(),three.c_str()};
    assert(gpu_hd_textures_configure_mods(mods,2,captures.c_str(),1,error,sizeof error));
    assert(hd_active && session->dump && session->replacements && fs::is_directory(root / "captures"));
    assert(!fs::exists(a / "dumps") && !fs::exists(a / "replacements"));
    auto counts = [](size_t total, size_t ambiguous) {
        DuckTexturePackInfo info{};
        duck_texture_pack_get_info(session->duck, &info);
        assert(info.replacement_count == total && info.ambiguous_count == ambiguous);
    };
    counts(2,0);
    assert(gpu_hd_textures_reload(error,sizeof error));
    counts(2,0);
    // Reproduce the same partial overwrite used by the reference draw.
    vram[1024]=0x3210;
    duck_texture_pack_track_upload(session->duck,0,0,4,16,vram.data(),vram.size());
    vram[1024]=0;
    duck_texture_pack_invalidate(session->duck,0,1,1,1);
    assert(gpu_hd_textures_acquire_draw(0,0,400,box,0,0,&drawn));
    assert(!std::memcmp(opaque.data(),drawn.rgba,opaque.size()));
    gpu_hd_textures_release_image(&drawn);
    assert(gpu_hd_textures_configure_mods(mods,3,captures.c_str(),0,error,sizeof error));
    counts(2,1);
    assert(gpu_hd_textures_configure_mods(nullptr,0,captures.c_str(),1,error,sizeof error));
    assert(session->dump && !session->replacements);
    counts(0,0);
    gpu_hd_textures_shutdown();
    assert(!hd_active);
    gpu_hd_textures_bind_vram(nullptr);
    std::cout<<"HD warm, alias, retry, first draw, source/palette mismatch, cancellation and window coordinates passed\n";
}

#include "ac_pack_paths.hpp"
#include "psx_path_utf8.h"
#include "duckstation_texture_pack.h"
#include "texture_image_decode.h"
#include "texture_pack_preload.hpp"
#define XXH_INLINE_ALL
#include "../third_party/xxhash.h"
#include "png_write.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <unistd.h>
#include <fcntl.h>
#endif

namespace fs = std::filesystem;
namespace {
constexpr size_t kWords = 1024u * 512u;
constexpr size_t kMaxEntries = 262144;
constexpr size_t kMaxUploads = 8192;
constexpr size_t kMaxRectCache = 256;
constexpr size_t kMaxDumps = 8192;
constexpr size_t kMaxDumpQueue = 8;
constexpr size_t kMaxDecodeQueue = 32;
constexpr size_t kDefaultBudget = 64u * 1024u * 1024u;
constexpr size_t kMaxEncoded = 64u * 1024u * 1024u;
constexpr size_t kMaxSnapshots = 64u * 1024u * 1024u;
constexpr size_t kMaxPaletteRecords = 8192;
constexpr size_t kMaxDumpBytes = 32u * 1024u * 1024u;
constexpr size_t kMaxParts = 64;

void error_text(char* dest, size_t capacity, const std::string& text) {
    if (dest && capacity) std::snprintf(dest, capacity, "%s", text.c_str());
}
std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return s;
}
std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
unsigned expansion(unsigned depth) { return depth == 0 ? 4 : depth == 1 ? 2 : 1; }
struct Rect { unsigned x, y, w, h; };
bool intersects(Rect a, Rect b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}
bool contains(Rect a, Rect b) {
    return b.x >= a.x && b.y >= a.y && b.x + b.w <= a.x + a.w && b.y + b.h <= a.y + a.h;
}
Rect intersection(Rect a, Rect b) {
    const unsigned x = std::max(a.x,b.x), y = std::max(a.y,b.y);
    const unsigned right = std::min(a.x+a.w,b.x+b.w), bottom = std::min(a.y+a.h,b.y+b.h);
    return {x,y,right > x ? right-x : 0,bottom > y ? bottom-y : 0};
}
Rect united(Rect a, Rect b) {
    if (!a.w || !a.h) return b;
    const unsigned x = std::min(a.x,b.x), y = std::min(a.y,b.y);
    return {x,y,std::max(a.x+a.w,b.x+b.w)-x,std::max(a.y+a.h,b.y+b.h)-y};
}
bool valid_rect(Rect r) { return r.w && r.h && r.x + r.w <= 1024 && r.y + r.h <= 512; }

template<class T> bool number(const std::string& text, T& value, int base = 10) {
    if (text.empty()) return false;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value, base);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}
bool dimensions(const std::string& s, uint16_t& w, uint16_t& h) {
    const size_t at = s.find('x');
    return at != std::string::npos && number(s.substr(0, at), w) &&
           number(s.substr(at + 1), h) && w && h;
}
bool valid_key(const DuckTextureKey& k) {
    if (k.kind > DUCK_TEXTURE_PAGE || k.depth > 2 || k.semitransparent > 1 ||
        !k.source_width_words || k.source_width_words > 1024 || !k.source_height ||
        k.source_height > 512 || !k.width || !k.height) return false;
    const unsigned ppw = expansion(k.depth);
    if (k.offset_x % ppw || k.width % ppw ||
        unsigned(k.offset_x) + k.width > unsigned(k.source_width_words) * ppw ||
        unsigned(k.offset_y) + k.height > k.source_height) return false;
    if (k.kind == DUCK_TEXTURE_PAGE && (k.source_width_words != 256 / ppw ||
        k.source_height != 256 || unsigned(k.offset_x) + k.width > 256 ||
        unsigned(k.offset_y) + k.height > 256)) return false;
    if (k.depth < 2 && (k.palette_min > k.palette_max ||
        k.palette_max >= (k.depth == 0 ? 16 : 256))) return false;
    return k.depth < 2 || (!k.palette_hash && !k.palette_min && !k.palette_max);
}
std::string stem(const DuckTextureKey& k) {
    char result[192];
    if (!duck_texture_format_name(&k, result, sizeof(result))) return {};
    return result;
}
bool query_rect(const HdTextureDrawQuery* q, Rect& r) {
    if (!q || !q->vram || q->vram_word_count < kWords || q->depth > 2 ||
        q->u_first > q->u_last || q->v_first > q->v_last ||
        q->page_x >= 1024 || q->page_x % 64 || q->page_y > 256 || q->page_y % 256)
        return false;
    const unsigned ppw = expansion(q->depth);
    // The rightmost page can hold an entire non-wrapping draw, e.g. a
    // 100-pixel P8 panel at word 960. Validate the requested footprint.
    r = {q->page_x + q->u_first / ppw, unsigned(q->page_y) + q->v_first,
         unsigned(q->u_last / ppw - q->u_first / ppw + 1),
         unsigned(q->v_last - q->v_first + 1)};
    return valid_rect(r);
}

uint64_t palette_hash(const HdTextureDrawQuery& q, unsigned first, unsigned last, bool& valid) {
    valid = false;
    if (q.depth == 2) { valid = true; return 0; }
    const unsigned full = q.depth == 0 ? 16 : 256;
    if (first > last || last >= full || q.clut_x >= 1024 || q.clut_y >= 512 || q.clut_x % 16)
        return 0;
    unsigned count = last - first + 1;
    if (first == 0 && last == full - 1) count = std::min(full, 1024u - q.clut_x);
    else if (q.clut_x + last >= 1024) return 0;
    /* Compatibility with the pinned upstream behavior: range length is used,
     * but min does not offset the hashed palette pointer. */
    valid = true;
    return duck_texture_hash_words_le(q.vram + q.clut_y * 1024 + q.clut_x, count);
}

enum DetailMode : uint8_t { kFullImage, kRgbDelta, kRgbaDelta };

struct Entry {
    DuckTextureKey key{};
    std::string path;
    bool ambiguous = false, traced = false;
    DetailMode detail = kFullImage;
    int rank = 0;
    uint64_t preload_owner = 0; // Verified alias, guarded by the worker mutex.
};
struct Observation {
    Rect used{}; /* Original source-space native words. */
    std::array<uint16_t,256> palette{};
    uint64_t palette_hash = 0;
    uint16_t palette_size = 0, clut_x = 0, clut_y = 0;
    uint16_t page_x = 0, page_y = 0;
    uint8_t depth = 0;
    bool semi = false;
};
struct Source {
    Rect rect{};
    uint64_t hash = 0;
    std::vector<uint16_t> words;
    std::vector<Observation> records;
    DuckTexturePack* dump_owner = nullptr;
    uint8_t kind = DUCK_TEXTURE_UPLOAD;
    bool used = false;
    bool dump_dirty = false;
};
struct Upload { std::shared_ptr<Source> source; Rect active{}; unsigned splits = 0; };
struct PageSource { std::shared_ptr<Source> source; uint8_t depth = 0; uint16_t clut_x = 0, clut_y = 0; };
struct CopyUpdate { Rect original, active; unsigned splits; };
// VRAM is 1024 by 512 words. An empty 32x32 tile proves the draw cannot
// invalidate a resident source, palette or lookup. A set bit only asks the
// exact overlap test below. Dropped cache entries may leave extra bits.
struct TrackedTiles {
    std::array<uint32_t,16> rows{};
    bool current = false;

    static uint32_t columns(Rect r) {
        return (UINT32_MAX << (r.x / 32)) & (UINT32_MAX >> (31 - (r.x + r.w - 1) / 32));
    }
    void add(Rect r) {
        if (!valid_rect(r)) return;
        const uint32_t mask = columns(r);
        for (unsigned y = r.y / 32; y <= (r.y + r.h - 1) / 32; ++y) rows[y] |= mask;
    }
    bool touches(Rect r) const {
        if (!r.w || !r.h) return false;
        const uint32_t mask = columns(r);
        for (unsigned y = r.y / 32; y <= (r.y + r.h - 1) / 32; ++y)
            if (rows[y] & mask) return true;
        return false;
    }
};

Rect match_page(const HdTextureDrawQuery& q) {
    // Only track and snapshot physical VRAM. Never walk into the next row.
    return {q.page_x,q.page_y,std::min(256 / expansion(q.depth),1024u - q.page_x),256};
}
Rect match_clut(const HdTextureDrawQuery& q) {
    return {q.clut_x,q.clut_y,std::min(q.depth == 0 ? 16u : 256u,1024u-q.clut_x),1};
}

struct RectHash { Rect rect; uint64_t hash; const uint16_t* vram; };
struct PageGroup {
    Rect texels;
    std::unordered_map<uint64_t, std::vector<size_t>> hashes;
};
struct MatchCache {
    HdTextureDrawQuery query;
    int st, status;
    std::vector<DuckTextureMatch> results;
    uint16_t next = 0;
};

// Index the same 256 FIFO entries. The bucket selects candidates only.
// Each link is a one-based slot number, so vector growth keeps it valid.
class MatchTable {
    static constexpr unsigned capacity = 256;
    std::array<uint16_t,512> heads{};
    std::vector<MatchCache> entries;
    unsigned oldest = 0;

    static unsigned bucket(const HdTextureDrawQuery& q, int st) {
        uint32_t uv = q.u_first | uint32_t(q.u_last) << 8 | uint32_t(q.v_first) << 16 | uint32_t(q.v_last) << 24;
        uint32_t page = q.page_x | uint32_t(q.page_y) << 10 | uint32_t(q.depth) << 20 | uint32_t(st != 0) << 22;
        uint32_t palette = q.clut_x | uint32_t(q.clut_y) << 16;
        return ((uv ^ (page * 0x85ebca6bu) ^ (palette * 0xc2b2ae35u)) * 0x9e3779b1u) >> 23;
    }
    void link(unsigned i) {
        auto& c = entries[i];
        auto& head = heads[bucket(c.query,c.st)];
        c.next = head;
        head = uint16_t(i+1);
    }

public:
    auto begin() const { return entries.begin(); }
    auto end() const { return entries.end(); }
    void clear() {
        if (entries.empty()) return;
        entries.clear();
        heads.fill(0);
        oldest = 0;
    }
    const MatchCache* find(const HdTextureDrawQuery& q, int st) const {
        for (uint16_t id = heads[bucket(q,st)]; id; id = entries[id-1].next) {
            const auto& c = entries[id-1];
            const auto& a = c.query;
            if (c.st == (st != 0) && a.vram == q.vram && a.page_x == q.page_x && a.page_y == q.page_y &&
                a.depth == q.depth && a.clut_x == q.clut_x && a.clut_y == q.clut_y &&
                a.u_first == q.u_first && a.u_last == q.u_last && a.v_first == q.v_first && a.v_last == q.v_last)
                return &c;
        }
        return nullptr;
    }
    const MatchCache& insert(MatchCache value) {
        unsigned i = unsigned(entries.size());
        if (i < capacity) {
            entries.push_back(std::move(value));
        } else {
            i = oldest;
            auto& old = entries[i];
            auto* id = &heads[bucket(old.query,old.st)];
            while (*id != i+1) id = &entries[*id-1].next;
            *id = old.next;
            old = std::move(value);
            oldest = (oldest+1) % capacity;
        }
        link(i);
        return entries[i];
    }
    template<class Predicate> void erase_if(Predicate remove) {
        if (std::none_of(begin(),end(),remove)) return;
        // Only an actual invalidation needs to compact the circular FIFO.
        std::rotate(entries.begin(),entries.begin()+oldest,entries.end());
        entries.erase(std::remove_if(entries.begin(),entries.end(),remove),entries.end());
        oldest = 0;
        heads.fill(0);
        for (unsigned i = 0; i < entries.size(); ++i) link(i);
    }
};
// Texture pages and uploads can name the same artwork. File length is
// only a candidate filter. Require an exact comparison before sharing
// an immutable decode, keeping each lookup key independent.
bool same_texture_file(const std::string& first, const std::string& second,
                       uintmax_t bytes) {
    std::ifstream a(fs::u8path(first),std::ios::binary);
    std::ifstream b(fs::u8path(second),std::ios::binary);
    std::array<char,16384> left, right;
    while (bytes) {
        const auto n = std::min<uintmax_t>(bytes,left.size());
        if (!a.read(left.data(),n) || !b.read(right.data(),n) ||
            std::memcmp(left.data(),right.data(),n)!=0) return false;
        bytes -= n;
    }
    return a.peek()==EOF && b.peek()==EOF && !a.bad() && !b.bad();
}

using Image = DecodedTextureImage;

// Validate immutable patch data once, off the draw path. A shared PNG can
// still be a valid ordinary image or match a different native footprint.
struct DetailSize {
    unsigned w = 0, h = 0;
    DetailMode mode = kFullImage;
    bool accepts(const Image& image) const {
        if (!w) return true;
        const unsigned scale = image.width / w;
        if (image.format != TextureImageFormat::Png || scale < 2 || scale > 4 ||
            image.width != w * scale || image.height != h * scale) return false;
        if (mode == kRgbaDelta)
            return image.png_rgba8 && image.width <= 2048 && image.height <= 2048;
        if (image.width > 1024 || image.height > 1024) return false;
        for (size_t i = 3; i < image.byte_size(); i += 4)
            if (image.rgba[i] != 255) return false;
        return true;
    }
};

struct Lease { std::shared_ptr<Image> image; };
enum class DecodeStatus { Queued, Loading, Ready, Failed };
struct Decode {
    DecodeStatus status = DecodeStatus::Queued;
    std::string path;
    std::shared_ptr<Image> image;
    uint64_t use = 0;
    bool pinned = false;   /* preloaded: never evicted */
    DetailSize detail;
};
struct Dump { fs::path path; std::shared_ptr<Image> image; };
struct DumpHistory { std::unordered_set<std::string> names; std::deque<std::string> order; };
/* png_write.h's C-compatible CRC table is mutable during initialization.
 * Different pack workers therefore serialize this TU's calls to the writer. */
std::mutex png_writer_mutex;
std::atomic<uint64_t> dump_sequence{static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count())};

FILE* create_exclusive(const fs::path& path) {
#ifdef _WIN32
    HANDLE handle = CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (handle == INVALID_HANDLE_VALUE) return nullptr;
    const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(handle),_O_BINARY | _O_WRONLY);
    if (fd < 0) { CloseHandle(handle); return nullptr; }
    FILE* file = _fdopen(fd,"wb");
    if (!file) _close(fd);
#else
    const int fd = ::open(path.c_str(),O_WRONLY | O_CREAT | O_EXCL,0600);
    if (fd < 0) return nullptr;
    FILE* file = ::fdopen(fd,"wb");
    if (!file) ::close(fd);
#endif
    return file;
}

bool publish_exclusive(const fs::path& temp, const fs::path& target) {
#ifdef _WIN32
    if (MoveFileExW(temp.c_str(),target.c_str(),0)) return true;
    const DWORD code = GetLastError();
    if (code != ERROR_ALREADY_EXISTS && code != ERROR_FILE_EXISTS) throw std::runtime_error("cannot publish texture dump PNG");
#else
    if (::link(temp.c_str(),target.c_str()) == 0) return true;
    if (errno != EEXIST) throw std::runtime_error("cannot publish texture dump PNG");
#endif
    return false;
}

struct Worker {
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::unordered_map<uint64_t, Decode> decoded;
    std::deque<uint64_t> decode_queue;
    std::deque<Dump> dump_queue;
    std::thread thread;
    size_t budget = kDefaultBudget, used = 0;
    size_t dump_bytes = 0;
    uint64_t tick = 0;
    uint64_t decoded_images = 0, decode_evictions = 0;
    size_t pinned_count = 0;   /* preloaded entries: outside the 512-entry cap */
    bool stop = false;
    bool dump_busy = false;
    std::string dump_error;
    ~Worker() {
        { std::lock_guard<std::mutex> lock(mutex); stop = true; }
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }
    void evict(size_t incoming) {
        while (used + incoming > budget) {
            auto candidate = decoded.end();
            for (auto it = decoded.begin(); it != decoded.end(); ++it)
                if (it->second.status == DecodeStatus::Ready && !it->second.pinned &&
                    (candidate == decoded.end() || it->second.use < candidate->second.use)) candidate = it;
            if (candidate == decoded.end()) break;
            used -= candidate->second.image->byte_size();
            ++decode_evictions;
            decoded.erase(candidate);
        }
    }
};

void worker_main(Worker* w) {
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
    for (;;) {
        uint64_t id = 0; std::string path; Dump dump; size_t budget = 0;
        DetailSize detail;
        {
            std::unique_lock<std::mutex> lock(w->mutex);
            w->wake.wait(lock, [&] { return w->stop || !w->decode_queue.empty() || !w->dump_queue.empty(); });
            /* Finish queued dumps on shutdown so the final frame is durable. */
            if (w->stop && w->dump_queue.empty()) return;
            if (!w->stop && w->dump_queue.empty() && !w->decode_queue.empty()) {
                id = w->decode_queue.front(); w->decode_queue.pop_front();
                auto it = w->decoded.find(id);
                if (it == w->decoded.end()) continue;
                it->second.status = DecodeStatus::Loading;
                path = it->second.path; budget = w->budget; detail = it->second.detail;
            } else {
                dump = std::move(w->dump_queue.front()); w->dump_queue.pop_front(); w->dump_busy = true;
                w->wake.notify_all();
            }
        }
        if (id) {
            std::shared_ptr<Image> image;
            try {
                std::ifstream input(fs::u8path(path), std::ios::binary | std::ios::ate);
                const auto length = input ? input.tellg() : std::streampos(-1);
                if (length > 0 && static_cast<uint64_t>(length) <= kMaxEncoded) {
                    std::vector<uint8_t> encoded(static_cast<size_t>(length));
                    input.seekg(0);
                    DecodedTextureImage decoded; std::string error;
                    if (input.read(reinterpret_cast<char*>(encoded.data()), length) &&
                        texture_image_decode(encoded.data(),encoded.size(),budget,decoded,error) && detail.accepts(decoded)) {
                        image = std::make_shared<Image>(std::move(decoded));
                    }
                }
            } catch (...) { image.reset(); }
            std::lock_guard<std::mutex> lock(w->mutex);
            auto it = w->decoded.find(id);
            if (it == w->decoded.end()) continue;
            if (image) w->evict(image->byte_size());
            if (!image || w->used + image->byte_size() > w->budget) { it->second.status = DecodeStatus::Failed; continue; }
            w->used += image->byte_size(); it->second.image = std::move(image);
            ++w->decoded_images;
            it->second.status = DecodeStatus::Ready; it->second.use = ++w->tick;
        } else {
            bool created = false;
            fs::path temporary = dump.path;
            temporary += ".partial-" + std::to_string(++dump_sequence);
            try {
                std::error_code ec;
                fs::create_directories(dump.path.parent_path(), ec);
                if (ec) throw std::runtime_error("cannot create texture dump directory: " + ec.message());
                if (!(fs::exists(dump.path,ec) && !ec)) {
                FILE* file = create_exclusive(temporary);
                if (!file) throw std::runtime_error("cannot create temporary texture dump PNG");
                created = true;
                bool success = false;
                try {
                    std::lock_guard<std::mutex> write_lock(png_writer_mutex);
                    success = png_write_rgba(file,dump.image->rgba.get(),dump.image->width,dump.image->height) != 0;
                } catch (...) { std::fclose(file); throw; }
                if (std::fclose(file) != 0 || !success) throw std::runtime_error("cannot write texture dump PNG");
                publish_exclusive(temporary,dump.path);
                fs::remove(temporary,ec);
                }
            } catch (const std::exception& e) {
                if (created) { std::error_code ignored; fs::remove(temporary,ignored); }
                std::lock_guard<std::mutex> lock(w->mutex); w->dump_error = e.what();
            } catch (...) {
                if (created) { std::error_code ignored; fs::remove(temporary,ignored); }
                std::lock_guard<std::mutex> lock(w->mutex); w->dump_error = "texture dump allocation failed";
            }
            {
                std::lock_guard<std::mutex> lock(w->mutex);
                w->dump_bytes -= dump.image->byte_size(); w->dump_busy = false;
            }
            w->wake.notify_all();
        }
    }
}
} // namespace

struct DuckTexturePack {
    // A full runtime scan bypasses mission preloading. A key-only trace
    // must exercise the normal loader, including its in-game display.
    const bool scan = std::getenv("AC1_RUNTIME_SCAN") != nullptr ||
                      std::getenv("AC1_TRACE_TEXTURE_KEYS") != nullptr;
    std::string root, diagnostic;
    mutable std::string reported_diagnostic;
    fs::path replacements, dumps;
    std::vector<Entry> entries;
    std::array<std::unordered_map<uint64_t, std::vector<size_t>>, 3> uploads_by_hash;
    std::array<std::unordered_map<uint64_t, PageGroup>, 3> page_groups;
    std::unordered_map<std::string, size_t> by_name;
    std::unordered_map<uint64_t, uint64_t> warm_pages;
    std::vector<Upload> uploads;
    std::vector<PageSource> pages;
    std::deque<std::shared_ptr<Source>> sources;
    std::vector<CopyUpdate> copy_updates;
    Rect copy_destination{};
    bool copy_pending = false;
    TrackedTiles tiles;
    std::vector<RectHash> rect_cache;
    MatchTable match_cache;
    std::shared_ptr<DumpHistory> dump_history = std::make_shared<DumpHistory>();
    DuckTextureConfig config{0,0,0,16,16,128,128,0,0,0,1,0,1,0,0};
    size_t snapshot_bytes = 0, palette_records = 0;
    size_t queued_dumps = 0;
    size_t snapshot_budget = kMaxSnapshots, rect_cache_limit = kMaxRectCache;
    uint64_t revision = 1;
    std::string lifecycle_error;
    size_t ignored = 0, ambiguous = 0;
    bool geometry_limit_reported = false, dump_limit_reported = false;
    unsigned dump_draw_tick = 0;
    std::chrono::steady_clock::time_point next_dump_checkpoint =
        std::chrono::steady_clock::now() + std::chrono::seconds(1);
    Worker worker;
};

namespace {
void note(DuckTexturePack& p, const std::string& s) {
    ++p.ignored;
    if (p.diagnostic.size() < 2048) p.diagnostic += (p.diagnostic.empty() ? "" : "; ") + s;
}
// The name hash is only a warm-up hint for an immutable, installed entry.
// Resolve collisions conservatively and never start a decode from this path.
static uint64_t page_name(const fs::path& path,const fs::path& root) {
    if (path.parent_path()!=root) return 0;
    const auto name=psx_path::utf8(path.filename());
    if (name.size()>255 || name.compare(0,8,"texpage-")) return 0;
    uint64_t h=14695981039346656037ull;
    for (unsigned char c:name) h=(h^c)*1099511628211ull;
    return h;
}
void add_entry(DuckTexturePack& p, const DuckTextureKey& key, const fs::path& path, DetailMode detail = kFullImage, int rank = 0) {
    const std::string name = stem(key);
    auto previous = p.by_name.find(name);
    if (previous != p.by_name.end()) {
        auto& entry = p.entries[previous->second];
        // Ranked folders arrive highest first. Lower suppliers cannot
        // poison the winning selector or claim its preload index.
        if (rank < entry.rank) return;
        if (!entry.ambiguous) { entry.ambiguous = true; ++p.ambiguous; }
        return;
    }
    if (p.entries.size() >= kMaxEntries) throw std::runtime_error("texture replacement entry limit (262144) exceeded");
    p.by_name.emplace(name, p.entries.size());
    if (key.kind == DUCK_TEXTURE_UPLOAD) p.uploads_by_hash[key.depth][key.source_hash].push_back(p.entries.size());
    else {
        const uint64_t geometry = (uint64_t(key.offset_x) << 48) | (uint64_t(key.offset_y) << 32) |
                                  (uint64_t(key.width) << 16) | key.height;
        PageGroup& group = p.page_groups[key.depth][geometry];
        group.texels = {key.offset_x, key.offset_y, key.width, key.height};
        group.hashes[key.source_hash].push_back(p.entries.size());
    }
    p.entries.push_back({key, psx_path::utf8(path), false, false, detail, rank});
    if (detail) return; // Warm pages have no native query for reconstruction.
    if (const auto tag=page_name(path,p.replacements)) {
        const auto added=p.warm_pages.emplace(tag,p.entries.size());
        if (!added.second) added.first->second=0;
    }
}
uint64_t cache_new_rect(DuckTexturePack& p, const HdTextureDrawQuery& q, Rect r) {
    const uint64_t value = duck_texture_hash_rect(q.vram, q.vram_word_count, r.x, r.y, r.w, r.h);
    if (p.rect_cache_limit) {
        if (p.rect_cache.size() >= p.rect_cache_limit) p.rect_cache.erase(p.rect_cache.begin());
        p.rect_cache.push_back({r, value, q.vram});
        p.tiles.add(r);
    }
    return value;
}
std::string unquote(std::string s) {
    s = trim(s);
    if (s.size() > 1 && ((s.front() == '\'' && s.back() == '\'') || (s.front() == '"' && s.back() == '"')))
        return s.substr(1, s.size() - 2);
    const auto comment = s.find(" #");
    return comment == std::string::npos ? s : trim(s.substr(0, comment));
}
bool image_extension(const fs::path& path) {
    const std::string ext = lower(psx_path::utf8(path.extension()));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp";
}
bool option(DuckTexturePack& p, const std::string& key, const std::string& value) {
    const std::pair<const char*,uint16_t DuckTextureConfig::*> integers[] = {
        {"MaxVRAMWriteSplits",&DuckTextureConfig::max_vram_write_splits},
        {"MaxVRAMWriteCoalesceWidth",&DuckTextureConfig::max_vram_write_coalesce_width},
        {"MaxVRAMWriteCoalesceHeight",&DuckTextureConfig::max_vram_write_coalesce_height},
        {"DumpTextureWidthThreshold",&DuckTextureConfig::texture_dump_width_threshold},
        {"DumpTextureHeightThreshold",&DuckTextureConfig::texture_dump_height_threshold},
        {"DumpVRAMWriteWidthThreshold",&DuckTextureConfig::vram_write_dump_width_threshold},
        {"DumpVRAMWriteHeightThreshold",&DuckTextureConfig::vram_write_dump_height_threshold}
    };
    for (const auto& item : integers) if (key == item.first) {
        uint16_t parsed = 0;
        if (number(value,parsed)) p.config.*item.second = parsed;
        else note(p,"invalid config.yaml integer: " + key);
        return true;
    }
    const std::pair<const char*,uint8_t DuckTextureConfig::*> booleans[] = {
        {"DumpTexturePages",&DuckTextureConfig::dump_texture_pages},
        {"DumpFullTexturePages",&DuckTextureConfig::dump_full_texture_pages},
        {"DumpTextureForceAlphaChannel",&DuckTextureConfig::dump_texture_force_alpha_channel},
        {"DumpVRAMWriteForceAlphaChannel",&DuckTextureConfig::dump_vram_write_force_alpha_channel},
        {"DumpC16Textures",&DuckTextureConfig::dump_c16_textures},
        {"ReducePaletteRange",&DuckTextureConfig::reduce_palette_range},
        {"ConvertCopiesToWrites",&DuckTextureConfig::convert_copies_to_writes},
        {"ReplacementScaleLinearFilter",&DuckTextureConfig::replacement_scale_linear_filter}
    };
    for (const auto& item : booleans) if (key == item.first) {
        const std::string parsed = lower(value);
        if (parsed == "true" || parsed == "1" || parsed == "yes" || parsed == "on") p.config.*item.second = 1;
        else if (parsed == "false" || parsed == "0" || parsed == "no" || parsed == "off") p.config.*item.second = 0;
        else note(p,"invalid config.yaml boolean: " + key);
        return true;
    }
    if (key == "MaxHashCacheEntries" || key == "MaxHashCacheVRAMUsageMB" || key == "MaxReplacementCacheVRAMUsage") {
        uint32_t parsed = 0;
        if (!number(value,parsed)) note(p,"invalid config.yaml cache limit: " + key);
        else if (key == "MaxHashCacheEntries") p.rect_cache_limit = std::min<size_t>(parsed,4096);
        else if (key == "MaxHashCacheVRAMUsageMB") p.snapshot_budget = std::min<uint64_t>(uint64_t(parsed)*1024*1024,kMaxSnapshots);
        else p.worker.budget = std::min<uint64_t>(uint64_t(parsed)*1024*1024,kDefaultBudget);
        return true;
    }
    return false;
}
void load_config(DuckTexturePack& p, const fs::path& path) {
    std::error_code ec;
    if (!fs::exists(path, ec)) return;
    if (fs::file_size(path, ec) > 1024 * 1024 || ec) { note(p, "config.yaml exceeds 1 MiB"); return; }
    std::ifstream file(path); std::string line; bool aliases = false;
    while (std::getline(file, line)) {
        const std::string text = trim(line);
        if (text.empty() || text.front() == '#') continue;
        if (line.size() > 4096) { note(p, "oversized config.yaml line"); continue; }
        const auto colon = text.find(':');
        if (colon == std::string::npos) { note(p, "unsupported config.yaml syntax"); continue; }
        const std::string key = unquote(text.substr(0, colon));
        std::string value = unquote(text.substr(colon + 1));
        const bool indented = line.front() == ' ' || line.front() == '\t';
        if (!indented) {
            aliases = key == "Aliases";
            if (!aliases && !option(p,key,value)) note(p,"unsupported config.yaml option: " + key);
            continue;
        }
        if (!aliases) { note(p,"unsupported nested config.yaml option: " + key); continue; }
        DuckTextureKey parsed{};
        if (!duck_texture_parse_name(key.c_str(), &parsed)) { note(p, "invalid alias key"); continue; }
        if (value == "|" || value == "|-" || value == ">" || value == ">-") {
            if (!std::getline(file, line) || line.find_first_not_of(" \t") < 4) { note(p, "unsupported alias block"); continue; }
            value = trim(line);
        }
        fs::path relative = fs::u8path(value);
        bool unsafe = relative.empty() || relative.is_absolute() || relative.has_root_name();
        for (const auto& part : relative) if (part == "..") unsafe = true;
        if (unsafe || !image_extension(relative)) { note(p, "unsupported alias path"); continue; }
        const fs::path target = p.replacements / relative;
        if (!fs::is_regular_file(target, ec) || ec) { note(p, "alias target missing"); ec.clear(); continue; }
        const auto old = p.by_name.find(stem(parsed));
        /* A direct canonical filename takes precedence over an alias. */
        if (old == p.by_name.end()) add_entry(p, parsed, target);
    }
}

uint64_t snapshot_hash(const Source& source, Rect crop) {
    XXH3_state_t state; XXH3_64bits_reset(&state);
    std::array<uint8_t,2048> bytes{};
    for (unsigned y = crop.y; y < crop.y+crop.h; ++y) {
        const uint16_t* row = source.words.data()+size_t(y)*source.rect.w+crop.x;
        for (unsigned x = 0; x < crop.w; ++x) { bytes[2*x] = row[x]&255; bytes[2*x+1] = row[x]>>8; }
        XXH3_64bits_update(&state,bytes.data(),crop.w*2);
    }
    return XXH3_64bits_digest(&state);
}
bool enqueue_dump(DuckTexturePack& p, const std::string& name, std::shared_ptr<Image> image) {
    if (p.dump_history->names.count(name)) return true;
    Worker& w = p.worker;
    std::unique_lock<std::mutex> lock(w.mutex);
    if (!w.thread.joinable()) w.thread = std::thread(worker_main,&w);
    const size_t bytes = image->byte_size();
    w.wake.wait(lock,[&] { return !w.dump_error.empty() ||
        (w.dump_queue.size() < kMaxDumpQueue && w.dump_bytes+bytes <= kMaxDumpBytes); });
    if (!w.dump_error.empty()) { p.lifecycle_error = w.dump_error; return false; }
    /* Bound metadata without permanently stopping authoring. Old names may
     * be requeued, but exclusive publication still preserves existing files. */
    if (p.dump_history->names.size() >= kMaxDumps) { p.dump_history->names.erase(p.dump_history->order.front()); p.dump_history->order.pop_front(); }
    p.dump_history->names.insert(name); p.dump_history->order.push_back(name);
    w.dump_bytes += bytes;
    w.dump_queue.push_back({p.dumps/(name+".png"),std::move(image)});
    ++p.queued_dumps;
    w.wake.notify_one();
    return true;
}
bool finalize_source(DuckTexturePack& p, Source& source, bool keep_observations = false) {
    if (source.dump_owner != &p) return true;
    bool success = true;
    for (const Observation& record : source.records) {
        const unsigned ppw = expansion(record.depth);
        Rect crop = record.used;
        if (source.kind == DUCK_TEXTURE_PAGE && p.config.dump_full_texture_pages)
            crop = {0,0,source.rect.w,source.rect.h};
        if (record.depth == 2 && !p.config.dump_c16_textures) continue;
        if (crop.w*ppw < p.config.texture_dump_width_threshold || crop.h < p.config.texture_dump_height_threshold) continue;
        DuckTextureKey key{};
        key.kind = source.kind; key.depth = record.depth;
        key.semitransparent = record.semi && !p.config.dump_texture_force_alpha_channel;
        key.source_hash = source.kind == DUCK_TEXTURE_UPLOAD ? source.hash : snapshot_hash(source,crop);
        // Page names describe the nominal page, even if the readable crop
        // ends at the physical edge of VRAM. Uploads keep their real width.
        key.source_width_words = static_cast<uint16_t>(
            source.kind == DUCK_TEXTURE_PAGE ? 256 / ppw : source.rect.w);
        key.source_height = static_cast<uint16_t>(source.rect.h);
        key.offset_x = static_cast<uint16_t>(crop.x*ppw); key.offset_y = static_cast<uint16_t>(crop.y);
        key.width = static_cast<uint16_t>(crop.w*ppw); key.height = static_cast<uint16_t>(crop.h);
        key.palette_hash = record.palette_hash;
        if (record.depth < 2) {
            unsigned minimum = 0, maximum = record.depth == 0 ? 15 : 255;
            if (p.config.reduce_palette_range) {
                minimum = maximum; maximum = 0;
                const unsigned mask = record.depth == 0 ? 15 : 255;
                const unsigned bits = record.depth == 0 ? 4 : 8;
                for (unsigned y = crop.y; y < crop.y+crop.h; ++y)
                    for (unsigned x = crop.x; x < crop.x+crop.w; ++x) {
                        const uint16_t word = source.words[size_t(y)*source.rect.w+x];
                        for (unsigned n = 0; n < ppw; ++n) {
                            const unsigned index = (word>>(n*bits))&mask;
                            minimum = std::min(minimum,index); maximum = std::max(maximum,index);
                        }
                    }
                minimum = std::min<unsigned>(minimum,record.palette_size-1);
                maximum = std::min<unsigned>(maximum,record.palette_size-1);
                /* Pinned upstream hashes the FIRST range-size entries, not an
                 * offset into the palette. Keep that wire-format quirk. */
                key.palette_hash = duck_texture_hash_words_le(record.palette.data(),maximum-minimum+1);
            }
            key.palette_min = static_cast<uint8_t>(minimum); key.palette_max = static_cast<uint8_t>(maximum);
        }
        const std::string name = stem(key);
        if (name.empty() || p.dump_history->names.count(name)) continue;
        auto image = std::make_shared<Image>(); image->width = key.width; image->height = key.height;
        image->allocate();
        for (unsigned y = 0; y < image->height; ++y) for (unsigned x = 0; x < image->width; ++x) {
            uint16_t color = source.words[size_t(crop.y+y)*source.rect.w+crop.x+x/ppw];
            if (record.depth < 2) {
                const unsigned bits = record.depth == 0 ? 4 : 8;
                const unsigned index = (color>>((x%ppw)*bits))&(record.depth == 0 ? 15 : 255);
                color = record.palette[index];
            }
            uint8_t* pixel = image->rgba.get()+(size_t(y)*image->width+x)*4;
            for (unsigned c = 0; c < 3; ++c) pixel[c] = static_cast<uint8_t>((((color>>(5*c))&31)*255+15)/31);
            pixel[3] = p.config.dump_texture_force_alpha_channel ? 255 : color == 0 ? 0 :
                key.semitransparent && (color&0x8000) ? 143 : 255;
        }
        if (!enqueue_dump(p,name,std::move(image))) success = false;
    }
    if (success) {
        source.dump_dirty = false;
        if (!keep_observations) { p.palette_records -= source.records.size(); source.records.clear(); }
    }
    return success;
}
void retire_unused(DuckTexturePack& p) {
    /* One pass over the residency records, then one over the sources: this
     * runs on every VRAM write, and a per-source scan of up to kMaxUploads
     * records each cost ~140 ms a frame after a course load filled them. */
    std::unordered_set<const Source*> resident;
    resident.reserve(p.uploads.size() + p.pages.size());
    for (const auto& upload : p.uploads) resident.insert(upload.source.get());
    for (const auto& page : p.pages) resident.insert(page.source.get());
    for (auto it = p.sources.begin(); it != p.sources.end();) {
        if (resident.count(it->get())) { ++it; continue; }
        if (!finalize_source(p,**it)) {
            /* Keep failed pending records bounded and visible to the caller. */
            p.lifecycle_error = p.lifecycle_error.empty() ? "texture dump could not be finalized" : p.lifecycle_error;
            ++it; continue;
        }
        p.snapshot_bytes -= (*it)->words.size()*sizeof(uint16_t); it = p.sources.erase(it);
    }
}
std::shared_ptr<Source> capture_source(DuckTexturePack& p, Rect rect, const uint16_t* vram, uint8_t kind) {
    const size_t bytes = size_t(rect.w)*rect.h*sizeof(uint16_t);
    if (bytes > p.snapshot_budget) {
        p.lifecycle_error = "upload snapshot exceeds bounded authoring budget";
        return {};
    }
    while (p.snapshot_bytes+bytes > p.snapshot_budget || p.uploads.size() >= kMaxUploads || p.sources.size() >= kMaxUploads) {
        if (p.sources.empty()) return {};
        const auto victim = p.sources.front();
        if (!finalize_source(p,*victim)) return {};
        p.uploads.erase(std::remove_if(p.uploads.begin(),p.uploads.end(),[&](const Upload& u) { return u.source == victim; }),p.uploads.end());
        p.pages.erase(std::remove_if(p.pages.begin(),p.pages.end(),[&](const PageSource& u) { return u.source == victim; }),p.pages.end());
        p.snapshot_bytes -= victim->words.size()*sizeof(uint16_t); p.sources.pop_front();
        p.match_cache.clear();
    }
    // Source rectangles also cover every split from an upload or copy.
    p.tiles.add(rect);
    auto source = std::make_shared<Source>(); source->rect = rect; source->kind = kind; source->dump_owner = &p;
    source->words.resize(size_t(rect.w)*rect.h);
    for (unsigned y = 0; y < rect.h; ++y)
        std::copy_n(vram+(rect.y+y)*1024+rect.x,rect.w,source->words.data()+size_t(y)*rect.w);
    source->hash = duck_texture_hash_words_le(source->words.data(),source->words.size());
    p.snapshot_bytes += bytes; p.sources.push_back(source);
    return source;
}
bool record_usage(DuckTexturePack& p, Source& source, Rect global, const HdTextureDrawQuery& q, bool semi) {
    source.used = true;
    Observation current{}; current.depth = q.depth; current.semi = semi;
    current.page_x = q.page_x; current.page_y = q.page_y;
    current.clut_x = q.clut_x; current.clut_y = q.clut_y;
    current.used = {global.x-source.rect.x,global.y-source.rect.y,global.w,global.h};
    if (q.depth < 2) {
        if (q.clut_x >= 1024 || q.clut_x%16 || q.clut_y >= 512) return false;
        current.palette_size = static_cast<uint16_t>(std::min(q.depth == 0 ? 16u : 256u,1024u-q.clut_x));
        std::copy_n(q.vram+q.clut_y*1024+q.clut_x,current.palette_size,current.palette.data());
        current.palette_hash = duck_texture_hash_words_le(current.palette.data(),current.palette_size);
    }
    for (Observation& previous : source.records) {
        if (previous.depth != current.depth || previous.palette_hash != current.palette_hash ||
            previous.palette != current.palette || (q.depth < 2 &&
            (previous.clut_x != q.clut_x || previous.clut_y != q.clut_y))) continue;
        const Rect combined = united(previous.used,current.used);
        const bool changed = combined.x != previous.used.x || combined.y != previous.used.y ||
            combined.w != previous.used.w || combined.h != previous.used.h || (!previous.semi && semi);
        previous.used = combined; previous.semi |= semi;
        source.dump_dirty |= changed;
        return changed;
    }
    if (p.palette_records >= kMaxPaletteRecords) {
        for (const auto& saved : p.sources) if (saved->dump_owner == &p && !saved->records.empty()) {
            if (!finalize_source(p,*saved)) return false;
            if (p.palette_records < kMaxPaletteRecords) break;
        }
    }
    if (p.palette_records >= kMaxPaletteRecords) { p.lifecycle_error = "palette record budget exhausted"; return false; }
    if (source.kind == DUCK_TEXTURE_PAGE && current.depth < 2)
        p.tiles.add({current.clut_x,current.clut_y,current.palette_size,1});
    source.records.push_back(std::move(current)); ++p.palette_records;
    source.dump_dirty = true;
    return true;
}
} // namespace

extern "C" {
int duck_texture_parse_name(const char* filename, DuckTextureKey* out) {
    if (!filename || !out) return 0;
    try {
        std::string text(filename);
        if (text.size() > 192 || text.find_first_of("/\\") != std::string::npos) return 0;
        const auto dot = text.find('.');
        if (dot != std::string::npos) {
            if (!image_extension(fs::u8path(text))) return 0;
            text.resize(dot);
        }
        std::vector<std::string> parts;
        size_t begin = 0;
        for (size_t at = 0; at <= text.size(); ++at) if (at == text.size() || text[at] == '-') {
            parts.push_back(text.substr(begin, at - begin)); begin = at + 1;
        }
        if (parts.size() != 7 && parts.size() != 10) return 0;
        DuckTextureKey k{};
        if (parts[0] == "texupload") k.kind = DUCK_TEXTURE_UPLOAD;
        else if (parts[0] == "texpage") k.kind = DUCK_TEXTURE_PAGE;
        else return 0;
        std::string mode = parts[1];
        if (mode.size() > 2 && mode.substr(0, 2) == "ST") { k.semitransparent = 1; mode.erase(0, 2); }
        if (mode == "P4") k.depth = 0; else if (mode == "P8") k.depth = 1; else if (mode == "C16") k.depth = 2; else return 0;
        if (parts[2].size() != 16 || !number(parts[2], k.source_hash, 16)) return 0;
        size_t field = 3;
        if (k.depth < 2) {
            if (parts.size() != 10 || parts[3].size() != 16 || !number(parts[3], k.palette_hash, 16)) return 0;
            ++field;
        } else if (parts.size() != 7) return 0;
        if (!dimensions(parts[field++], k.source_width_words, k.source_height) ||
            !number(parts[field++], k.offset_x) || !number(parts[field++], k.offset_y) ||
            !dimensions(parts[field++], k.width, k.height)) return 0;
        if (k.depth < 2) {
            unsigned a = 0, b = 0;
            if (parts[field].empty() || parts[field][0] != 'P' || !number(parts[field].substr(1), a) ||
                !number(parts[field + 1], b) || a > 255 || b > 255) return 0;
            k.palette_min = static_cast<uint8_t>(a); k.palette_max = static_cast<uint8_t>(b);
        }
        if (!valid_key(k)) return 0;
        *out = k; return 1;
    } catch (...) { return 0; }
}

int duck_texture_format_name(const DuckTextureKey* k, char* out, size_t capacity) {
    if (!k || !out || !capacity || !valid_key(*k)) return 0;
    const char* kind = k->kind == DUCK_TEXTURE_UPLOAD ? "texupload" : "texpage";
    const char* mode = k->depth == 0 ? "P4" : k->depth == 1 ? "P8" : "C16";
    const char* st = k->semitransparent ? "ST" : "";
    int count;
    if (k->depth < 2) count = std::snprintf(out, capacity,
        "%s-%s%s-%016llX-%016llX-%ux%u-%u-%u-%ux%u-P%u-%u", kind, st, mode,
        static_cast<unsigned long long>(k->source_hash), static_cast<unsigned long long>(k->palette_hash),
        k->source_width_words, k->source_height, k->offset_x, k->offset_y, k->width, k->height, k->palette_min, k->palette_max);
    else count = std::snprintf(out, capacity, "%s-%s%s-%016llX-%ux%u-%u-%u-%ux%u", kind, st, mode,
        static_cast<unsigned long long>(k->source_hash), k->source_width_words, k->source_height,
        k->offset_x, k->offset_y, k->width, k->height);
    return count >= 0 && static_cast<size_t>(count) < capacity;
}

uint64_t duck_texture_hash_words_le(const uint16_t* words, size_t count) {
    if ((!words && count) || count > kWords) return 0;
    XXH3_state_t state;
    XXH3_64bits_reset(&state);
    std::array<uint8_t, 2048> bytes{};
    while (count) {
        const size_t chunk = std::min(count, bytes.size() / 2);
        for (size_t i = 0; i < chunk; ++i) { bytes[2 * i] = words[i] & 255; bytes[2 * i + 1] = words[i] >> 8; }
        XXH3_64bits_update(&state, bytes.data(), chunk * 2);
        words += chunk; count -= chunk;
    }
    return XXH3_64bits_digest(&state);
}
uint64_t duck_texture_hash_rect(const uint16_t* vram, size_t count, uint16_t x, uint16_t y,
                               uint16_t width, uint16_t height) {
    if (!vram || count < kWords || !valid_rect({x, y, width, height})) return 0;
    XXH3_state_t state; XXH3_64bits_reset(&state);
    std::array<uint8_t, 2048> bytes{};
    for (unsigned row = 0; row < height; ++row) {
        const uint16_t* src = vram + (y + row) * 1024 + x;
        for (unsigned i = 0; i < width; ++i) { bytes[2 * i] = src[i] & 255; bytes[2 * i + 1] = src[i] >> 8; }
        XXH3_64bits_update(&state, bytes.data(), size_t(width) * 2);
    }
    return XXH3_64bits_digest(&state);
}

// Mod roots are flat, read-only directories of named images. Never follow
// links or load a package's config.yaml, path aliases or external files.
int duck_texture_pack_create_mods(const char* const* roots, size_t count,
                                  const char* captures, DuckTexturePack** out,
                                  char* error, size_t capacity) {
    return duck_texture_pack_create_ranked_mods(roots, nullptr, count, captures, out, error, capacity);
}

int duck_texture_pack_create_ranked_mods(const char* const* roots, const int* ranks, size_t count,
                                         const char* captures, DuckTexturePack** out,
                                         char* error, size_t capacity) {
    if (out) *out = nullptr;
    if (!out || count > 64 || (count && !roots) || !captures || !*captures) {
        error_text(error, capacity, "invalid texture mod roots"); return 0;
    }
    try {
        auto p = std::make_unique<DuckTexturePack>();
        // Keep the untouched portion of partial uploads matchable. This is
        // bounded independently of any config supplied by a package.
        p->config.max_vram_write_splits = 2;
        p->dumps = fs::u8path(captures);
        p->root = captures;
        size_t scanned = 0;
        std::vector<size_t> order(count);
        for (size_t i = 0; i < count; ++i) order[i] = i;
        if (ranks) std::stable_sort(order.begin(), order.end(),
            [ranks](size_t a, size_t b) { return ranks[a] > ranks[b]; });
        for (const auto i : order) {
            if (!roots[i] || !*roots[i]) throw std::runtime_error("missing texture mod root");
            p->replacements = fs::u8path(roots[i]);
            if (!fs::is_directory(fs::symlink_status(p->replacements)))
                throw std::runtime_error("invalid texture mod directory");
            if (i == order.front()) p->root = roots[i];
            std::vector<fs::path> images;
            for (const auto& file : fs::directory_iterator(p->replacements)) {
                if (++scanned > kMaxEntries) throw std::runtime_error("texture mod scan limit exceeded");
                if (fs::is_regular_file(file.symlink_status()) && image_extension(file.path()))
                    images.push_back(file.path());
            }
            std::sort(images.begin(), images.end());
            for (const auto& path : images) {
                DuckTextureKey key{};
                std::string name = psx_path::utf8(path.filename());
                DetailMode detail = kFullImage;
                if (name.compare(0, 8, "detaila-") == 0) {
                    detail = kRgbaDelta;
                    name.erase(0, 8);
                } else if (name.compare(0, 7, "detail-") == 0) {
                    detail = kRgbDelta;
                    name.erase(0, 7);
                }
                // All formats share the same selector and mod priority.
                if ((!detail || (name.size() > 4 && name.find('.') == name.size() - 4 &&
                                 lower(name.substr(name.size() - 4)) == ".png")) &&
                    duck_texture_parse_name(name.c_str(), &key) &&
                    // Legacy palette hashes start at zero. A detail patch
                    // consumes colors, so every index used must be guarded.
                    (!detail || key.palette_min == 0))
                    add_entry(*p, key, path, detail, ranks ? ranks[i] : 0);
                else note(*p, "invalid texture mod filename");
            }
        }
        *out = p.release(); return 1;
    } catch (const std::exception& e) { error_text(error, capacity, e.what()); return 0; }
      catch (...) { error_text(error, capacity, "texture mod allocation failed"); return 0; }
}

int duck_texture_pack_create(const char* root, DuckTexturePack** out, char* error, size_t capacity) {
    if (out) *out = nullptr;
    if (!out || !root || !root[0]) { error_text(error, capacity, "texture pack root is unset"); return 0; }
    try {
        auto p = std::make_unique<DuckTexturePack>();
        std::error_code ec; fs::path input = fs::absolute(fs::u8path(root), ec).lexically_normal();
        if (ec || (fs::exists(input, ec) && !fs::is_directory(input, ec))) {
            error_text(error, capacity, "texture pack root is not a directory"); return 0;
        }
        if (lower(psx_path::utf8(input.filename())) == "replacements") { p->replacements = input; input = input.parent_path(); }
        else { input = AcPacks::root(input); p->replacements = AcPacks::replacements(input); }
        p->root = psx_path::utf8(input); p->dumps = AcPacks::dumps(input);
        std::vector<fs::path> paths;
        if (fs::is_directory(p->replacements, ec)) {
            size_t scanned = 0;
            for (fs::recursive_directory_iterator it(p->replacements, fs::directory_options::skip_permission_denied, ec), end;
                 !ec && it != end; it.increment(ec)) {
                if (++scanned > kMaxEntries * 4) throw std::runtime_error("texture replacement directory scan limit exceeded");
                if (it.depth() >= 16) { if (it->is_directory(ec)) it.disable_recursion_pending(); note(*p, "replacement nesting exceeds 16 levels"); }
                if (it->is_regular_file(ec)) {
                    const std::string name = psx_path::utf8(it->path().filename());
                    if (name.rfind("texupload-", 0) != 0 && name.rfind("texpage-", 0) != 0 && name.rfind("vram-write-", 0) != 0) continue;
                    if (!image_extension(it->path())) { note(*p, "unsupported replacement image format"); continue; }
                    if (paths.size() >= kMaxEntries) throw std::runtime_error("texture replacement file limit (262144) exceeded");
                    paths.push_back(it->path());
                }
            }
            if (ec) { error_text(error, capacity, "cannot scan replacement directory: " + ec.message()); return 0; }
        } else if (ec && ec != std::errc::no_such_file_or_directory) {
            error_text(error, capacity, "cannot inspect replacement directory: " + ec.message()); return 0;
        }
        std::sort(paths.begin(), paths.end());
        for (const auto& path : paths) {
            DuckTextureKey k{};
            if (duck_texture_parse_name(psx_path::utf8(path.filename()).c_str(), &k)) add_entry(*p, k, path);
            else note(*p, "invalid or unsupported replacement filename");
        }
        load_config(*p, input / "config.yaml");
        *out = p.release(); return 1;
    } catch (const std::exception& e) { error_text(error, capacity, e.what()); return 0; }
      catch (...) { error_text(error, capacity, "texture pack allocation failed"); return 0; }
}
void duck_texture_pack_destroy(DuckTexturePack* p) {
    if (p) { duck_texture_pack_flush_dumps(p,nullptr,0); delete p; }
}
void duck_texture_pack_get_info(const DuckTexturePack* p, DuckTexturePackInfo* out) {
    if (!out) return;
    *out = {};
    if (p) {
        p->reported_diagnostic = p->diagnostic;
        if (!p->lifecycle_error.empty()) p->reported_diagnostic += "; " + p->lifecycle_error;
        { std::lock_guard<std::mutex> lock(p->worker.mutex);
          out->decoded_images = p->worker.decoded_images;
          out->decode_evictions = p->worker.decode_evictions;
          out->decoded_bytes = p->worker.used;
          if (!p->worker.dump_error.empty()) p->reported_diagnostic += "; " + p->worker.dump_error; }
        out->root = p->root.c_str(); out->diagnostic = p->reported_diagnostic.c_str(); out->replacement_count = p->entries.size();
        out->ambiguous_count = p->ambiguous; out->ignored_count = p->ignored; out->queued_dump_count = p->queued_dumps;
        out->snapshot_bytes = p->snapshot_bytes;
        for (const auto& source : p->sources) if (source->dump_owner == p && source->dump_dirty && !source->records.empty()) {
            ++out->pending_dump_sources; out->pending_palette_records += source->records.size();
        }
    }
}
void duck_texture_pack_get_config(const DuckTexturePack* p, DuckTextureConfig* out) { if (out) *out = p ? p->config : DuckTextureConfig{}; }
int duck_texture_pack_linear_filter(const DuckTexturePack* p) { return p && p->config.replacement_scale_linear_filter; }
uint64_t duck_texture_pack_revision(const DuckTexturePack* p) { return p ? p->revision : 0; }
void duck_texture_pack_invalidate(DuckTexturePack* p, uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    if (!p || !w || !h) return;
    if (w > 1024 || h > 512) { duck_texture_pack_reset_tracking(p); return; }
    try {
    const unsigned px = x % 1024, py = y % 512;
    const unsigned w0 = std::min(unsigned(w), 1024 - px), h0 = std::min(unsigned(h), 512 - py);
    const std::array<Rect, 4> regions{{{px,py,w0,h0},{0,py,unsigned(w)-w0,h0},
                                    {px,0,w0,unsigned(h)-h0},{0,0,unsigned(w)-w0,unsigned(h)-h0}}};
    if (!p->tiles.current) {
        p->tiles.rows.fill(0);
        for (const auto& u : p->uploads) p->tiles.add(u.active);
        for (const auto& page : p->pages) {
            p->tiles.add(page.source->rect);
            for (const auto& rec : page.source->records)
                if (rec.depth < 2) p->tiles.add({rec.clut_x,rec.clut_y,rec.palette_size,1});
        }
        for (const auto& v : p->rect_cache) p->tiles.add(v.rect);
        for (const auto& c : p->match_cache) {
            p->tiles.add(match_page(c.query));
            if (c.query.depth < 2) p->tiles.add(match_clut(c.query));
        }
        p->tiles.current = true;
    }
    if (std::none_of(regions.begin(),regions.end(),[&](Rect r) { return p->tiles.touches(r); })) return;
    /* Under HD authority every native draw lands here, almost always on the
     * frame buffer, which no tracked texture overlaps: leave without touching
     * (or allocating) anything when no residency or cache entry intersects. */
    const auto touches = [&](const Rect& x) {
        for (const auto& r : regions) if (r.w && r.h && intersects(x,r)) return true;
        return false;
    };
    bool hit = false;
    for (const auto& upload : p->uploads) if (touches(upload.active)) { hit = true; break; }
    if (!hit) for (const auto& page : p->pages) {
        if (touches(page.source->rect)) { hit = true; break; }
        for (const auto& record : page.source->records)
            if (record.depth < 2 && touches({record.clut_x,record.clut_y,record.palette_size,1})) { hit = true; break; }
        if (hit) break;
    }
    if (!hit) for (const auto& v : p->rect_cache) if (touches(v.rect)) { hit = true; break; }
    if (!hit) for (const auto& c : p->match_cache) {
        const auto& q = c.query;
        if (touches(match_page(q)) || (q.depth < 2 && touches(match_clut(q)))) { hit = true; break; }
    }
    if (!hit) return;
    p->tiles.current = false;
    ++p->revision;
    bool released = false;   /* a residency record dropped or split */
    for (const auto& r : regions) if (r.w && r.h) {
        /* Most writes (render targets, CLUT animation) touch no tracked
         * upload: skip rebuilding the list then. */
        const bool upload_hit = std::any_of(p->uploads.begin(), p->uploads.end(),
            [&](const Upload& u) { const Rect c = intersection(u.active, r); return c.w && c.h; });
        if (upload_hit) {
        std::vector<Upload> survivors; survivors.reserve(p->uploads.size());
        for (const auto& upload : p->uploads) {
            const Rect cut = intersection(upload.active,r);
            if (!cut.w || !cut.h) {
                if (survivors.size() < kMaxUploads) survivors.push_back(upload); else released = true;
                continue;
            }
            released = true;
            if (upload.splits >= p->config.max_vram_write_splits || contains(r,upload.active)) continue;
            const Rect a = upload.active;
            const Rect fragments[] = {
                {a.x,a.y,a.w,cut.y-a.y}, {a.x,cut.y+cut.h,a.w,a.y+a.h-cut.y-cut.h},
                {a.x,cut.y,cut.x-a.x,cut.h}, {cut.x+cut.w,cut.y,a.x+a.w-cut.x-cut.w,cut.h}
            };
            if (survivors.size()+4 > kMaxUploads) continue;
            for (const Rect& fragment : fragments) if (fragment.w && fragment.h)
                survivors.push_back({upload.source,fragment,upload.splits+1});
        }
        p->uploads.swap(survivors);
        }
        const size_t pages_before = p->pages.size();
        p->pages.erase(std::remove_if(p->pages.begin(),p->pages.end(),[&](const PageSource& page) {
            if (intersects(page.source->rect,r)) return true;
            for (const auto& record : page.source->records)
                if (record.depth < 2 && intersects({record.clut_x,record.clut_y,record.palette_size,1},r)) return true;
            return false;
        }),p->pages.end());
        released = released || p->pages.size() != pages_before;
        p->rect_cache.erase(std::remove_if(p->rect_cache.begin(), p->rect_cache.end(), [&](const RectHash& v){ return intersects(v.rect,r); }), p->rect_cache.end());
        p->match_cache.erase_if([&](const MatchCache& c) {
            const auto& q = c.query;
            return intersects(match_page(q),r) || (q.depth < 2 && intersects(match_clut(q),r));
        });
    }
    /* Only a dropped record can leave a source unreferenced. */
    if (released) retire_unused(*p);
    } catch (...) {
        /* Allocation/finalization failure must never preserve stale residency
         * after a native write. Pending immutable observations remain owned. */
        p->uploads.clear(); p->pages.clear(); p->rect_cache.clear(); p->match_cache.clear();
    }
}
void duck_texture_pack_reset_tracking(DuckTexturePack* p) {
    if (!p) return;
    const bool flushed = duck_texture_pack_flush_dumps(p,nullptr,0) >= 0;
    p->uploads.clear(); p->pages.clear(); p->copy_updates.clear(); p->copy_pending = false;
    if (flushed) { p->sources.clear(); p->snapshot_bytes = 0; p->palette_records = 0; }
    p->rect_cache.clear(); p->match_cache.clear(); ++p->revision;
    p->tiles = {};
}
int duck_texture_pack_copy_tracking(DuckTexturePack* destination, const DuckTexturePack* source) {
    if (!destination || !source) return 0;
    if (destination == source) return 1;
    try {
        auto uploads = source->uploads;
        auto pages = source->pages;
        std::deque<std::shared_ptr<Source>> sources;
        std::unordered_map<Source*,std::shared_ptr<Source>> cloned;
        size_t bytes = 0, records = 0;
        const auto clone = [&](const std::shared_ptr<Source>& item) {
            const auto found = cloned.find(item.get());
            if (found != cloned.end()) return found->second;
            auto copy = std::make_shared<Source>(*item); copy->dump_owner = destination;
            if (destination->root != source->root && !copy->records.empty()) copy->dump_dirty = true;
            cloned.emplace(item.get(),copy); sources.push_back(copy);
            bytes += copy->words.size()*sizeof(uint16_t); records += copy->records.size();
            return copy;
        };
        for (auto& upload : uploads) upload.source = clone(upload.source);
        for (auto& page : pages) page.source = clone(page.source);
        if (bytes > destination->snapshot_budget || duck_texture_pack_flush_dumps(destination,nullptr,0) < 0) return 0;
        destination->uploads.swap(uploads);
        destination->pages.swap(pages); destination->sources.swap(sources);
        destination->snapshot_bytes = bytes; destination->palette_records = records;
        if (destination->root == source->root) destination->dump_history = source->dump_history;
        destination->copy_updates.clear(); destination->copy_pending = false;
        destination->rect_cache.clear();
        destination->match_cache.clear();
        destination->tiles.current = false;
        ++destination->revision;
        return 1;
    } catch (...) { return 0; }
}
int duck_texture_pack_track_upload(DuckTexturePack* p, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                  const uint16_t* vram, size_t count) {
    if (!p) return 0;
    duck_texture_pack_invalidate(p, x, y, w, h);
    if (!vram || count < kWords || !valid_rect({x,y,w,h})) return 0;
    try {
        const Rect written{x,y,w,h};
        if (!p->uploads.empty()) {
            const Upload last = p->uploads.back(); const Rect before = last.source->rect;
            const bool vertical = h <= p->config.max_vram_write_coalesce_height && before.x == x && before.w == w && before.y+before.h == y;
            const bool horizontal = w <= p->config.max_vram_write_coalesce_width && before.y == y && before.h == h && before.x+before.w == x;
            if (!last.splits && !last.source->used && (vertical || horizontal)) {
                const Rect combined = united(before,written);
                p->uploads.pop_back(); retire_unused(*p);
                auto merged = capture_source(*p,combined,vram,DUCK_TEXTURE_UPLOAD);
                if (!merged) return 0;
                p->uploads.push_back({merged,combined,0}); p->match_cache.clear(); return 1;
            }
        }
        auto captured = capture_source(*p,written,vram,DUCK_TEXTURE_UPLOAD);
        if (!captured) return 0;
        p->uploads.push_back({captured,written,0});
        p->match_cache.clear(); return 1;
    } catch (...) { return 0; }
}
int duck_texture_pack_begin_copy(DuckTexturePack* p, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                                  uint16_t w, uint16_t h, const uint16_t* vram, size_t count) {
    if (!p || !vram || count < kWords) return 0;
    p->copy_updates.clear(); p->copy_pending = false;
    const Rect destination{dx,dy,w,h};
    if (!valid_rect({sx,sy,w,h}) || !valid_rect(destination)) { duck_texture_pack_invalidate(p,dx,dy,w,h); return 0; }
    try {
        if (p->config.convert_copies_to_writes) {
            for (const auto& upload : p->uploads) if (intersects(upload.active,destination)) {
                if (!finalize_source(*p,*upload.source)) return 0;
                if (contains(upload.active,destination))
                    p->copy_updates.push_back({upload.source->rect,upload.active,upload.splits});
            }
            p->uploads.erase(std::remove_if(p->uploads.begin(),p->uploads.end(),[&](const Upload& upload) {
                return contains(upload.active,destination);
            }),p->uploads.end());
        }
        duck_texture_pack_invalidate(p,dx,dy,w,h);
        p->copy_destination = destination; p->copy_pending = true;
        return 1;
    } catch (...) { p->copy_updates.clear(); return 0; }
}
int duck_texture_pack_end_copy(DuckTexturePack* p, const uint16_t* vram, size_t count) {
    if (!p || !p->copy_pending || !vram || count < kWords) return 0;
    p->copy_pending = false;
    try {
        for (const auto& update : p->copy_updates) {
            auto replacement = capture_source(*p,update.original,vram,DUCK_TEXTURE_UPLOAD);
            if (!replacement) { p->copy_updates.clear(); return 0; }
            p->uploads.push_back({replacement,update.active,update.splits});
        }
        p->copy_updates.clear(); p->match_cache.clear(); ++p->revision;
        return 1;
    } catch (...) { p->copy_updates.clear(); return 0; }
}

int duck_texture_pack_match(DuckTexturePack* p, const HdTextureDrawQuery* q, DuckTextureMatch* out) {
    return duck_texture_pack_match_draw(p,q,0,out);
}
int duck_texture_pack_match_draw(DuckTexturePack* p, const HdTextureDrawQuery* q, int st, DuckTextureMatch* out) {
    if (out) *out = {};
    if (!p || !q || !out) return HD_TEXTURE_LOOKUP_ERROR;
    std::array<DuckTextureMatch,kMaxParts> parts{}; size_t count = 0;
    const int status = duck_texture_pack_match_parts(p,q,st,parts.data(),parts.size(),&count);
    if (status != HD_TEXTURE_LOOKUP_FOUND) return status;
    size_t winner = size_t(-1);
    for (size_t i = 0; i < count; ++i) if (parts[i].clip_u <= q->u_first && parts[i].clip_v <= q->v_first &&
        parts[i].clip_u+parts[i].clip_width > q->u_last && parts[i].clip_v+parts[i].clip_height > q->v_last) {
        if (winner != size_t(-1)) return HD_TEXTURE_LOOKUP_AMBIGUOUS;
        winner = i;
    }
    if (winner == size_t(-1)) return HD_TEXTURE_LOOKUP_NONE;
    *out = parts[winner]; return HD_TEXTURE_LOOKUP_FOUND;
}
// The returned numeric IDs are usable only in this pack generation.
uint64_t duck_texture_pack_pinned_page(DuckTexturePack* p,uint64_t key) {
    if (!p || !key) return 0;
    const auto page=p->warm_pages.find(key);
    if (page==p->warm_pages.end() || !page->second || p->entries[page->second-1].ambiguous) return 0;
    auto& w=p->worker;
    std::lock_guard<std::mutex> lock(w.mutex);
    const auto it=w.decoded.find(page->second);
    return it!=w.decoded.end() && it->second.pinned && it->second.image &&
           it->second.status==DecodeStatus::Ready ? page->second : 0;
}
int duck_texture_pack_uniform_scale(DuckTexturePack* p, const DuckTextureMatch* parts, size_t count) {
    if (!p || !parts || !count) return 0;
    auto& w = p->worker;
    std::lock_guard<std::mutex> lock(w.mutex);
    uint32_t sx = 0, sy = 0;
    for (size_t i = 0; i < count; ++i) {
        const auto& m = parts[i];
        const auto it = w.decoded.find(m.entry_id);
        if (it == w.decoded.end() || !it->second.pinned || !it->second.image ||
            !m.source_width || !m.source_height) return 0;
        const auto& img = *it->second.image;
        if (!i) { sx = img.width / m.source_width; sy = img.height / m.source_height; }
        if (!sx || !sy || img.width != sx * m.source_width || img.height != sy * m.source_height) return 0;
    }
    return 1;
}

int duck_texture_pack_match_parts(DuckTexturePack* p, const HdTextureDrawQuery* q, int st,
                                   DuckTextureMatch* output, size_t capacity, size_t* out_count) {
    if (out_count) *out_count = 0;
    if (!p || !q || !out_count || (!output && capacity)) return HD_TEXTURE_LOOKUP_ERROR;
    Rect wanted{}; if (!query_rect(q, wanted)) return HD_TEXTURE_LOOKUP_NONE;
    try {
        if (const auto* c = p->match_cache.find(*q,st)) {
            if (c->results.size() > capacity) return HD_TEXTURE_LOOKUP_ERROR;
            std::copy(c->results.begin(),c->results.end(),output);
            *out_count = c->results.size();
            return c->status;
        }
        const unsigned ppw = expansion(q->depth);
        std::vector<DuckTextureMatch> candidates;
        bool over_budget = false; size_t checked = 0;
        const auto consider = [&](size_t index, int u, int v, Rect surviving) {
            if (candidates.size() >= kMaxParts*4) { over_budget = true; return; }
            const Entry& e = p->entries[index]; const auto& k = e.key;
            bool valid = false;
            if (palette_hash(*q,k.palette_min,k.palette_max,valid) != k.palette_hash || !valid) return;
            const int left = std::max({u,(int(surviving.x)-q->page_x)*int(ppw),int(q->u_first)});
            const int top = std::max({v,int(surviving.y)-q->page_y,int(q->v_first)});
            const int right = std::min({u+k.width,(int(surviving.x+surviving.w)-q->page_x)*int(ppw),int(q->u_last)+1});
            const int bottom = std::min({v+k.height,int(surviving.y+surviving.h)-q->page_y,int(q->v_last)+1});
            if (right <= left || bottom <= top) return;
            DuckTextureMatch part{}; part.key = k; part.entry_id = index+1; part.replacement_path = e.path.c_str();
            part.origin_u = u; part.origin_v = v; part.source_width = k.width; part.source_height = k.height;
            part.clip_u = left; part.clip_v = top; part.clip_width = static_cast<uint16_t>(right-left); part.clip_height = static_cast<uint16_t>(bottom-top);
            candidates.push_back(part);
        };
        for (const auto& upload : p->uploads) {
            if (!intersects(upload.active,wanted)) continue;
            upload.source->used = true;
            const Rect source = upload.source->rect;
            const auto found = p->uploads_by_hash[q->depth].find(upload.source->hash);
            if (found == p->uploads_by_hash[q->depth].end()) continue;
            for (const size_t index : found->second) {
                if (++checked > 4096) { over_budget = true; break; }
                const auto& k = p->entries[index].key;
                if (source.w != k.source_width_words || source.h != k.source_height) continue;
                Rect rect{source.x+k.offset_x/ppw,source.y+k.offset_y,unsigned(k.width)/ppw,k.height};
                if (intersects(rect,wanted)) consider(index,(int(source.x)-q->page_x)*int(ppw)+k.offset_x,
                                                     int(source.y)-q->page_y+k.offset_y,upload.active);
                if (over_budget) break;
            }
            if (over_budget) break;
        }
        size_t groups_checked = 0, hashed_bytes = 0;
        for (const auto& item : p->page_groups[q->depth]) {
            const auto& group = item.second; const auto& r = group.texels;
            Rect rect{q->page_x+r.x/ppw,q->page_y+r.y,r.w/ppw,r.h};
            // A replacement may extend past the right edge even if this
            // particular draw fits. Its full hash must stay inside VRAM.
            if (!valid_rect(rect) || !intersects(rect,wanted)) continue;
            const auto cached = std::find_if(p->rect_cache.begin(),p->rect_cache.end(),[&](const RectHash& c) {
                return c.vram == q->vram && c.rect.x == rect.x && c.rect.y == rect.y && c.rect.w == rect.w && c.rect.h == rect.h;
            });
            const bool missing = cached == p->rect_cache.end();
            if (missing) hashed_bytes += size_t(rect.w) * rect.h * 2;
            if (++groups_checked > 4096 || hashed_bytes > 4u*1024u*1024u) { over_budget = true; break; }
            const uint64_t hash = missing ? cache_new_rect(*p,*q,rect) : cached->hash;
            const auto found = group.hashes.find(hash);
            if (found != group.hashes.end()) for (const size_t index : found->second) {
                if (++checked > 4096) { over_budget = true; break; }
                consider(index,r.x,r.y,rect);
            }
            if (over_budget) break;
        }
        if (over_budget && !p->geometry_limit_reported) {
            note(*p,"page candidate geometry/hash budget exceeded");
            p->geometry_limit_reported = true;
        }
        const auto same_coverage = [](const DuckTextureMatch& a, const DuckTextureMatch& b) {
            const auto& x = a.key; const auto& y = b.key;
            return x.kind == y.kind && x.depth == y.depth && x.source_hash == y.source_hash && x.palette_hash == y.palette_hash &&
                x.palette_min == y.palette_min && x.palette_max == y.palette_max && a.origin_u == b.origin_u && a.origin_v == b.origin_v &&
                a.source_width == b.source_width && a.source_height == b.source_height && a.clip_u == b.clip_u && a.clip_v == b.clip_v &&
                a.clip_width == b.clip_width && a.clip_height == b.clip_height;
        };
        std::vector<DuckTextureMatch> parts;
        for (const auto& candidate : candidates) {
            auto previous = std::find_if(parts.begin(),parts.end(),[&](const DuckTextureMatch& a) { return same_coverage(a,candidate); });
            if (previous == parts.end()) {
                parts.push_back(candidate);
                continue;
            }
            // Prefer the draw's blend variant within the winning package.
            // A lower package cannot take the same tile by spelling it STP.
            const int rank = p->entries[candidate.entry_id-1].rank;
            const int prior = p->entries[previous->entry_id-1].rank;
            if (rank > prior || (rank == prior && candidate.key.semitransparent == (st != 0) &&
                                 previous->key.semitransparent != (st != 0)))
                *previous = candidate;
        }
        // A complete replacement owns every pixel, including transparent
        // ones. Ignore obscured aliases before checking ambiguity or scale.
        if (parts.size() > 1) {
            int cover = 0;
            for (const auto& part : parts) {
                if (part.clip_u == q->u_first && part.clip_v == q->v_first &&
                    part.clip_u + part.clip_width > q->u_last &&
                    part.clip_v + part.clip_height > q->v_last)
                    cover = std::max(cover, p->entries[part.entry_id-1].rank);
            }
            if (cover) parts.erase(std::remove_if(parts.begin(), parts.end(), [&](const auto& part) {
                return p->entries[part.entry_id-1].rank < cover;
            }), parts.end());
        }
        bool ambiguous = false;
        for (const auto& part : parts) ambiguous |= p->entries[part.entry_id-1].ambiguous;
        int status = over_budget || parts.size() > kMaxParts ? HD_TEXTURE_LOOKUP_ERROR : ambiguous ? HD_TEXTURE_LOOKUP_AMBIGUOUS :
            parts.empty() ? HD_TEXTURE_LOOKUP_NONE : HD_TEXTURE_LOOKUP_FOUND;
        if (status != HD_TEXTURE_LOOKUP_FOUND) parts.clear();
        // The compositor paints in this order. An upload alias or a smaller
        // overlapping crop in a lower pack must not obscure the higher pack.
        std::sort(parts.begin(),parts.end(),[p](const DuckTextureMatch& a,const DuckTextureMatch& b) {
            const int left = p->entries[a.entry_id-1].rank, right = p->entries[b.entry_id-1].rank;
            if (left != right) return left < right;
            if (a.key.kind != b.key.kind) return a.key.kind == DUCK_TEXTURE_PAGE;
            const unsigned area_a = unsigned(a.source_width)*a.source_height, area_b = unsigned(b.source_width)*b.source_height;
            if (area_a != area_b) return area_a > area_b;
            if (a.entry_id != b.entry_id) return a.entry_id < b.entry_id;
            if (a.clip_v != b.clip_v) return a.clip_v < b.clip_v;
            return a.clip_u < b.clip_u;
        });
        const auto& match = p->match_cache.insert({*q,st != 0,status,std::move(parts)});
        p->tiles.add(match_page(*q));
        if (q->depth < 2) p->tiles.add(match_clut(*q));
        if (match.results.size() > capacity) return HD_TEXTURE_LOOKUP_ERROR;
        std::copy(match.results.begin(),match.results.end(),output);
        *out_count = match.results.size();
        return status;
    } catch (...) { return HD_TEXTURE_LOOKUP_ERROR; }
}
void duck_texture_pack_set_decode_budget(DuckTexturePack* p, size_t bytes) {
    if (!p) return;
    std::lock_guard<std::mutex> lock(p->worker.mutex);
    p->worker.budget = bytes; p->worker.evict(0);
}
int duck_texture_pack_request_decode(DuckTexturePack* p, uint64_t id) {
    if (!p || !id || id > p->entries.size() || p->entries[id-1].ambiguous) return HD_TEXTURE_LOOKUP_ERROR;
    try {
        Worker& w = p->worker; std::lock_guard<std::mutex> lock(w.mutex);
        auto it = w.decoded.find(id);
        if (p->scan && !p->entries[id-1].traced) {
            auto& entry = p->entries[id-1];
            entry.traced = true;
            const auto rel = fs::u8path(entry.path).lexically_relative(p->replacements).generic_u8string();
            std::fprintf(stdout, "SCAN_TEXTURE %s %s\n",
                it != w.decoded.end() && it->second.status == DecodeStatus::Ready ? "resident" : "demand",
                reinterpret_cast<const char*>(rel.c_str()));
        }
        if (it != w.decoded.end()) {
            it->second.use = ++w.tick;
            return it->second.status == DecodeStatus::Ready ? HD_TEXTURE_LOOKUP_FOUND :
                   it->second.status == DecodeStatus::Failed ? HD_TEXTURE_LOOKUP_ERROR : HD_TEXTURE_LOOKUP_NONE;
        }
        if (!w.budget) return HD_TEXTURE_LOOKUP_ERROR;
        if (w.decode_queue.size() >= kMaxDecodeQueue) return HD_TEXTURE_LOOKUP_NONE;
        if (w.decoded.size() - w.pinned_count >= 512) {
            auto victim = w.decoded.end();
            for (auto item = w.decoded.begin(); item != w.decoded.end(); ++item)
                if ((item->second.status == DecodeStatus::Ready || item->second.status == DecodeStatus::Failed) &&
                    !item->second.pinned && (victim == w.decoded.end() || item->second.use < victim->second.use)) victim = item;
            if (victim == w.decoded.end()) return HD_TEXTURE_LOOKUP_NONE;
            if (victim->second.image) w.used -= victim->second.image->byte_size();
            w.decoded.erase(victim);
        }
        if (!w.thread.joinable()) w.thread = std::thread(worker_main,&w);
        const auto& entry = p->entries[id-1];
        auto& pending = w.decoded[id];
        pending.path = entry.path;
        if (entry.detail) pending.detail = {entry.key.width, entry.key.height, entry.detail};
        w.decode_queue.push_back(id);
        w.wake.notify_one(); return HD_TEXTURE_LOOKUP_NONE;
    } catch (...) { return HD_TEXTURE_LOOKUP_ERROR; }
}
int duck_texture_pack_preload(DuckTexturePack* p, size_t max_bytes, unsigned max_threads,
                              HdTexturePreloadResult* out) {
    HdTexturePreloadResult r{};
    if (out) *out = r;
    if (!p) return -1;
    try {
        namespace tp = psx_texpreload;
        Worker& w = p->worker;
        std::vector<uint64_t> ids;
        std::unordered_set<const Image*> resident;
        size_t per_image = 0;
        {
            std::lock_guard<std::mutex> lock(w.mutex);
            per_image = w.budget;
            /* The cap and result describe the pack's total pinned residency,
             * including earlier successful calls or publication prefixes. */
            for (const auto& item : w.decoded)
                if (item.second.pinned && item.second.image &&
                    resident.insert(item.second.image.get()).second)
                    r.bytes += item.second.image->byte_size();
            for (size_t i = 0; i < p->entries.size(); ++i) {
                if (p->entries[i].ambiguous) continue;
                ++r.requested;
                const auto it = w.decoded.find(i + 1);
                if (it != w.decoded.end() && it->second.pinned) ++r.loaded;
            }
            if (r.bytes > max_bytes) {
                r.failed = r.requested - r.loaded;
                if (out) *out = r;
                return -1;  /* A smaller cap cannot discard live pinned data. */
            }
            for (size_t i = 0; i < p->entries.size(); ++i) {
                if (p->entries[i].ambiguous) continue;
                const auto it = w.decoded.find(i + 1);
                if (it == w.decoded.end() || !it->second.pinned) ids.push_back(i + 1);
            }
        }
        std::vector<std::shared_ptr<Image>> images(ids.size());
        std::vector<unsigned char> status(ids.size(), tp::kPending);
        tp::Budget budget(max_bytes - r.bytes);
        // Names are lookup keys only. Never open a path supplied by the list.
        size_t priority = 0;
        const auto plan = fs::u8path(p->root) / "precache.txt";
        std::error_code plan_error;
        if (fs::is_regular_file(plan, plan_error) && fs::file_size(plan, plan_error) <= 1024*1024) {
            std::ifstream list(plan);
            std::unordered_map<std::string,size_t> ranks;
            std::string line;
            while (ranks.size() < 4096 && std::getline(list,line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty()) ranks.emplace(line,ranks.size());
            }
            std::vector<size_t> rank(p->entries.size(), ranks.size());
            for (auto id : ids) {
                auto name = fs::u8path(p->entries[id-1].path).lexically_relative(p->replacements).generic_u8string();
                auto it = ranks.find(reinterpret_cast<const char*>(name.c_str()));
                if (it != ranks.end()) { rank[id-1] = it->second; ++priority; }
            }
            std::stable_sort(ids.begin(), ids.end(), [&](auto a, auto b){return rank[a-1]<rank[b-1];});
            if (priority) std::fprintf(stdout, "psxrecomp: precache priority: %zu matched images\n", priority);
        }
        // The first occurrence in preload order owns the reservation.
        // Bound comparisons per file even for large sets of equal-length images.
        // A second distinct owner lets interleaved aliases share both decodes.
        std::vector<size_t> owner(ids.size());
        // Publication can stop after a pinned prefix. A retry can still
        // attach the verified aliases without a second reservation.
        {
            std::lock_guard<std::mutex> lock(w.mutex);
            for (size_t k = 0; k < ids.size(); ++k) {
                const auto id = p->entries[ids[k]-1].preload_owner;
                if (!id) continue;
                const auto found = w.decoded.find(id);
                if (found != w.decoded.end() && found->second.pinned && found->second.image) {
                    images[k] = found->second.image;
                    status[k] = tp::kLoaded;
                }
            }
        }
        std::unordered_map<uintmax_t,std::array<size_t,2>> candidates;
        for (size_t k = 0; k < ids.size(); ++k) {
            owner[k] = k;
            if (images[k]) continue;
            const auto& path = p->entries[ids[k]-1].path;
            std::error_code ec;
            const auto bytes = fs::file_size(fs::u8path(path),ec);
            if (ec || !bytes || bytes > kMaxEncoded) continue;
            const auto where = candidates.emplace(bytes,std::array<size_t,2>{k,ids.size()});
            if (where.second) continue;
            for (auto& other : where.first->second) {
                if (other == ids.size()) { other = k; break; }
                const auto& candidate = p->entries[ids[other]-1];
                if (candidate.detail == p->entries[ids[k]-1].detail && same_texture_file(path,candidate.path,bytes)) {
                    owner[k] = other;
                    break;
                }
            }
        }
        auto decode = [&](size_t k) {
            if (owner[k] != k || images[k]) return;
            status[k] = tp::kFailed;
            const std::string& path = p->entries[ids[k] - 1].path;
            std::ifstream input(fs::u8path(path), std::ios::binary | std::ios::ate);
            const auto length = input ? input.tellg() : std::streampos(-1);
            if (length <= 0 || static_cast<uint64_t>(length) > kMaxEncoded) return;
            std::vector<uint8_t> encoded;
            const auto read_status = tp::read_candidate(input, size_t(length), budget, per_image, encoded,
                [per_image](const std::vector<uint8_t>& header) -> size_t {
                    TextureImageProbe info{};
                    std::string ignored;
                    if (!texture_image_probe(header.data(), header.size(), per_image, info, ignored)) return 0;
                    return size_t(info.width) * info.height * 4;
                });
            if (read_status != tp::kPending) { status[k] = read_status; return; }
            TextureImageProbe probe; std::string error;
            if (!texture_image_probe(encoded.data(), encoded.size(), per_image, probe, error)) return;
            const size_t need = static_cast<size_t>(probe.width) * probe.height * 4u;
            if (!budget.reserve(need)) { status[k] = tp::kOverBudget; return; }
            struct Reservation {
                tp::Budget& b; size_t n; bool keep = false;
                ~Reservation() { if (!keep) b.release(n); }
            } reservation{budget, need};
            DecodedTextureImage decoded;
            if (!texture_image_decode(encoded.data(), encoded.size(), need, decoded, error) ||
                decoded.byte_size() != need) return;
            auto image = std::make_shared<Image>(std::move(decoded));
            images[k] = std::move(image);
            reservation.keep = true;
            status[k] = tp::kLoaded;
        };
        // Finish the observed working set before other workers claim its budget.
        if (priority) r.worker_errors = static_cast<int>(tp::run(priority,max_threads,decode));
        if (priority < ids.size()) r.worker_errors += static_cast<int>(
            tp::run(ids.size()-priority,max_threads,[&](size_t k){decode(k+priority);}));
        std::vector<bool> rejected(ids.size(), false);
        for (size_t k = 0; k < ids.size(); ++k) {
            const auto& e = p->entries[ids[k]-1];
            if (e.detail && status[owner[k]] == tp::kLoaded) {
                const DetailSize size{e.key.width, e.key.height, e.detail};
                rejected[k] = !size.accepts(*images[owner[k]]);
            }
        }
        std::lock_guard<std::mutex> lock(w.mutex);
        for (size_t k = 0; k < ids.size(); ++k)
            if (owner[k] != k && status[owner[k]] == tp::kLoaded && !rejected[k] && !rejected[owner[k]])
                p->entries[ids[k]-1].preload_owner = ids[owner[k]];
        for (size_t k = 0; k < ids.size(); ++k) {
            if (owner[k] != k) {
                status[k] = status[owner[k]];
                images[k] = images[owner[k]];
            }
            if (status[k] == tp::kOverBudget) { ++r.over_budget; continue; }
            if (status[k] != tp::kLoaded || rejected[k]) continue;
            auto it = w.decoded.find(ids[k]);
            if (it != w.decoded.end()) {
                /* Already pinned, or an on-demand decode in flight: leave it. */
                if (it->second.pinned || it->second.status == DecodeStatus::Queued ||
                    it->second.status == DecodeStatus::Loading) continue;
            }
            const size_t previous_bytes = it != w.decoded.end() && it->second.image
                ? it->second.image->byte_size() : 0;
            Decode entry;
            /* Prepare throwing metadata before touching an existing entry. */
            entry.path = p->entries[ids[k] - 1].path;
            entry.image = images[k]; entry.status = DecodeStatus::Ready;
            entry.pinned = true; entry.use = ++w.tick;
            const size_t bytes = entry.image->byte_size();
            const bool new_pixels = resident.insert(entry.image.get()).second;
            if (it == w.decoded.end()) w.decoded.emplace(ids[k], std::move(entry));
            else it->second = std::move(entry);
            w.used -= previous_bytes;
            ++w.pinned_count; ++r.loaded;
            if (new_pixels) {
                r.bytes += bytes;
                ++w.decoded_images;
            }
            tp::after_publish(r.loaded);
        }
        r.failed = r.requested - r.loaded - r.over_budget;
        if (out) *out = r;
        return r.loaded == r.requested ? 1 : 0;
    } catch (...) {
        r.failed = r.requested - r.loaded - r.over_budget;
        if (out) *out = r;  /* Account the pinned prefix even on publication failure. */
        return -1;
    }
}
// A detail PNG contains RGB or RGBA differences at the target scale. A patch
// never becomes a standalone image, even in the preloader. Read pristine
// upload snapshots for split textures, and the matched live crop for pages.
static std::shared_ptr<Image> resolve_detail(const DuckTexturePack& p, const Entry& entry,
        const HdTextureDrawQuery& q, const DuckTextureMatch& m, const Image& patch) {
    const DuckTextureKey& key = entry.key;
    const bool alpha_delta = entry.detail == kRgbaDelta;
    const unsigned scale = patch.width / key.width;
    Rect wanted{};
    if (q.depth != key.depth || !query_rect(&q, wanted) ||
        m.source_width != key.width || m.source_height != key.height) return {};
    bool valid = false;
    if (palette_hash(q, key.palette_min, key.palette_max, valid) != key.palette_hash || !valid) return {};

    const unsigned ppw = expansion(key.depth);
    const uint16_t* words = nullptr;
    unsigned stride = 0;
    if (key.kind == DUCK_TEXTURE_UPLOAD) {
        for (const auto& u : p.uploads) {
            const Source& s = *u.source;
            if (s.hash != key.source_hash || !intersects(u.active, wanted) ||
                s.rect.w != key.source_width_words || s.rect.h != key.source_height ||
                (int(s.rect.x) - q.page_x) * int(ppw) + key.offset_x != m.origin_u ||
                int(s.rect.y) - q.page_y + key.offset_y != m.origin_v) continue;
            stride = s.rect.w;
            words = s.words.data() + size_t(key.offset_y) * stride + key.offset_x / ppw;
            break;
        }
        if (!words) return {};
    } else {
        const Rect crop{q.page_x + key.offset_x / ppw, unsigned(q.page_y) + key.offset_y,
                        key.width / ppw, key.height};
        if (key.offset_x != m.origin_u || key.offset_y != m.origin_v ||
            !valid_rect(crop) || !intersects(crop, wanted) ||
            duck_texture_hash_rect(q.vram, q.vram_word_count, crop.x, crop.y, crop.w, crop.h) != key.source_hash)
            return {};
        stride = 1024;
        words = q.vram + crop.y * stride + crop.x;
    }

    auto result = std::make_shared<Image>();
    result->width = patch.width;
    result->height = patch.height;
    result->allocate();
    const unsigned bits = 16 / ppw;
    for (unsigned y = 0; y < key.height; ++y) {
        for (unsigned x = 0; x < key.width; ++x) {
            uint16_t color = words[y * stride + x / ppw];
            if (key.depth < 2) {
                const unsigned idx = (color >> ((x % ppw) * bits)) & ((1u << bits) - 1);
                if (q.clut_x + idx >= 1024 || idx < key.palette_min || idx > key.palette_max) return {};
                color = q.vram[q.clut_y * 1024u + q.clut_x + idx];
            }
            uint8_t native[3];
            for (unsigned c = 0; c < 3; ++c)
                native[c] = uint8_t((((color >> (5*c)) & 31) * 255 + 15) / 31);
            const uint8_t alpha = !color ? 0 : key.semitransparent && (color & 0x8000) ? 143 : 255;
            for (unsigned v = 0; v < scale; ++v) {
                const size_t first = ((y * scale + v) * patch.width + x * scale) * 4u;
                for (unsigned u = 0; u < scale; ++u) {
                    const auto offset = first + 4u * u;
                    for (unsigned c = 0; c < 3; ++c)
                        result->rgba[offset+c] = uint8_t(native[c] + patch.rgba[offset+c] - 128);
                    result->rgba[offset+3] = alpha_delta ? uint8_t(alpha + patch.rgba[offset+3] - 128) : alpha;
                }
            }
        }
    }
    return result;
}

static int acquire_pixels(DuckTexturePack* p, uint64_t id, const HdTextureDrawQuery* q,
                          const DuckTextureMatch* m, DuckTexturePixels* out) {
    if (out) *out = {};
    if (!p || !out || !id || id > p->entries.size()) return HD_TEXTURE_LOOKUP_ERROR;
    try {
        const auto& entry = p->entries[id-1];
        if (entry.ambiguous || (entry.detail && (!q || !m))) return HD_TEXTURE_LOOKUP_NONE;
        std::shared_ptr<Image> image;
        {
            Worker& w = p->worker;
            std::lock_guard<std::mutex> lock(w.mutex);
            const auto it = w.decoded.find(id);
            if (it == w.decoded.end()) return HD_TEXTURE_LOOKUP_NONE;
            if (it->second.status != DecodeStatus::Ready)
                return it->second.status == DecodeStatus::Failed ? HD_TEXTURE_LOOKUP_ERROR : HD_TEXTURE_LOOKUP_NONE;
            image = it->second.image;
            it->second.use = ++w.tick;
        }
        // Run outside the worker lock. GPU and composition caches retain the
        // result. Keep the input immutable for aliases and future VRAM loads.
        if (entry.detail) {
            image = resolve_detail(*p, entry, *q, *m, *image);
            if (!image) return HD_TEXTURE_LOOKUP_NONE;
        }
        auto* lease = new Lease{std::move(image)};
        out->lease = lease; out->rgba = lease->image->rgba.get(); out->width = lease->image->width;
        out->height = lease->image->height; out->stride = out->width * 4; return HD_TEXTURE_LOOKUP_FOUND;
    } catch (...) { return HD_TEXTURE_LOOKUP_ERROR; }
}

int duck_texture_pack_acquire_decoded(DuckTexturePack* p, uint64_t id, DuckTexturePixels* out) {
    return acquire_pixels(p, id, nullptr, nullptr, out);
}

int duck_texture_pack_acquire_for_draw(DuckTexturePack* p, const HdTextureDrawQuery* q,
                                       const DuckTextureMatch* m, DuckTexturePixels* out) {
    return acquire_pixels(p, m ? m->entry_id : 0, q, m, out);
}

void duck_texture_pixels_release(DuckTexturePixels* p) { if (p) { delete static_cast<Lease*>(p->lease); *p = {}; } }

int duck_texture_pack_dump_draw(DuckTexturePack* p, const HdTextureDrawQuery* q, int st, char* error, size_t capacity) {
    if (!p || !q) return HD_TEXTURE_LOOKUP_ERROR;
    Rect rect{}; if (!query_rect(q,rect)) return HD_TEXTURE_LOOKUP_NONE;
    try {
        { std::lock_guard<std::mutex> lock(p->worker.mutex);
          if (!p->worker.dump_error.empty()) { error_text(error,capacity,p->worker.dump_error); return HD_TEXTURE_LOOKUP_ERROR; } }
        bool changed = false;
        for (const auto& upload : p->uploads) if (intersects(upload.active,rect)) upload.source->used = true;
        if (q->depth == 2 && !p->config.dump_c16_textures) return HD_TEXTURE_LOOKUP_NONE;
        if (!p->config.dump_texture_pages) {
            for (const auto& upload : p->uploads) {
                const Rect observed = intersection(upload.active,rect);
                if (observed.w && observed.h) changed |= record_usage(*p,*upload.source,observed,*q,st != 0);
            }
        } else {
            const Rect page = match_page(*q);
            auto existing = std::find_if(p->pages.begin(),p->pages.end(),[&](const PageSource& value) {
                return value.depth == q->depth && value.source->rect.x == page.x && value.source->rect.y == page.y &&
                    (q->depth == 2 || (value.clut_x == q->clut_x && value.clut_y == q->clut_y));
            });
            std::shared_ptr<Source> source;
            if (existing != p->pages.end()) source = existing->source;
            else {
                source = capture_source(*p,page,q->vram,DUCK_TEXTURE_PAGE);
                if (source) p->pages.push_back({source,q->depth,q->clut_x,q->clut_y});
            }
            if (source) changed = record_usage(*p,*source,rect,*q,st != 0);
        }
        if (!p->lifecycle_error.empty()) { error_text(error,capacity,p->lifecycle_error); return HD_TEXTURE_LOOKUP_ERROR; }
        /* Background atlases can remain resident for an entire level. Publish
         * observed originals while playing, rather than waiting indefinitely
         * for a native overwrite or for capture to be turned off. Retain the
         * observations so later draws enlarge the same palette crop. */
        if ((++p->dump_draw_tick & 255u) == 0 &&
            std::chrono::steady_clock::now() >= p->next_dump_checkpoint) {
            if (duck_texture_pack_checkpoint_dumps(p,error,capacity) < 0) return HD_TEXTURE_LOOKUP_ERROR;
            p->next_dump_checkpoint = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        }
        return changed ? HD_TEXTURE_LOOKUP_FOUND : HD_TEXTURE_LOOKUP_NONE;
    } catch (const std::exception& e) { error_text(error,capacity,e.what()); return HD_TEXTURE_LOOKUP_ERROR; }
      catch (...) { error_text(error,capacity,"texture dump allocation failed"); return HD_TEXTURE_LOOKUP_ERROR; }
}
int duck_texture_pack_checkpoint_dumps(DuckTexturePack* p, char* error, size_t capacity) {
    if (!p) return HD_TEXTURE_LOOKUP_ERROR;
    try {
        bool success = true;
        for (const auto& source : p->sources)
            if (source->dump_dirty) success &= finalize_source(*p,*source,true);
        if (!success) { error_text(error,capacity,p->lifecycle_error); return HD_TEXTURE_LOOKUP_ERROR; }
        return HD_TEXTURE_LOOKUP_FOUND;
    } catch (const std::exception& e) { error_text(error,capacity,e.what()); return HD_TEXTURE_LOOKUP_ERROR; }
      catch (...) { error_text(error,capacity,"texture dump checkpoint allocation failed"); return HD_TEXTURE_LOOKUP_ERROR; }
}
int duck_texture_pack_flush_dumps(DuckTexturePack* p, char* error, size_t capacity) {
    if (!p) return HD_TEXTURE_LOOKUP_ERROR;
    try {
        bool success = true;
        for (const auto& source : p->sources) success &= finalize_source(*p,*source);
        Worker& worker = p->worker;
        std::unique_lock<std::mutex> lock(worker.mutex);
        worker.wake.wait(lock,[&] { return worker.dump_queue.empty() && !worker.dump_busy; });
        if (!worker.dump_error.empty()) { error_text(error,capacity,worker.dump_error); return HD_TEXTURE_LOOKUP_ERROR; }
        if (!success) { error_text(error,capacity,p->lifecycle_error); return HD_TEXTURE_LOOKUP_ERROR; }
        return HD_TEXTURE_LOOKUP_FOUND;
    } catch (const std::exception& e) { error_text(error,capacity,e.what()); return HD_TEXTURE_LOOKUP_ERROR; }
      catch (...) { error_text(error,capacity,"texture dump finalization allocation failed"); return HD_TEXTURE_LOOKUP_ERROR; }
}
void duck_texture_pack_reset_dump(DuckTexturePack* p) {
    if (!p) return;
    duck_texture_pack_flush_dumps(p,nullptr,0);
    p->dump_history = std::make_shared<DumpHistory>();
    p->dump_limit_reported = false;
    p->lifecycle_error.clear();
    std::lock_guard<std::mutex> lock(p->worker.mutex);
    p->worker.dump_error.clear();
}
} // extern C

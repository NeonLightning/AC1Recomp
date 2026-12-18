#pragma once
#include "iso_reader.h"
#include "psx_sha256.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

// Only the emulated drive sees the overlay. Setup and identification continue
// to use the original ISOReader. Each disc swap opens a fresh drive.
class GameDisc final : public PS1::ISOReader {
    static constexpr uint32_t sector = 2352;
    struct Span { uint32_t start, ref; };
    struct Cache { uint32_t tag = UINT32_MAX; uint8_t bytes[sector]; };
    std::vector<Span> spans;
    std::vector<uint8_t> literals;
    std::vector<Cache> cache;

    static std::string digest(psx_sha256_ctx& ctx) {
        uint8_t bytes[32];
        psx_sha256_final(&ctx, bytes);
        std::string hex;
        for (auto byte : bytes) {
            hex += "0123456789abcdef"[byte >> 4];
            hex += "0123456789abcdef"[byte & 15];
        }
        return hex;
    }

    std::string fingerprint() {
        psx_sha256_ctx ctx;
        psx_sha256_init(&ctx);
        uint8_t raw[sector];
        for (unsigned i = 0; i < 128; ++i) {
            if (!ISOReader::ReadRawSector(i, raw)) return {};
            psx_sha256_update(&ctx, raw, sector);
        }
        return digest(ctx);
    }

    bool mount(const char* dir) {
        // Setup verifies the whole dump. Match length and the first 128 raw
        // sectors here to distinguish the two AC revisions and both MoA discs.
        static const struct {
            uint32_t bytes;
            const char *file, *prefix, *index;
        } known[] = {
            {524759424, "ac.acu", ac11,
             "59468d177518653bbed87ce32078b2939f7ed0309ad30e9b45d9eec7ebd7f3f1"},
            {454072416, "pp.acu", "d1a04e8f2b51998e17727e46708151fe727d69c0afa53e2519e7383a253b5b8e",
             "1101b5b0ff2db4b01449d5aa0d7f21178fbd36aadce868bcf8be6ff9b224ae6c"},
            {700507920, "m1.acu", "dfc08797e6a07ec497c18b3c31df34943667a7ad1c3890ab16f58664147fd541",
             "4512d95b521f78a8ae5dd6153bc1ca21c4db78bd541297e5ee38437968e5da65"},
            {700507920, "m2.acu", "baac5d5773bb6201935340b5b988b6117ff0fee02dc43613b9a526ac5f9f5c5c",
             "5d1a0020f46bd72f69620dd4d05f4e4a27c76f8244eed1357d58476a3bcd90c7"},
        };
        const auto prefix = fingerprint();
        for (const auto& disc : known) {
            if (disc.bytes / sector != ISOReader::GetSectorCount() || prefix != disc.prefix) continue;
            std::ifstream in(std::filesystem::u8path(dir) / disc.file, std::ios::binary | std::ios::ate);
            auto length = in.tellg();
            if (length < 12 || length > 128*1024*1024) return false;
            in.seekg(0);
            uint32_t header[3];
            psx_sha256_ctx ctx;
            psx_sha256_init(&ctx);
            auto read = [&](void* dest, size_t n) {
                if (!in.read(static_cast<char*>(dest), n)) return false;
                psx_sha256_update(&ctx, static_cast<uint8_t*>(dest), n);
                return true;
            };
            if (!read(header, 12) || std::memcmp(header, "ACU1", 4)) return false;
            const size_t bytes = size_t(header[2]) * sizeof(Span);
            if (bytes + 12 > size_t(length)) return false;
            std::vector<Span> map(header[2]);
            std::vector<uint8_t> pool(size_t(length) - 12 - bytes);
            // Only use offsets after verifying the complete deterministic index.
            if (!read(map.data(), bytes) || !read(pool.data(), pool.size()) ||
                digest(ctx) != disc.index) return false;
            map.push_back({header[1], 0});
            cache.resize(256);
            spans.swap(map);
            literals.swap(pool);
            std::fprintf(stderr, "Undub active: %s\n", disc.file);
            return true;
        }
        return false;
    }

    static constexpr auto ac11 = "6f8f95d822931afbdc7ed1a241bcdc70ad8f012bfbd7e237afbece056443c8d6";
    static constexpr auto acUndub = "a8ca064ed1bb0334290644219d13aa1912c0af2ee0b1d25cc5a12bdfd7cb8017";
public:
    enum class Revision { Unknown, Original, Rerelease, Patched };
    static Revision identifyAC(const std::string& path) {
        GameDisc reader;
        if (!reader.ISOReader::Open(path)) return Revision::Unknown;
        const auto count = reader.GetSectorCount();
        const auto hash = reader.fingerprint();
        if (count == 526419936 / sector && hash == acUndub) return Revision::Patched;
        if (count == 524759424 / sector) {
            if (hash == ac11) return Revision::Rerelease;
            if (hash == "3a146b4726533ef2b81675d6448a1175073e8de5c65ffb1da8eef725fc9c2ed4")
                return Revision::Original;
        }
        return Revision::Unknown;
    }

    // Only the CPUxx/TALKxx extents of verified Japanese voice discs.
    bool voiceSector(uint32_t lba) const {
        return lba >= firstVoice && lba < endVoice;
    }

private:
    uint32_t firstVoice = 0, endVoice = 0;
    void identifyVoices() {
        const auto bytes = GetSectorCount() * uint64_t(sector);
        const bool live = !spans.empty();
        if (bytes == 526419936 && (live || fingerprint() == acUndub)) {
            firstVoice = 43596; endVoice = 72764;
        } else if (bytes == 461544720 && (live || fingerprint() ==
                   "86afd948190a787a8fd2f6c1edeaab5f05ee94fdc42c4d9e88d4f1d9806baa6a")) {
            firstVoice = 43760; endVoice = 75072;
        } else if (bytes == 701865024) {
            const auto hash = live ? std::string() : fingerprint();
            if (live || hash == "e81215c86dda7bbb338ef4c6dd3ded862826c27aa8d96b860e03bb2bc2299883" ||
                hash == "1602ae749677daa8ebc7e6ad007cd6f557bd57289fdd1e1dee535433b38f0db2") {
                firstVoice = 105648; endVoice = 133104;
            }
        }
    }
public:
    bool Open(const char* path) {
        if (!ISOReader::Open(path)) return false;
        const char* dir = std::getenv("AC1_UNDUB");
        if (dir && *dir && !mount(dir))
            std::fprintf(stderr, "Undub skipped: incompatible disc or missing/invalid index\n");
        identifyVoices();
        return true;
    }

    uint32_t GetSectorCount() {
        return spans.empty() ? ISOReader::GetSectorCount() : spans.back().start / sector;
    }

    bool ReadSector(uint32_t lba, uint8_t* out) {
        if (spans.empty()) return ISOReader::ReadSector(lba, out);
        uint8_t raw[sector];
        if (!ReadRawSector(lba, raw)) return false;
        std::memcpy(out, raw + 24, 2048);
        return true;
    }

    bool ReadRawSector(uint32_t lba, uint8_t* out) {
        if (spans.empty()) return ISOReader::ReadRawSector(lba, out);
        if (lba >= GetSectorCount()) return false;
        uint32_t pos = lba * sector;
        const uint32_t end = pos + sector;
        auto it = std::upper_bound(spans.begin(), spans.end(), pos,
            [](uint32_t p, const Span& span) { return p < span.start; }) - 1;
        while (pos < end) {
            const uint32_t ref = it->ref + (pos - it->start);
            uint32_t count = std::min(end, it[1].start) - pos;
            if (ref & 0x80000000u) {
                std::memcpy(out, literals.data() + (ref & 0x7fffffffu), count);
            } else {
                const uint32_t source = ref / sector;
                auto& entry = cache[source % cache.size()];
                if (entry.tag != source) {
                    entry.tag = UINT32_MAX;
                    if (!ISOReader::ReadRawSector(source, entry.bytes)) return false;
                    entry.tag = source;
                }
                count = std::min(count, sector - ref % sector);
                std::memcpy(out, entry.bytes + ref % sector, count);
            }
            pos += count;
            out += count;
            if (pos == it[1].start) ++it;
        }
        return true;
    }
};

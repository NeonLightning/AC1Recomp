#pragma once
#include "iso_reader.h"
#include "cue_sheet.h"
#include "psx_sha256.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <utility>
#include <vector>

// libchdr cdrom.h lacks C++ linkage guards.
extern "C" void ecc_generate(uint8_t*);

// Only the emulated drive sees the overlay. Setup and identification continue
// to use the original ISOReader. Each disc swap opens a fresh drive.
class GameDisc : public PS1::ISOReader {
    static constexpr uint32_t sector = 2352;
    struct Span { uint32_t start, ref; };
    struct Cache { uint32_t tag = UINT32_MAX; uint8_t bytes[sector]; };
    // Share only the verified immutable delta. Each drive, including the
    // read-ahead worker, owns its own seek position and sector cache.
    struct Delta {
        std::vector<Span> spans;
        std::vector<uint8_t> literals;
    };
    std::shared_ptr<const Delta> patch;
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

    bool originalAC = false;

    // The 1.0 master leaves XA Form 2 EDC blank. The delta copies even
    // fragments of those checksums into unrelated sectors, so restore them
    // on the cached source before evaluating COPY instructions.
    static void writeEDC(uint8_t* raw, unsigned end) {
        static const auto table = [] {
            std::array<uint32_t, 256> values{};
            for (unsigned i = 0; i < values.size(); ++i) {
                uint32_t n = i;
                for (int bit = 0; bit < 8; ++bit)
                    n = (n >> 1) ^ ((n & 1) ? 0xd8018001u : 0);
                values[i] = n;
            }
            return values;
        }();
        uint32_t edc = 0;
        for (unsigned i = 16; i < end; ++i)
            edc = (edc >> 8) ^ table[(edc ^ raw[i]) & 255];
        for (unsigned i = 0; i < 4; ++i) raw[end+i] = uint8_t(edc >> (8*i));
    }

    // Only for the pinned ac.acu. FDAT.T uses three MENU_TIM.T byte
    // sequences as a dictionary. Redirect those runs to identical bytes
    // elsewhere on 1.0, without changing the menu itself.
    static void remapArchive(std::vector<Span>& map) {
        auto it = std::lower_bound(map.begin(), map.end(), 84765 * sector,
            [](const Span& span, uint32_t pos) { return span.start < pos; });
        for (; it != map.end() && it->start < 85380 * sector; ++it) {
            switch (it->ref / sector) {
            case 100650: case 100662: it->ref += 34 * sector; break;
            case 100661: it->ref += 14 * sector + 336 - 1839; break;
            }
        }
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
        const bool original = prefix == ac10;
        const std::string patchPrefix = original ? ac11 : prefix;
        for (const auto& disc : known) {
            if (disc.bytes / sector != ISOReader::GetSectorCount() || patchPrefix != disc.prefix) continue;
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
            originalAC = original;
            if (originalAC) remapArchive(map);
            map.push_back({header[1], 0});
            // AC1 voice spans revisit distant source sectors. Keep their
            // working set for compressed discs to avoid decoding the same
            // CHD hunks on each small COPY (about 37 MiB while mounted).
            const bool compressedAC = patchPrefix == ac11 &&
                PSXRecompV4::path_has_extension_ci(GetBinPath(), ".chd");
            cache.resize(compressedAC ? 16384 : 256);
            patch = std::make_shared<Delta>(Delta{std::move(map),std::move(pool)});
            std::fprintf(stderr, "Undub active: %s\n", disc.file);
            return true;
        }
        return false;
    }

    static constexpr auto ac10 = "3a146b4726533ef2b81675d6448a1175073e8de5c65ffb1da8eef725fc9c2ed4";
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
            if (hash == ac10)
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
        const bool live = bool(patch);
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
        patch.reset();
        cache.clear();
        originalAC = false;
        firstVoice = endVoice = 0;
        if (!ISOReader::Open(path)) return false;
        const char* dir = std::getenv("AC1_UNDUB");
        if (dir && *dir && !mount(dir))
            std::fprintf(stderr, "Undub skipped: incompatible disc or missing/invalid index\n");
        identifyVoices();
        return true;
    }

    bool liveUndub() const { return bool(patch); }

    // Used on a new private handle only. The owner stops its worker before
    // changing the mount. No patch files are reopened in the background.
    bool openReadAhead(const std::string& path, const GameDisc& mounted) {
        if (!ISOReader::Open(path) || GetBinPath()!=mounted.GetBinPath()) return false;
        patch=mounted.patch;
        originalAC=mounted.originalAC;
        if (patch) cache.resize(256);
        return true;
    }
    uint32_t GetSectorCount() {
        return !patch ? ISOReader::GetSectorCount() : patch->spans.back().start / sector;
    }

    bool ReadSector(uint32_t lba, uint8_t* out) {
        if (!patch) return ISOReader::ReadSector(lba, out);
        uint8_t raw[sector];
        if (!ReadRawSector(lba, raw)) return false;
        std::memcpy(out, raw + 24, 2048);
        return true;
    }

    bool ReadRawSector(uint32_t lba, uint8_t* out) {
        if (!patch) return ISOReader::ReadRawSector(lba, out);
        if (lba >= GetSectorCount()) return false;
        if (originalAC) {
            // Preserve COPY.TXT, SYSTEM.CNF and the original executable.
            if (lba >= 23 && lba <= 120) return ISOReader::ReadRawSector(lba, out);
            // MENU_TIM.T and STAFF.STR move by 855 sectors. Mode 2
            // checksums exclude the MSF address, so only rewrite that.
            if ((lba >= 101150 && lba < 101891) || (lba >= 193475 && lba < 209993)) {
                if (!ISOReader::ReadRawSector(lba - 855, out)) return false;
                auto bcd = [](uint32_t n) { return uint8_t((n / 10) * 16 + n % 10); };
                const auto msf = lba + 150;
                out[12] = bcd(msf / 4500);
                out[13] = bcd(msf / 75 % 60);
                out[14] = bcd(msf % 75);
                return true;
            }
        }
        uint8_t* raw = out;
        uint32_t pos = lba * sector;
        const uint32_t end = pos + sector;
        const auto& spans=patch->spans;
        const auto& literals=patch->literals;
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
                    if (originalAC && (entry.bytes[18] & 0x20)) writeEDC(entry.bytes, 2348);
                    entry.tag = source;
                }
                count = std::min(count, sector - ref % sector);
                std::memcpy(out, entry.bytes + ref % sector, count);
            }
            pos += count;
            out += count;
            if (pos == it[1].start) ++it;
        }
        // Volume descriptor and root retain the SCUS identity alongside
        // the patch's relocated extents. Rebuild their Form 1 protection.
        if (originalAC && (lba == 16 || lba == 22)) {
            writeEDC(raw, 2072);
            ecc_generate(raw);
        }
        return true;
    }
};

#pragma once
// Host artwork for rigid model slots. The filename comes from the engine's
// fixed slot list, never a URI or file path from a mesh or manifest.
#include "gpu_hd_textures.h"
#include "texture_image_decode.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace acmodel {

template <size_t Count> class AlbedoSet {
    static constexpr size_t encodedLimit = 5 * 1024 * 1024;
    static constexpr size_t decodedLimit = 1024 * 1024 * 4;
    static constexpr size_t sceneLimit = 32 * 1024 * 1024;
    struct Surface {
        uint64_t key = 0;
        std::atomic<unsigned> refs{1};
        DecodedTextureImage image;
        void release() {
            if (refs.fetch_sub(1, std::memory_order_acq_rel) == 1)
                delete this;
        }
    };
    // Only stable keys cross the draw queue. Queued draws may use an
    // immutable GPU copy. After a reset, a cache miss uses the flat path.
    // Any upload already in progress holds a lease until it finishes.
    std::array<Surface*, Count> slots{};
    std::mutex lock;
    uint64_t serial = 0;
    size_t resident = 0;

    uint64_t read(size_t slot, const std::filesystem::path& path, std::uintmax_t n) {
        if (!n || n > encodedLimit)
            return 0;
        std::ifstream stream(path, std::ios::binary);
        std::vector<uint8_t> bytes(static_cast<size_t>(n));
        if (!stream.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) ||
            stream.peek() != std::char_traits<char>::eof())
            return 0;
        TextureImageProbe probe;
        std::string error;
        if (!texture_image_probe(bytes.data(), bytes.size(), decodedLimit, probe, error) ||
            probe.format != TextureImageFormat::Png || !probe.width || !probe.height ||
            probe.width > 1024 || probe.height > 1024)
            return 0;
        DecodedTextureImage decoded;
        if (!texture_image_decode(bytes.data(), bytes.size(), decodedLimit, decoded, error) ||
            !decoded.rgba || decoded.width != probe.width || decoded.height != probe.height)
            return 0;
        for (size_t a = 3; a < decoded.byte_size(); a += 4)
            if (decoded.rgba[a] != 255)
                return 0;

        std::lock_guard<std::mutex> guard(lock);
        if (slots[slot] || decoded.byte_size() > sceneLimit - resident)
            return 0;
        auto* entry = new (std::nothrow) Surface;
        if (!entry)
            return 0;
        entry->key = (++serial) * Count + slot;
        entry->image = std::move(decoded);
        resident += entry->image.byte_size();
        slots[slot] = entry;
        return entry->key;
    }

public:
    ~AlbedoSet() { clear(); }
    uint64_t load(size_t slot, std::filesystem::path path) {
        path.replace_extension(".albedo.png");
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(path, ec);
        if (ec || !std::filesystem::exists(status) || slot >= Count)
            return 0;
        const auto size = std::filesystem::is_regular_file(status) ?
                          std::filesystem::file_size(path, ec) : 0;
        return ec ? 0 : read(slot, path, size);
    }

    void clear(size_t first = 0, size_t end = Count) {
        std::lock_guard<std::mutex> guard(lock);
        for (size_t i = first; i < end && i < Count; ++i) {
            if (auto* entry = slots[i]) {
                slots[i] = nullptr;
                resident -= entry->image.byte_size();
                entry->release();
            }
        }
    }

    bool acquire(uint64_t key, GpuHdTextureImage* out) {
        if (!out || !key)
            return false;
        std::lock_guard<std::mutex> guard(lock);
        auto* entry = slots[key % Count];
        if (!entry || entry->key != key)
            return false;
        entry->refs.fetch_add(1, std::memory_order_relaxed);
        *out = {};
        out->lease = entry;
        out->rgba = entry->image.rgba.get();
        out->width = entry->image.width;
        out->height = entry->image.height;
        out->stride = 4 * out->width;
        out->cache_key = key;
        out->generation = UINT64_MAX;
        out->source_width = out->source_height = 256;
        out->alpha_mode = 2;
        return true;
    }
    static void release(GpuHdTextureImage* out) {
        if (out && out->lease) {
            static_cast<Surface*>(out->lease)->release();
            *out = {};
        }
    }
};
} // namespace acmodel

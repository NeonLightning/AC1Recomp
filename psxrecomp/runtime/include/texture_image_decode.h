#ifndef PSX_TEXTURE_IMAGE_DECODE_H
#define PSX_TEXTURE_IMAGE_DECODE_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <memory>

enum class TextureImageFormat { Png, Jpeg, WebP };

struct TextureImageProbe {
    uint32_t width = 0;
    uint32_t height = 0;
    TextureImageFormat format = TextureImageFormat::Png;
};

struct DecodedTextureImage {
    TextureImageFormat format = TextureImageFormat::Png;
    uint32_t width = 0;
    uint32_t height = 0;
    // Retain the decoder allocation with its matching release function.
    // The pack's shared image leases keep it alive across cache eviction.
    using Pixels = std::unique_ptr<uint8_t[], void (*)(void*)>;
    static void free_array(void* p) { delete[] static_cast<uint8_t*>(p); }
    Pixels rgba{nullptr, free_array};
    // Decoders can synthesize an opaque alpha channel for a three-channel file.
    bool png_rgba8 = false;

    size_t byte_size() const { return size_t(width) * height * 4; }
    void allocate() { rgba = Pixels(new uint8_t[byte_size()], free_array); }
};

constexpr size_t TEXTURE_IMAGE_MAX_ENCODED_BYTES = 64u * 1024u * 1024u;
constexpr size_t TEXTURE_IMAGE_DEFAULT_DECODED_BUDGET = 64u * 1024u * 1024u;
constexpr uint32_t TEXTURE_IMAGE_MAX_DIMENSION = 8192;

// Encoded bytes are supplied by the caller: these helpers perform no I/O.
// Limits are checked before allocating decoded pixels. RGBA alpha is retained
// verbatim; the texture renderer separately classifies PSX transparency.
bool texture_image_probe(const uint8_t* encoded, size_t encoded_size,
                         size_t decoded_budget, TextureImageProbe& probe,
                         std::string& error);
bool texture_image_decode(const uint8_t* encoded, size_t encoded_size,
                          size_t decoded_budget, DecodedTextureImage& image,
                          std::string& error);

#endif

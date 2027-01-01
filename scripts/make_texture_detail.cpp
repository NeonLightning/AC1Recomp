// Encode a lossless color detail layer for a single texture dump.
// c++ -std=c++17 -O2 scripts/make_texture_detail.cpp -o make-detail -lpng
#include <png.h>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Raster {
    unsigned width, height;
    std::vector<uint8_t> data;
    explicit Raster(const char* path, unsigned limit = 1024) {
        png_image src{};
        src.version = PNG_IMAGE_VERSION;
        struct Close {
            png_image& image;
            ~Close() { png_image_free(&image); }
        } close{src};
        if (!png_image_begin_read_from_file(&src, path))
            throw std::runtime_error(std::string(path) + " " + src.message);
        if (src.width > limit || src.height > limit)
            throw std::runtime_error("Texture exceeds " + std::to_string(limit) + " pixels on one side.");
        width = src.width;
        height = src.height;
        src.format = PNG_FORMAT_RGBA;
        data.resize(PNG_IMAGE_SIZE(src));
        if (!png_image_finish_read(&src, nullptr, data.data(), 0, nullptr))
            throw std::runtime_error(src.message);
    }
};
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fprintf(stderr, "Usage: make-detail native-dump.png improved.png [detail-|detaila-]dump.png\n");
        return 2;
    }
    namespace fs = std::filesystem;
    try {
        const fs::path native(argv[1]), output(argv[3]);
        const bool alpha = output.filename() == "detaila-" + native.filename().string();
        if (native.extension() != ".png" || (!alpha && output.filename() != "detail-" + native.filename().string()))
            throw std::runtime_error("Use detail- or detaila- followed by the original PNG dump filename.");
        const std::string stem = native.stem().string();
        if (stem.rfind("texupload-", 0) != 0 && stem.rfind("texpage-", 0) != 0)
            throw std::runtime_error("Expected a texupload- or texpage- dump name.");
        if (stem.find("C16-") == std::string::npos && stem.find("-P0-") == std::string::npos)
            throw std::runtime_error("Indexed detail patches require a P0 palette range from the source.");
        if (fs::symlink_status(output).type() != fs::file_type::not_found)
            throw std::runtime_error("Output path already exists.");
        const Raster base(argv[1]), high(argv[2], alpha ? 2048 : 1024);
        const unsigned scale = high.width / base.width;
        if (scale < 2 || scale > 4 || high.width != base.width * scale || high.height != base.height * scale)
            throw std::runtime_error("Use a uniform 2x, 3x or 4x enlargement.");
        const unsigned channels = alpha ? 4u : 3u;
        std::vector<uint8_t> detail(high.width * high.height * channels);
        for (unsigned y = 0; y < high.height; ++y) {
            for (unsigned x = 0; x < high.width; ++x) {
                const unsigned i = y * high.width + x;
                const unsigned j = (y / scale) * base.width + x / scale;
                if (!alpha && high.data[4*i+3] != base.data[4*j+3])
                    throw std::runtime_error("Alpha changed. Preserve the native mask or use detaila-.");
                for (unsigned c = 0; c < channels; ++c)
                    detail[channels*i+c] = uint8_t(high.data[4*i+c] - base.data[4*j+c] + 128);
            }
        }
        png_image dst{};
        dst.version = PNG_IMAGE_VERSION;
        dst.width = high.width;
        dst.height = high.height;
        dst.format = alpha ? PNG_FORMAT_RGBA : PNG_FORMAT_RGB;
        if (!png_image_write_to_file(&dst, argv[3], 0, detail.data(), 0, nullptr))
            throw std::runtime_error(dst.message);
        return 0;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "make-detail: %s\n", ex.what());
        return 1;
    }
}

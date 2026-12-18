// Pass the original image and a separately patched reference BIN.
// AC1_UNDUB points to the directory of imported .acu files.
#include "../psxrecomp/runtime/src/undub.hpp"

int main(int argc, char** argv) {
    const bool ac10 = argc == 4 && !std::strcmp(argv[3], "--ac10");
    if (argc != 3 && !ac10) return 2;
    psx_sha256_ctx hash;
    psx_sha256_init(&hash);
    GameDisc disc;
    std::ifstream expected(argv[2], std::ios::binary | std::ios::ate);
    if (!disc.Open(argv[1]) || expected.tellg() != disc.GetSectorCount()*2352ULL) return 1;
    expected.seekg(0);
    uint8_t raw[2352], data[2048], ref[2352];
    for (uint32_t i = 0; i < disc.GetSectorCount(); ++i) {
        // Compare all shared sectors to an independent 1.1 Xdelta result.
        // The full digest below also covers the preserved 1.0 content.
        const bool local = ac10 && (i == 16 || i == 22 || i == 23 || i == 38 ||
            (i >= 101150 && i < 101891) || (i >= 193475 && i < 209993));
        if (ac10 && disc.voiceSector(i) != (i >= 43596 && i < 72764)) return 1;
        if (!expected.read(reinterpret_cast<char*>(ref), sizeof ref) ||
            !disc.ReadRawSector(i, raw) || (!local && std::memcmp(raw, ref, 2352)) ||
            !disc.ReadSector(i, data) || std::memcmp(data, raw + 24, 2048)) {
            std::fprintf(stderr, "Mismatch at sector %u\n", i);
            return 1;
        }
        if (ac10) psx_sha256_update(&hash, raw, sizeof raw);
    }
    if (ac10) {
        uint8_t digest[32];
        psx_sha256_final(&hash, digest);
        char hex[65];
        for (unsigned i = 0; i < 32; ++i) std::snprintf(hex + 2*i, 3, "%02x", digest[i]);
        if (std::strcmp(hex, "20032e54ca979cacd882b39adc72d80b4c1ce51728ad34dab2178d394d553792")) {
            std::fprintf(stderr, "Unexpected AC1 v1.0 virtual disc digest %s\n", hex);
            return 1;
        }
    }
    if (disc.ReadRawSector(disc.GetSectorCount(), raw)) return 1;
    std::printf("Matched %u sectors of %s\n", disc.GetSectorCount(), ac10 ? "AC1 v1.0 live Undub" : argv[2]);
}

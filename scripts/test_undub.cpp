// Pass the original image and a separately patched reference BIN.
// AC1_UNDUB points to the directory of imported .acu files.
#include "../psxrecomp/runtime/src/undub.hpp"

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    GameDisc disc;
    std::ifstream expected(argv[2], std::ios::binary | std::ios::ate);
    if (!disc.Open(argv[1]) || expected.tellg() != disc.GetSectorCount()*2352ULL) return 1;
    expected.seekg(0);
    uint8_t raw[2352], data[2048], ref[2352];
    for (uint32_t i = 0; i < disc.GetSectorCount(); ++i) {
        if (!expected.read(reinterpret_cast<char*>(ref), sizeof ref) ||
            !disc.ReadRawSector(i, raw) || std::memcmp(raw, ref, 2352) ||
            !disc.ReadSector(i, data) || std::memcmp(data, ref + 24, 2048)) {
            std::fprintf(stderr, "Mismatch at sector %u\n", i);
            return 1;
        }
    }
    if (disc.ReadRawSector(disc.GetSectorCount(), raw)) return 1;
    std::printf("Matched %u sectors of %s\n", disc.GetSectorCount(), argv[2]);
}

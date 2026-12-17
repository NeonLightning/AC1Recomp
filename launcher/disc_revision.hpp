#pragma once
#include <string_view>

namespace AcDisc {
// Verified identical boot code. Keep the mounted serial for disc reporting
// and achievements, but allow the same program and memory layout.
inline bool is_ac1_rerelease(std::string_view game, std::string_view disc) {
    return game == "SCUS-94182" && disc == "SLUS-01323";
}
}

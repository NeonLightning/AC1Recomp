// Hand off an immutable hint ID. The render thread never follows a guest
// pointer or a queue owned by the drive thread. Serial changes invalidate
// work even when the same mission is immediately restarted.
#pragma once
#include <atomic>
#include <cstdint>

namespace AcPreload::Render {
inline std::atomic<uint32_t> job{0};
constexpr unsigned revision(uint32_t id) { return (id>>8)&15u; }
constexpr unsigned request(uint32_t id) { return id&255u; }
inline void clear() { job.store(0,std::memory_order_release); }
inline void start(unsigned rev,unsigned number) {
    // Only the simulation thread publishes jobs.
    static uint32_t serial=0;
    if ((rev!=10 && rev!=11) || number>50) { clear(); return; }
    // Bit 12 is reserved by the private timing log format.
    job.store(((++serial)<<13)|(rev<<8)|number,std::memory_order_release);
}
} // namespace AcPreload::Render

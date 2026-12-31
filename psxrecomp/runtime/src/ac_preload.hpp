#pragma once
#include "ac_preload_signals.hpp"
#include <filesystem>

namespace AcPreload {
struct Cache { std::filesystem::path folder, marker; };
bool start(const char* path, unsigned revision, const Cache&);
void stop();
unsigned mountedRevision();
uint64_t mountEpoch();
// Owner-thread queries. The presentation token is not part of a save.
uint64_t loadingStatus();
void finishLoading();
void dispatch(Event, unsigned request, uint32_t kit = 0);
} // namespace AcPreload

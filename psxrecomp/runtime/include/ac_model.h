#pragma once
#include <stdint.h>

/* Opt-in presentation hooks on the simulation thread. No mod code runs here.
 * Only AC players built with the model loader call these entry points. */
#ifdef __cplusplus
namespace PSXRecomp::GTE {
struct GTEState;
}
namespace acmodel {
enum class Disc { Unknown, Ac10, Ac11, PP, MoA };
void bind(Disc disc);
void invalidate();
void project(const uint32_t* registers, const PSXRecomp::GTE::GTEState& gte, bool single);
} // namespace acmodel
extern "C" {
#endif

extern int ac_model_enabled;
int ac_model_face(uint32_t address, const uint32_t* packet, int words, int dx, int dy);

#ifdef __cplusplus
}
#endif

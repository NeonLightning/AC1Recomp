#pragma once
#include "hard_lock.hpp"

namespace AcPresentation {

// The tracked and four-legged control paths have a second callback.
// Require the matching movement mode as well as the scene signatures.
// Keep this separate from targeting and input, which have their own rules.
inline bool combat_scene(const AcHardLock::Layout& scene, const uint8_t* ram, uint32_t stride = 0) {
    using Gate = AcHardLock::Session;
    if (!ram)
        return false;
    if (Gate::overlay_valid(scene, ram))
        return true;
    uint32_t controller, mode;
    switch (scene.controller_pc) {
    case 0x8080c:
        controller = 0x8238c;
        mode = 0x27a;
        break;
    case 0x7e2d0:
        controller = 0x7fe0c;
        mode = 0x280;
        break;
    case 0x7e920:
        controller = 0x804d0;
        mode = 0x280;
        break;
    case 0x86840:
        controller = 0x88364;
        mode = 0x278;
        break;
    case AcHardLock::moa_arena.controller_pc:
        controller = AcHardLock::moa_arena_alt_controller;
        mode = AcHardLock::moa_arena_movement;
        break;
    default:
        return false;
    }
    const auto id = ram[scene.state + mode];
    if (id != 1 && id != 2)
        return false;
    if (stride && stride != (id == 1 ? 17u : 25u))
        return false;
    auto alternate = scene;
    alternate.controller_pc = controller;
    return Gate::overlay_valid(alternate, ram);
}

} // namespace AcPresentation

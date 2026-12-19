#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace AcAnalog {
// The digital actions still select the game's own animation and collision
// paths. Apply the stick magnitude before those paths consume each step.
struct Sticks {
    int walk = 0, yaw = 0, pitch = 0;
    int x = 0, forward = 0;
    // X and Z are returned separately within the same animation call.
    int oldX = 0, deltaX = 0;
    bool haveX = false;
    // Blend linear and quadratic response without introducing a frame of lag.
    static int response(int n) {
        return n ? std::max(1, (n * (127 + n) + 127) / 254) : 0;
    }
    bool active(const char* name) const {
        if (!std::strcmp(name,"ls_left") || !std::strcmp(name,"ls_right")) return x != 0;
        if (!std::strcmp(name,"ls_up") || !std::strcmp(name,"ls_down")) return forward != 0;
        if (!std::strcmp(name,"rs_left") || !std::strcmp(name,"rs_right")) return yaw != 0;
        if (!std::strcmp(name,"rs_up") || !std::strcmp(name,"rs_down")) return pitch != 0;
        return true;
    }
    void sample(const uint8_t* axes) {
        auto axis = [](uint8_t a) { return std::min(127, std::abs(int(a)-128)); };
        x = std::clamp(int(axes[0])-128,-127,127);
        forward = std::clamp(128-int(axes[1]),-127,127);
        walk = response(std::min(127, int(std::hypot(x,forward) + .5)));
        yaw = response(axis(axes[2]));
        pitch = response(axis(axes[3]));
    }
};
inline int scaled(int value, int magnitude) {
    return (value * magnitude + (value < 0 ? -63 : 63)) / 127;
}
// US mission overlays. AC1's two retail boot programs share this layout.
// Offsets refer to guest RAM, never to host process addresses.
struct Layout {
    uint32_t actor, input, bindings, turnLimit, elevationSpeed;
    uint32_t turn, left, right, pitch, stepX, stepZ;
    uint32_t walkAction, controller, extra;
};
constexpr Layout ac1 = {
    0x1a26b8,0x40fa8,0x41230,0x411b6,0x411c2,
    0x79798,0x79d58,0x79e64,0x794c0,0x4efe0,0x4f008,
    0x79980,0x8080c,0
};
constexpr Layout pp = {
    0x1e2de0,0x424f0,0x4277e,0x426fe,0x4270a,
    0x774c0,0x77a9c,0x77ba0,0x771ec,0x4d5a4,0x4d5cc,
    0x77690,0x7e2d0,0
};
constexpr Layout moa = {
    0x1e7248,0x4519c,0x45426,0x453a6,0x453b2,
    0x7f73c,0x7fd18,0x7fe1c,0x7f468,0x550f8,0x55120,
    0x7f90c,0x86840,8
};

inline void adjust(const Layout& l, uint32_t pc, uint32_t* r, uint8_t* mem, Sticks& s) {
    pc &= 0x1fffffffu;
    if (pc!=l.turn && pc!=l.pitch && pc!=l.left && pc!=l.right && pc!=l.stepX && pc!=l.stepZ) return;
    const uint32_t player = 0x80000000u+l.actor;
    auto word = [mem](unsigned a) { uint32_t v; std::memcpy(&v,mem+a,4); return v; };
    auto half = [mem](unsigned a) { int16_t v; std::memcpy(&v,mem+a,2); return int(v); };
    auto capSpeed = [&](unsigned a, int cap) {
        const int16_t v=int16_t(std::clamp(half(a),-cap,cap));
        std::memcpy(mem+a,&v,2);
    };
    // Overlay addresses are reused. Require both the player callback and
    // matching turn code, even when resuming in the middle of a mission.
    if (word(l.actor+84+l.extra)!=0x80000000u+l.controller ||
        word(l.left)!=0x96020012 || word(l.turn+4)!=0x3c028004) return;
    const uint16_t buttons = uint16_t(half(l.input));
    auto held = [&](int a, int b) {
        return buttons & (half(l.bindings+a*2) | half(l.bindings+b*2));
    };
    if (pc==l.turn) {
        // Moving turn. Preserve the leg-specific acceleration and maximum.
        if (r[4]==player && s.yaw && held(2,3) && r[6] && r[6]<=4096) {
            r[6]=std::max(1, scaled(int(r[6]),s.yaw));
            r[5]=std::min(r[5],r[6]);
        }
    } else if (pc==l.left || pc==l.right) {
        // Separate pivot animations store their angular speed in the actor.
        const int maxTurn=half(l.turnLimit);
        if (r[16]==player && s.yaw && held(2,3) && maxTurn>0 && maxTurn<=4096)
            capSpeed(l.actor+204+l.extra,std::max(1,scaled(maxTurn,s.yaw)));
    } else if (pc==l.pitch) {
        // After pitch acceleration, before elevation and limit checks.
        if (s.pitch && held(9,11))
            capSpeed(l.elevationSpeed,std::max(1,scaled(48,s.pitch)));
    } else if (s.walk && r[17]==player+8 && r[16]==player+100+l.extra &&
               word(l.actor+76+l.extra)==0x80000000u+l.walkAction &&
               (held(0,1) || held(8,10)) &&
               word(l.stepX)==0x86250002 && word(l.stepZ)==0xa6220004) {
        // Walking animation returns world X/Z in v0. Scale just its delta
        // before collision. Leave vertical motion and boost alone.
        const int old=half(l.actor+8+(pc==l.stepZ?4:0));
        const int delta=int16_t(r[2]-old);
        if (pc==l.stepX) {
            s.haveX=std::abs(delta)<512;
            s.oldX=old;
            s.deltaX=delta;
            if (s.haveX) r[2]=uint32_t(old+scaled(delta,s.walk));
            return;
        }
        const bool pair=s.haveX;
        s.haveX=false;
        if (std::abs(delta)>=512) return;
        r[2]=uint32_t(old+scaled(delta,s.walk));
        if (!pair || half(l.actor+8)!=s.oldX+scaled(s.deltaX,s.walk)) return;

        // Rotate the game's horizontal step from the selected animation's
        // direction to the actual stick angle. This preserves the AC's
        // heading, gait and speed limits without steering the camera.
        auto down=[&](int i) { return int((buttons & half(l.bindings+i*2))!=0); };
        const int side=down(10)-down(8), front=down(0)-down(1);
        const int dot=side*s.x+front*s.forward, cross=front*s.x-side*s.forward;
        if (dot<=0 || !cross || std::abs(cross)>dot) return;
        const double scale=s.walk/(127.0*std::hypot(dot,cross));
        const int16_t x=int16_t(s.oldX+std::lround((s.deltaX*dot+delta*cross)*scale));
        const int z=old+int(std::lround((delta*dot-s.deltaX*cross)*scale));
        std::memcpy(mem+l.actor+8,&x,2);
        r[2]=uint32_t(z);
    }
}
}

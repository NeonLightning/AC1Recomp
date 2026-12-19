#include "../launcher/native_analog.hpp"
#include <cassert>
#include <vector>

int main() {
    using namespace AcAnalog;
    Sticks center;
    assert(!center.active("rs_left") && !center.active("ls_up") && center.active("dpad_left"));
    for (int i=1; i<=127; ++i)
        assert(Sticks::response(i) >= Sticks::response(i-1) && Sticks::response(i) <= i);
    assert(Sticks::response(127)==127);
    for (const auto& l : {ac1, pp, moa}) {
        std::vector<uint8_t> m(2097152);
        uint32_t r[32]{};
        auto set=[&](unsigned a,uint32_t v){std::memcpy(m.data()+a,&v,4);};
        auto value=[&](unsigned a){int16_t v;std::memcpy(&v,m.data()+a,2);return int(v);};
        auto step=[&](uint32_t pc,int n) {
            uint8_t axes[]={128,uint8_t(128-n),uint8_t(128+n),uint8_t(128+n)};
            Sticks s;
            s.sample(axes);
            adjust(l,0x80000000u+pc,r,m.data(),s);
        };
        const unsigned player=0x80000000u+l.actor;
        set(l.input,1);
        for (int i=0;i<12;++i) m[l.bindings+i*2]=1;
        set(l.turn+4,0x3c028004);
        set(l.left,0x96020012);
        set(l.turnLimit,38);
        set(l.elevationSpeed,48);
        r[4]=player;r[6]=38;r[5]=6;
        step(l.turn,64);
        assert(r[6]==38); // different overlay
        set(l.actor+84+l.extra,0x80000000u+l.controller);
        step(l.turn,64);
        assert(r[6]==14 && r[5]==6);
        r[16]=player;
        set(l.actor+204+l.extra, uint16_t(-38));
        step(l.right,64);
        assert(value(l.actor+204+l.extra)==-14);
        step(l.pitch,64);
        assert(value(l.elevationSpeed)==18);
        set(l.actor+76+l.extra,0x80000000u+l.walkAction);
        set(l.stepX,0x86250002);set(l.stepZ,0xa6220004);
        r[16]=player+100+l.extra;r[17]=player+8;
        set(l.actor+8,100);
        r[2]=68;
        step(l.stepX,64);
        assert(r[2]==88);
        r[17]+=368;
        step(l.stepX,64);
        assert(r[2]==88); // other actor
        r[17]=player+8;
        step(l.stepX,127);
        assert(r[2]==88);
        step(l.stepX,0);
        assert(r[2]==88);

        // A shallow right deflection must steer between walking animations.
        m[l.bindings+2]=0;
        m[l.bindings+8*2]=0;
        Sticks pair;
        uint8_t axes[]={160,32,128,128};
        pair.sample(axes);
        set(l.actor+12,100);
        r[2]=120;
        adjust(l,0x80000000u+l.stepX,r,m.data(),pair);
        set(l.actor+8,r[2]);
        r[2]=120;
        adjust(l,0x80000000u+l.stepZ,r,m.data(),pair);
        assert(value(l.actor+8)==106 && r[2]==119);
    }
}

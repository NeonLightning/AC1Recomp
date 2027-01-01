// c++ -std=c++17 scripts/test_cheats.cpp -o /tmp/test-cheats && /tmp/test-cheats
#include "../launcher/cheats.hpp"
#include <cassert>
#include <fstream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using namespace AcCheats;
    Session session;
    std::vector<uint8_t> ram(2097152);
    auto put = [&](int pos,unsigned x) { ram[pos] = x; ram[pos+1] = x>>8; };
    auto get = [&](int pos) { return ram[pos] | (ram[pos+1]<<8); };
    auto projectActor = [&](const AcHardLock::Layout& layout) {
        auto set32 = [&](unsigned pos, unsigned value) {
            put(pos, value);
            put(pos + 2, value >> 16);
        };
        set32(layout.tick_pc, layout.tick_insn);
        set32(layout.cam3p_pc, layout.cam3p_insn);
        set32(layout.actor_base, 1);
        set32(layout.actor_base + layout.off.actor_ctrl, 0x80000000u | layout.controller_pc);
    };
    for (const auto& p: profiles) {
        const std::string arg = std::string(p.serial)+":255";
        session.start(p.serial,p.serial,arg.c_str(),true);
        assert(!session.flags);
        session.start(p.serial,"UNKNOWN",arg.c_str(),false);
        assert(!session.flags);
        session.start(p.serial,p.serial,nullptr,false);
        session.tick(ram.data());
        assert(!session.flags && get(p.credits)==0);
        session.start(p.serial,p.serial,arg.c_str(),false);
        assert(session.flags==p.allowed);
        put(p.energy,300);
        put(p.energy+0x246,29000);
        put(p.ammo-2,80);
        put(p.ammo,12);
        put(p.armor,8000);
        put(p.armor+2,24000);
        put(0x7b7ca,0x1040);
        if (&p == profiles+1) {
            // A stale arena flag can also be present during a mission.
            put(0x7bbae,0x1040);
            session.tick(ram.data());
            assert(get(p.armor)==8000);
            projectActor(AcHardLock::pp_mission);
        }
        session.tick(ram.data());
        assert(get(p.credits)+(get(p.credits+2)<<16)==9999999);
        assert(get(p.energy)==29000 && get(p.ammo)==80);
        assert(get(p.armor)==24000 && ram[p.inventory]==1);
        if (&p == profiles+1) {
            unsigned parts = 0;
            for (int i=0;i<256;i++) parts += ram[p.inventory+i]!=0;
            assert(parts==160);
            for (int i : {10,21,54,55,79,84,172,178}) assert(ram[p.inventory+i]==1);
            for (int i : {11,22,37,60,62,68,73,77,78,82,85,173,179,241})
                assert(ram[p.inventory+i]==0);
            ram[p.inventory+10]=2;
            session.tick(ram.data());
            assert(ram[p.inventory+10]==2);
        }
        if (p.arena) {
            put(0x7bbae,0x1040); put(0x41578,1);
            put(p.arena,500); put(p.arena+2,21000);
            if (&p==profiles+1) {
                session.tick(ram.data());
                assert(get(p.arena)==500);
                // During handoff both layouts can appear valid. Leave both AP
                // values alone until the previous actor is gone and replay ends.
                put(p.armor,6000);
                projectActor(AcHardLock::pp_arena);
                session.tick(ram.data());
                assert(get(p.armor)==6000 && get(p.arena)==500);
                put(AcHardLock::pp_mission.actor_base,0);
                ram[AcHardLock::pp_arena.replay_flag]=1;
                session.tick(ram.data());
                assert(get(p.armor)==6000 && get(p.arena)==500);
                ram[AcHardLock::pp_arena.replay_flag]=0;
                put(0x1d1ff0,15400); put(0x734f0,0xcd45);
            }
            session.tick(ram.data());
            assert(get(p.arena)==21000);
            if (&p==profiles+1) {
                assert(get(p.armor)==6000 && get(0x1d1ff0)==15400 && get(0x734f0)==0xcd45);
            }
        }
        ram.assign(ram.size(),0);
    }
    for (auto serial : {"SCUS-94182","SLUS-01323"}) {
        // Simulate a profile bound in a different translation unit. The
        // Phantasma grant also writes past the end of the AC1 inventory.
        ram.assign(ram.size(),0);
        session.start("SCUS-94182",serial,"SCUS-94182:48",false);
        assert(session.p && session.flags == (Parts|Plus));
        const Profile copy = *session.p;
        session.p = &copy;
        const unsigned inv = copy.inventory;
        ram[inv+32] = 2;
        ram[0x39d21] = 0xa5;
        auto expected = ram;
        for (int i=0;i<147;i++) expected[inv+i]=1;
        expected[inv+32] = 2;
        for (int i : {36,38,41,44,49,53,54,58,127}) expected[inv+i]=0;
        expected[0x39d20] = 6;
        session.tick(ram.data());
        assert(ram == expected);
        for (int level : {1,4,5,6,7,255}) {
            ram[0x39d20] = level;
            expected[0x39d20] = level < 6 ? 6 : level;
            session.tick(ram.data());
            assert(ram == expected);
        }
        session.start("SCUS-94182",serial,"SCUS-94182:48",true);
        ram.assign(ram.size(),0);
        expected = ram;
        session.tick(ram.data());
        assert(ram == expected);
    }
    for (auto serial : {"SLUS-01030","SLUS-01081"}) {
        ram.assign(ram.size(),0);
        const auto inv=profiles[2].inventory;
        ram[inv+52]=1;
        ram[inv+82]=ram[inv+123]=1;
        ram[inv+41]=2;
        ram[inv-1]=ram[inv+248]=9;
        session.start("SLUS-01030",serial,"SLUS-01030:2",false);
        session.tick(ram.data());
        assert(ram[inv+52]==1 && ram[inv+82]==1 && ram[inv+123]==1 && ram[inv+42]==0);
        session.start("SLUS-01030",serial,"SLUS-01030:16",false);
        const Profile copy = *session.p;
        session.p = &copy;
        session.tick(ram.data());
        unsigned parts=0;
        for (int i=0;i<248;i++) parts+=ram[inv+i]!=0;
        assert(parts==187);
        for (int i : {30,41,42,53,56,61,62,63,71,79,124,136,143,181,218})
            assert(ram[inv+i]);
        for (int i : {15,23,38,39,40,51,52,60,68,78,82,86,102,119,123,137,151,182,194,205,215,217})
            assert(!ram[inv+i]);
        ram[inv+52]=1;
        session.tick(ram.data());
        assert(!ram[inv+52] && ram[inv+41]==2 && ram[inv-1]==9 && ram[inv+248]==9);
    }
    ram.assign(ram.size(),0);
    session.start("SLUS-01030","SLUS-01081","SLUS-01030:1",false);
    assert(session.flags==Credits);
    session.start("SLUS-01030","SLUS-01030","SCUS-94182:1",false);
    assert(!session.flags);
    session.start("SCUS-94182","SLUS-01323","SCUS-94182:1",false);
    assert(session.flags==Credits && session.p==profiles);
    session.start("SCUS-94182","SLUS-01323","SCUS-94182:1",true);
    assert(!session.flags);
    session.start("SCUS-94182","SLUS-00670","SCUS-94182:1",false);
    assert(!session.flags);
    session.start("SCUS-94182","SCUS-94182","SCUS-94182:255",false);
    if (argc==3) {
        // Optional private 2 MiB RAM snapshots from the menu and a mission.
        auto load=[&](const char* f) {
            std::ifstream in(f,std::ios::binary);
            assert(in.read(reinterpret_cast<char*>(ram.data()),ram.size()));
        };
        load(argv[1]);
        const auto menu=ram;
        session.tick(ram.data());
        assert(get(0x1a2818)==(menu[0x1a2818]|menu[0x1a2819]<<8));
        load(argv[2]);
        put(0x40fbe,500); put(0x4128a,8); put(0x1a2818,4000);
        session.tick(ram.data());
        assert(get(0x40fbe)==28000 && get(0x4128a)==200 && get(0x1a2818)==33536);
        assert(ram[0x39d20]>=6 && get(0x19f52c)==65535);
    }
}

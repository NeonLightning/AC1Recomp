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
        session.tick(ram.data());
        assert(get(p.credits)+(get(p.credits+2)<<16)==9999999);
        assert(get(p.energy)==29000 && get(p.ammo)==80);
        assert(get(p.armor)==24000 && ram[p.inventory]==1);
        if (p.arena) {
            put(0x7bbae,0x1040); put(0x41578,1);
            put(p.arena,500); put(p.arena+2,21000);
            session.tick(ram.data());
            assert(get(p.arena)==21000);
        }
        ram.assign(ram.size(),0);
    }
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
        assert(get(0x39d20)==1 && get(0x19f52c)==65535);
    }
}

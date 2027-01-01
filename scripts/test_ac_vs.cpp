// c++ -std=c++17 scripts/test_ac_vs.cpp -o /tmp/ac-vs && /tmp/ac-vs
#include "../psxrecomp/runtime/include/ac_vs.hpp"
#include <cassert>

static void test_layouts() {
    // Keep the expected serial pairs and offsets independent of layout().
    // The second AC1 release and Arena Disc 2 use their original game's ID.
    using namespace AcVs;
    constexpr Layout expected[] = {
        {0x1a4e88, 0x4d23c, 0x1a2812, '1'},
        {0x19f830, 0x4b5ac, 0x19d1c3, 'P'},
        {0x1b5618, 0x535fc, 0x1b204f, 'M'},
    };
    constexpr const char* ids[] = {
        "SCUS-94182", "SLUS-01323", "SLUS-00670", "SLUS-01030", "SLUS-01081",
        "", "SLUS-0108", "SLUS-00670x", "scus-94182", "SLUS-01031",
    };
    const Layout* const groups[] = {&ac1, &phantasma, &arena};
    const struct { std::string_view game, disc; const Layout* menu; } pairs[] = {
        {"SCUS-94182", "SCUS-94182", &ac1},
        {"SCUS-94182", "SLUS-01323", &ac1},
        {"SLUS-00670", "SLUS-00670", &phantasma},
        {"SLUS-01030", "SLUS-01030", &arena},
        {"SLUS-01030", "SLUS-01081", &arena},
    };
    for (auto game : ids) {
        for (auto disc : ids) {
            const Layout* want = nullptr;
            for (const auto& pair : pairs)
                if (pair.game == game && pair.disc == disc) want = pair.menu;
            assert(layout(game, disc) == want);
        }
    }

    static uint8_t ram[2 * 1024 * 1024];
    for (unsigned i = 0; i < 3; ++i) {
        const auto& menu = *groups[i];
        const auto& pos = expected[i];
        assert(menu.wire_id == pos.wire_id && !menu.at_start(nullptr));
        // Start with nonzero neighbors so only the one-byte cursor matters.
        std::memset(ram, 0xff, sizeof ram);
        ram[pos.cursor] = 0;
        std::memcpy(ram + pos.label, "VS START", 9);
        assert(!menu.at_start(ram)); // a resident string alone is insufficient
        const uint8_t row[] = {1,0,1,1, 0,0,0,0, 4,0,7,0};
        std::memcpy(ram + pos.row, row, sizeof row);
        const uint32_t address = 0x80000000u + pos.label;
        for (int byte = 0; byte < 4; ++byte)
            ram[pos.row + sizeof row + byte] = uint8_t(address >> (8 * byte));
        for (auto other : groups) assert(other->at_start(ram) == (other == &menu));
        for (int cursor = 1; cursor <= 255; ++cursor) {
            ram[pos.cursor] = uint8_t(cursor);
            assert(!menu.at_start(ram));
        }
        ram[pos.cursor] = 0;
        auto reject_change = [&](uint32_t at) {
            ram[at] ^= 1;
            assert(!menu.at_start(ram));
            ram[at] ^= 1;
        };
        for (unsigned n = 0; n < sizeof row + 4; ++n) reject_change(pos.row + n);
        for (unsigned n = 0; n < sizeof("VS START"); ++n) reject_change(pos.label + n);
        assert(menu.at_start(ram));
    }
}

int main() {
    test_layouts();
    using namespace AcVs;
    assert(!validIP("256.1.2.3") && !validIP("1.2..4") && !validIP("1.2.3"));
    assert(!validIP("012.1.1.1") && !validIP("1.2.3.4.") && !validIP("0.0.0.0"));
    assert(validIP("127.0.0.1") && validIP("192.168.1.255"));
    assert(portValue("65535") == 65535 && !portValue("65536") && !portValue("0"));
    show();
    accept();
    assert(!client && page == Form && focus == 2);
    accept();
    assert(request == Serve);
    request = None;
    page = Waiting;
    back();
    assert(page == Waiting && request == Stop);
    request = None;
    show();
    move(0,-1);
    accept();
    assert(request == Stop);
    request = None;
    show();
    StartGate gate;
    assert(gate.filter(0xbfff) == 0xbfff && !gate.take());
    gate.active = true;
    assert(gate.filter(0xbfff) == 0xffff && !gate.take());
    gate.filter(0xffff);
    assert(gate.filter(0xbfff) == 0xffff && gate.take());
    assert(gate.filter(0xbfff) == 0xffff && !gate.take());
    gate.filter(0xffff);
    assert(gate.filter(0xbfff) == 0xffff && gate.take());
    assert(gate.filter(0xdfff) == 0xdfff && !gate.take());
    assert(gate.filter(0x9fff) == 0xdfff && gate.take()); // suppress only Cross
    move(0,1);
    accept();
    assert(page == Address && client);
    accept();
    move(1,0);
    accept();
    move(-1,0);
    move(0,-1);
    move(0,-1);
    move(0,-1);
    accept();
    assert(draft == "127");
    finish();
    assert(page == Address && !message.empty());
    for (char c : std::string(".0.0.1")) type(c);
    finish();
    assert(page == Form && ip == "127.0.0.1" && focus == 2);
    move(0,-1);
    accept();
    assert(page == Port);
    accept(); // Clear
    finish();
    assert(page == Port && !message.empty());
    for (char c : std::string("19418")) type(c);
    finish();
    accept();
    assert(request == Dial && port == "19418");
}

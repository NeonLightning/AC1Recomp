// c++ -std=c++17 scripts/test_ac_vs.cpp -o /tmp/ac-vs && /tmp/ac-vs
#include "../psxrecomp/runtime/include/ac_vs.hpp"
#include <cassert>
int main() {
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

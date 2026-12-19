#pragma once
#include <string>
#include <cstdint>

extern "C" {
void sio1_local_address(char *buf, int size);
void sio1_net_cancel(void);
int sio1_net_start(const char *address, unsigned port, uint64_t now);
int sio1_net_step(uint64_t now);
int ac_vs_tick(bool confirmed, bool at_start, uint64_t now);
}

// Shared by the AC1 host and the PSX overlay. Menu state is protected by
// the provider lock. Network I/O and guest input run on the host thread.
namespace AcVs {
inline bool offered;
inline bool selected;

// Host thread only. Intercept the mapped PS1 Cross before either input
// sample reaches SIO. A held confirm must not pass through after Cancel.
struct StartGate {
    bool active = false, held = false, pending = false;
    uint16_t filter(uint16_t buttons) {
        constexpr uint16_t cross = 1u << 14;
        const bool down = !(buttons & cross);
        if (active && down && !held) pending = true;
        held = down;
        return active ? uint16_t(buttons | cross) : buttons;
    }
    bool take() {
        const bool result = pending;
        pending = false;
        return result;
    }
};
enum Page { Closed, Role, Form, Address, Port, Waiting, Connected };
inline Page page = Closed;
inline int focus, key, axis;
inline bool client, linked;
inline std::string ip, port = "9418", draft, message;
inline char lan[32] = {};
inline constexpr const char *keys[] = {
    "1","2","3","4","5","6","7","8","9",".","0","Delete","Clear","Back","OK"
};

inline void show() {
    page = linked ? Connected : Role;
    focus = 0;
    axis = 0;
    lan[0] = 0;
    message.clear();
}
inline bool validIP(const std::string& s) {
    int octets = 0, value = 0, digits = 0;
    for (char c : s) {
        if (c == '.') {
            if (!digits || ++octets > 3) return false;
            value = digits = 0;
        } else {
            if (c < '0' || c > '9' || (digits && !value) || ++digits > 3) return false;
            value = value * 10 + c - '0';
            if (value > 255) return false;
        }
    }
    return octets == 3 && digits && s != "0.0.0.0" && s != "255.255.255.255";
}
inline unsigned portValue(const std::string& s) {
    if (s.empty() || s.size() > 5) return 0;
    unsigned n = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return 0;
        n = n * 10 + c - '0';
    }
    return n <= 65535 ? n : 0;
}
inline void edit(Page field) {
    draft = field == Port ? port : ip;
    page = field;
    key = field == Port || !draft.empty() ? 12 : 0;
    message.clear();
}
inline void type(char c) {
    if (c == '\b') { if (!draft.empty()) draft.pop_back(); }
    else if (c == '.' && page == Address && draft.size() < 15) draft += c;
    else if (c >= '0' && c <= '9' && draft.size() < (page == Port ? 5u : 15u)) draft += c;
    message.clear();
}
inline void finish() {
    if (page == Port) {
        if (!portValue(draft)) { message = "Enter a port from 1 to 65535."; return; }
        port = std::to_string(portValue(draft));
    } else {
        if (!validIP(draft)) { message = "Enter an IPv4 address, e.g. 192.168.1.20"; return; }
        ip = draft;
    }
    page = Form;
    focus = 2;
    message.clear();
}
enum Action { None, Serve, Dial, Stop, Resume, Disconnect };
inline Action request;
inline void back() {
    message.clear();
    if (page == Waiting || page == Role) request = Stop;
    else if (page == Port || page == Address) {
        focus = page == Port ? 1 : 0;
        page = page == Address && ip.empty() ? Role : Form;
        if (page == Role) focus = 1;
    } else if (page == Form) { page = Role; focus = client; }
    else request = Resume;
}
inline void move(int dx, int dy) {
    if (page == Address || page == Port) {
        key = ((key / 3 + dy + 5) % 5) * 3 + (key % 3 + dx + 3) % 3;
    } else if (page == Role) focus = (focus + dx + dy + 3) % 3;
    else if (page == Connected) focus ^= 1;
    else if (page == Form) {
        int first = client ? 0 : 1;
        focus = first + (focus - first + dx + dy + (3-first)) % (3-first);
    }
}
inline void accept() {
    if (page == Waiting || (page == Role && focus == 2)) {
        request = Stop;
    } else if (page == Role) {
        client = focus != 0;
        if (client) edit(Address);
        else { page = Form; focus = 2; }
    } else if (page == Form) {
        if (focus == 0) edit(Address);
        else if (focus == 1) edit(Port);
        else request = client ? Dial : Serve;
    } else if (page == Address || page == Port) {
        if (key == 14) finish();
        else if (key == 13) back();
        else if (key == 12) { draft.clear(); message.clear(); }
        else type(key == 11 ? '\b' : keys[key][0]);
    } else if (page == Connected) request = focus ? Disconnect : Resume;
}
}

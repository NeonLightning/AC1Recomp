/* SIO1 (serial port, 0x1F801050..5F) register latches.
 * A serial driver programs MODE, CTRL and BAUD and reads them back. libsio's
 * _sio_control(0,3,0) returns 2073600 / SIO1_BAUD; with the register reading 0
 * the compiler's divide check raises BREAK 7 (WipEout, PC 0x80077228).
 * The controller port (SIO0) keeps its own registers. */
#include "../src/sio.c"
#include <stdio.h>
#include <stdlib.h>
uint32_t i_stat, i_mask, g_debug_current_func_addr, g_debug_last_store_pc;
int g_psx_render_pass_active;
uint64_t psx_get_cycle_count(void) { return 0; }
int psx_get_in_exception(void) { return 0; }
uint8_t psx_read_byte(uint32_t a) { (void)a;return 0; }
uint32_t psx_read_word(uint32_t a) { (void)a;return 0; }
void psx_write_word(uint32_t a,uint32_t v) { (void)a;(void)v; }
uint32_t memory_get_sr(void) { return 0; }
void psx_irq_raise(uint32_t bit,uint32_t detail) { (void)detail;i_stat|=1u<<bit; }
void debug_server_poll(void) {}
void debug_server_log_sio_write(uint32_t a,uint32_t v,uint8_t w) { (void)a;(void)v;(void)w; }
uint16_t debug_server_update_poll(int slot,uint16_t buttons,int analog) { (void)slot;(void)analog;return buttons; }
void event_ring_record_aux(uint16_t a,uint8_t b,uint32_t c) { (void)a;(void)b;(void)c; }
void starvation_ring_record(uint8_t a,uint8_t b,uint8_t c,uint16_t d,uint16_t e,int f,int g,int h,int i,int j,uint8_t k,uint32_t l,uint8_t m,uint8_t n,uint8_t o,uint8_t p,int q) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h;(void)i;(void)j;(void)k;(void)l;(void)m;(void)n;(void)o;(void)p;(void)q; }
void card_read_summary_record(uint8_t a,uint8_t b,uint16_t c,uint8_t d,uint8_t e,const uint8_t *f) { (void)a;(void)b;(void)c;(void)d;(void)e;(void)f; }
void card_data_writes_arm(uint8_t a,uint16_t b,uint8_t c,uint8_t d) { (void)a;(void)b;(void)c;(void)d; }
int memcard_is_present(int slot) { (void)slot;return 0; }
int memcard_read_sector(int slot,int sector,uint8_t *buf) { (void)slot;(void)sector;memset(buf,0,128);return 0; }
int memcard_write_sector(int slot,int sector,const uint8_t *buf) { (void)slot;(void)sector;(void)buf;return 0; }
void memcard_flush(int slot) { (void)slot; }
int memcard_last_flush_result(int slot) { (void)slot; return 0; }
static int failures;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); failures++; } }
#ifdef __linux__
static void test_link(int peer) {
    uint8_t p[2];
    const uint32_t data = 0x1F801050, status = data + 4, ctrl = data + 10;
    check(recv(peer, p, 2, MSG_DONTWAIT) == 2 && p[0] == LINK_LINES, "initial line state");
    sio_write(ctrl, 0x0b25);
    check(recv(peer, p, 2, MSG_DONTWAIT) == 2 && p[1] == 32, "RTS asserted");
    sio_write(data, 0x52);
    check(recv(peer, p, 2, MSG_DONTWAIT) < 0, "hold byte pending CTS");
    p[0] = LINK_LINES; p[1] = 0x22;
    send(peer, p, 2, 0);
    check((sio_read(status) & 0x185) == 0x185, "DSR, CTS and TX ready");
    check(recv(peer, p, 2, MSG_DONTWAIT) == 2 && p[0] == LINK_BYTE && p[1] == 0x52, "pending byte sent");
    p[0] = LINK_BYTE;
    for (int i = 1; i <= 8; ++i) {
        p[1] = i;
        send(peer, p, 2, 0);
        sio1_link_poll();
        check(!!(i_stat & 256) == (i == 8), "IRQ8 at eight bytes");
    }
    check(sio_read_width(data, 4) == 0x04030201, "word pops four bytes");
    check(sio_read_width(data, 2) == 0x0605 && sio_read_width(data, 1) == 6, "halfword previews");
    check(sio_read_width(data, 1) == 7 && sio_read_width(data, 1) == 8, "byte order");
    sio_write(ctrl, 0x0b35);
    check(!(sio_read(status) & 0x202), "IRQ acknowledged and FIFO empty");
    sio_write(ctrl, 0x0325);
    for (int i = 1; i <= 8; ++i) {
        p[1] = i;
        send(peer, p, 2, 0);
    }
    check(!(sio_read(status) & L_RX), "discovery RTS is not block readiness");
    sio_write(ctrl, 0x0345);
    sio_write(ctrl, 0x0b05);
    check(!(sio_read(status) & L_RX), "wait for RTS after FIFO reset");
    sio_write(ctrl, 0x0b25);
    check(sio_read(status) & L_IRQ, "early block raises IRQ once armed");
    check(sio_read_width(data, 4) == 0x04030201 &&
          sio_read_width(data, 4) == 0x08070605, "early block survives discovery reset");
    close(peer);
    check(!sio_read(status) && !sio1_link_active, "disconnected");
}

// Use an independent loopback peer, so a protocol change on both ends
// cannot accidentally pass a self-compatibility check. A zero selector
// exercises the original sio1_net_start entry point after other titles.
struct title { char selector; const char *hello; };
static const struct title titles[] = {
    {'1', "AC1/SIO1/1\n"}, {'P', "ACP/SIO1/1\n"}, {'M', "ACM/SIO1/1\n"},
    {0, "AC1/SIO1/1\n"}
};

static int start_title(const struct title *title, const char *address, unsigned port) {
    return title->selector ? sio1_net_start_game(address, port, 0, title->selector)
                           : sio1_net_start(address, port, 0);
}

// Split immediately before the discriminator, then append the first serial
// line frame to the final fragment. A bad peer must never attach. Clients
// report failure, while hosts keep the same listener for a fresh peer.
static int check_hello(int peer, const char *expected, const char *reply, int host) {
    char hello[11];
    int used = 0;
    for (int i = 0; i < 250 && used < 11; ++i) {
        if (sio1_net_step(i + 1) || sio1_link_active) return 0;
        int got = recv(peer, hello + used, sizeof hello - used, MSG_DONTWAIT);
        if (got > 0) used += got;
        else if (got == 0 || (errno != EAGAIN && errno != EINTR)) return 0;
        else usleep(1000);
    }
    if (used != 11 || memcmp(hello, expected, 11)) return 0;
    if (send(peer, reply, 2, MSG_NOSIGNAL) != 2 || sio1_net_step(300) || sio1_link_active)
        return 0;
    char rest[11];
    memcpy(rest, reply + 2, 9);
    rest[9] = LINK_LINES;
    rest[10] = 0x22;
    if (send(peer, rest, sizeof rest, MSG_NOSIGNAL) != sizeof rest) return 0;
    const int match = !strcmp(expected, reply);
    for (int i = 0; i < 500; ++i) {
        int state = sio1_net_step(i + 301);
        if (state == 1) {
            if (!match || !sio1_link_active) return 0;
            // TCP can still deliver the final two bytes separately.
            for (int j = 0; j < 100; ++j) {
                if ((sio_read(0x1F801054) & 0x180) == 0x180) return 1;
                usleep(1000);
            }
            return 0;
        }
        if (state < 0) return !host && !match && !sio1_link_active;
        if (sio1_link_active) return 0;
        if (host && !match) {
            char byte;
            int n = recv(peer, &byte, 1, MSG_DONTWAIT);
            if (!n || (n < 0 && errno == ECONNRESET)) return 1;
            if (n > 0) return 0;
        }
        usleep(1000);
    }
    return 0;
}

static void test_client(int server, unsigned port, const struct title *title, const char *reply) {
    struct pollfd watch = {server, POLLIN, 0};
    if (!start_title(title, "127.0.0.1", port) || poll(&watch, 1, 1000) != 1) {
        check(0, "client connects to loopback");
    } else {
        int peer = accept(server, NULL, NULL);
        check(peer >= 0 && check_hello(peer, title->hello, reply, 0),
              !strcmp(title->hello, reply) ? "client greeting and first frame" : "client rejects peer");
        if (peer >= 0) close(peer);
    }
    sio1_net_cancel();
    check(!sio1_link_active, "client disconnects");
}

static void test_server_peer(const struct sockaddr_in *addr, const struct title *title,
                             const char *reply) {
    int peer = socket(AF_INET, SOCK_STREAM, 0);
    check(peer >= 0 && !connect(peer, (const struct sockaddr *)addr, sizeof *addr)
          && check_hello(peer, title->hello, reply, 1),
          !strcmp(title->hello, reply) ? "server accepts retry and first frame" : "server rejects peer");
    if (peer >= 0) close(peer);
}

static void test_direct_link(void) {
    setenv("AC1_LINK_BIND", "127.0.0.1", 1);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int server = socket(AF_INET, SOCK_STREAM, 0);
    socklen_t len = sizeof addr;
    int on = 1; // Reuse this same loopback port for the native host tests.
    if (server < 0 || setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) ||
        bind(server, (struct sockaddr *)&addr, len) ||
        getsockname(server, (struct sockaddr *)&addr, &len) || listen(server, 1)) {
        check(0, "loopback test server");
        if (server >= 0) close(server);
        return;
    }
    unsigned port = ntohs(addr.sin_port);
    check(!sio1_net_start("999.0.0.1", port, 0), "invalid IPv4 refused");
    check(!sio1_net_start_game("127.0.0.1", port, 0, 'X'), "unsupported client title refused");
    check(!sio1_net_start_game(NULL, 0, 0, 'P') &&
          !sio1_net_start_game(NULL, 65536, 0, 'M'), "invalid port refused");
    char other_version[] = "AC1/SIO1/2\n";
    const char *bad[] = {
        "AC1/SIO1/1\n", "ACP/SIO1/1\n", "ACM/SIO1/1\n", "ACX/SIO1/1\n", other_version,
    };
    for (unsigned i = 0; i < sizeof titles / sizeof titles[0]; ++i) {
        const struct title *title = &titles[i];
        other_version[2] = title->hello[2];
        for (unsigned j = 0; j < sizeof bad / sizeof bad[0]; ++j)
            if (strcmp(title->hello, bad[j])) test_client(server, port, title, bad[j]);
        test_client(server, port, title, title->hello);
    }
    close(server);
    check(!sio1_net_start_game(NULL, port, 0, '\0'), "unsupported server title refused");
    check(sio1_net_start(NULL, port, 0) && !sio1_net_step(1), "listen");
    sio1_net_cancel();
    check(sio1_net_start(NULL, port, 0), "cancel releases port");
    sio1_net_cancel();
    for (unsigned i = 0; i < sizeof titles / sizeof titles[0]; ++i) {
        const struct title *title = &titles[i];
        other_version[2] = title->hello[2];
        check(start_title(title, NULL, port), "server listens");
        for (unsigned j = 0; j < sizeof bad / sizeof bad[0]; ++j)
            if (strcmp(title->hello, bad[j])) test_server_peer(&addr, title, bad[j]);
        test_server_peer(&addr, title, title->hello);
        sio1_net_cancel();
        check(!sio1_link_active, "server disconnects");
    }
}
#endif

int main(void) {
#ifdef __linux__
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, pair)) return 1;
    char fd[32];
    snprintf(fd, sizeof fd, "%d", pair[0]);
    setenv("PSX_SIO1_FD", fd, 1);
    sio_init();
    test_link(pair[1]);
    unsetenv("PSX_SIO1_FD");
    test_direct_link();
    i_stat = 0;
#endif
    sio_init();
    sio_write(0x1F80105E, 0x00D8);
    check(sio_read(0x1F80105E) == 0x00D8, "SIO1_BAUD reads back the written reload value");
    check(sio_read(0x1F80105E) != 0 && 2073600u / sio_read(0x1F80105E) == 9600u,
          "the libsio baud query divides by a non-zero reload value");
    sio_write(0x1F801058, 0x004E);
    check(sio_read(0x1F801058) == 0x004E, "SIO1_MODE reads back");
    sio_write(0x1F80105A, 0x0825);
    check(sio_read(0x1F80105A) == 0x0825, "SIO1_CTRL reads back");
    sio_write(0x1F80105A, 0x0825 | 0x0010 | 0x0040);
    check(sio_read(0x1F80105A) == 0x0825, "SIO1_CTRL ACK and RESET are strobes, not stored");
    check(sio_read(0x1F80104E) == 0 && sio_read(0x1F801048) == 0 && sio_read(0x1F80104A) == 0,
          "SIO1 writes leave the controller port registers alone");
    sio_write(0x1F80104E, 0x0088);
    check(sio_read(0x1F80104E) == 0x0088 && sio_read(0x1F80105E) == 0x00D8,
          "the two ports keep separate BAUD registers");
    sio_write(0x1F80104A, 0x0040);
    check(sio_read(0x1F80105E) == 0x00D8, "a controller port reset leaves SIO1_BAUD alone");
    /* The real snapshot codec and register digest must retain both ports. */
    uint32_t size = sio_snapshot_bytes(), ends[5];
    uint8_t *saved = (uint8_t *)malloc(size);
    check(saved != NULL, "snapshot allocation");
    if (!saved) return 1;
    sio_snapshot_write(saved);
    sio_snapshot_section_ends(ends);
    check(ends[0] == 16u && ends[4] == size, "register section includes the SIO1 latches");
    check(sio_snapshot_validate(saved, size), "current snapshot validates");
    check(!sio_snapshot_validate(saved, size - 1u), "truncated snapshot is rejected");
    sio_write(0x1F801058, 0x1234);
    sio_write(0x1F80105A, 0x0001);
    sio_write(0x1F80105E, 0xABCD);
    check(sio_snapshot_read(saved, size), "current snapshot restores");
    free(saved);
    check(sio_read(0x1F801058) == 0x004E, "snapshot restores SIO1_MODE");
    check(sio_read(0x1F80105A) == 0x0825, "snapshot restores SIO1_CTRL without strobe bits");
    check(sio_read(0x1F80105E) == 0x00D8, "snapshot restores SIO1_BAUD");
    sio_init();
    check(sio_read(0x1F80105E) == 0 && sio_read(0x1F801058) == 0 && sio_read(0x1F80105A) == 0,
          "sio_init clears the SIO1 latches");
    printf("%d failures\n", failures);
    return failures ? 1 : 0;
}

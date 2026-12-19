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

// Exercise the direct in-game client with a loopback peer. The second
// fragment of the hello shares a TCP write with the first serial frame.
static void test_direct_link(void) {
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int server = socket(AF_INET, SOCK_STREAM, 0);
    socklen_t len = sizeof addr;
    if (server < 0 || bind(server, (struct sockaddr *)&addr, len) ||
        getsockname(server, (struct sockaddr *)&addr, &len) || listen(server, 1)) {
        check(0, "loopback test server");
        return;
    }
    unsigned port = ntohs(addr.sin_port);
    check(!sio1_net_start("999.0.0.1", port, 0), "invalid IPv4 refused");
    if (!sio1_net_start("127.0.0.1", port, 0)) {
        check(0, "connect loopback");
        close(server);
        return;
    }
    int peer = accept(server, NULL, NULL);
    close(server);
    check(sio1_net_step(1) == 0, "waiting for hello");
    char hello[11];
    check(recv(peer, hello, sizeof hello, MSG_DONTWAIT) == 11 &&
          !memcmp(hello, "AC1/SIO1/1\n", 11), "compatible greeting");
    send(peer, "AC1/", 4, MSG_NOSIGNAL);
    check(sio1_net_step(2) == 0 && !sio1_link_active, "incomplete greeting");
    send(peer, "SIO1/1\n\001\042", 9, MSG_NOSIGNAL);
    int state = 0;
    for (int i = 0; i < 100 && !state; ++i) {
        usleep(1000);
        state = sio1_net_step(i+3);
    }
    check(state == 1 && sio1_link_active, "direct attachment");
    check((sio_read(0x1F801054) & 0x180) == 0x180, "retain following line frame");
    sio1_net_cancel();
    close(peer);
    check(!sio1_link_active, "disconnect");
    setenv("AC1_LINK_BIND", "127.0.0.1", 1);
    check(sio1_net_start(NULL, port, 0) && !sio1_net_step(1), "listen");
    sio1_net_cancel();
    check(sio1_net_start(NULL, port, 0), "cancel releases port");
    sio1_net_cancel();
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

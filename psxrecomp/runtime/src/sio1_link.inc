/* Local SIO1 cable. Included by sio.c so the standalone SIO tests use the
 * same register implementation. The socket is owned by the emulation thread.
 * Linux uses SOCK_SEQPACKET. Windows frames the same pairs over loopback. */
int sio1_link_active;
#if defined(__linux__) || defined(_WIN32)
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>
#endif

enum { LINK_LINES = 1, LINK_BYTE = 2 };
enum { LINK_RX_READY = 0x800 | 0x20 | 0x04, LINK_FIFO_EIGHT = 3 << 8 };
enum { L_TX = 1, L_RX = 2, L_IDLE = 4, L_OE = 16, L_DSR = 128,
       L_CTS = 256, L_IRQ = 512 };
static struct {
#ifdef _WIN32
    SOCKET fd;
    uint8_t rx[256], tx_tail;
    int first, end, partial_tx;
#else
    int fd;
#endif
    int trace;
    uint16_t flags;
    uint8_t held_byte, held;
    uint8_t fifo[8], count, tx, pending, lines_dirty;
} cable;

static void link_disconnect(void) {
    if (!sio1_link_active) return;
#ifdef _WIN32
    closesocket(cable.fd);
    WSACleanup();
#else
    close(cable.fd);
#endif
    sio1_link_active = 0;
    memset(&cable, 0, sizeof(cable));
}

static int link_attach(void) {
#ifdef _WIN32
    const char *port = getenv("PSX_SIO1_PORT");
    const char *token = getenv("PSX_SIO1_TOKEN");
    if (!port || !*port || !token || strlen(token) != 32) return 0;
    char *end;
    long number = strtol(port, &end, 10);
    if (*end || number < 1 || number > 65535) return 0;
    WSADATA ws;
    if (WSAStartup(MAKEWORD(2,2), &ws)) return 0;
    SOCKET fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in dst = {0};
    dst.sin_family = AF_INET;
    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    dst.sin_port = htons((u_short)number);
    BOOL on = TRUE;
    u_long nonblocking = 1;
    if (fd == INVALID_SOCKET ||
        connect(fd, (struct sockaddr*)&dst, sizeof dst) ||
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof on) ||
        send(fd, token, 32, 0) != 32 ||
        ioctlsocket(fd, FIONBIO, &nonblocking)) {
        if (fd != INVALID_SOCKET) closesocket(fd);
        WSACleanup();
        return 0;
    }
    cable.fd = fd;
#else
    const char *env = getenv("PSX_SIO1_FD");
    if (!env || !*env) return 0;
    char *end;
    long fd = strtol(env, &end, 10);
    int type;
    socklen_t len = sizeof type;
    struct sockaddr_storage peer;
    socklen_t plen = sizeof peer;
    if (*end || fd < 3 || fd > INT_MAX ||
        getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) ||
        type != SOCK_SEQPACKET || getpeername(fd, (struct sockaddr *)&peer, &plen) ||
        peer.ss_family != AF_UNIX || fcntl(fd, F_SETFD, FD_CLOEXEC)) return 0;
    cable.fd = (int)fd;
#endif
    return 1;
}

#ifdef _WIN32
// A short write commits the first byte. Flush its second byte before
// accepting another packet, even when the guest has changed control lines.
static int link_flush(void) {
    if (!cable.partial_tx) return 1;
    int n = send(cable.fd, (const char*)&cable.tx_tail, 1, 0);
    if (n == 1) { cable.partial_tx = 0; return 1; }
    if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK) link_disconnect();
    return 0;
}
#endif

static int link_send(uint8_t kind, uint8_t byte) {
    uint8_t packet[2] = {kind, byte};
#ifdef _WIN32
    if (!link_flush()) return 0;
    int n = send(cable.fd, (const char*)packet, 2, 0);
    if (n == 1) { cable.partial_tx = 1; cable.tx_tail = byte; }
    if (n > 0) {
#else
    if (send(cable.fd, packet, sizeof packet, MSG_DONTWAIT | MSG_NOSIGNAL) == 2) {
#endif
        if (cable.trace) fprintf(stderr, "[SIO1] %s %02x\n",
                                kind == LINK_BYTE ? "tx" : "lines", byte);
        return 1;
    }
#ifdef _WIN32
    if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK) link_disconnect();
#else
    if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) link_disconnect();
#endif
    return 0;
}

static void link_irq(void) {
    unsigned threshold = 1u << ((sio1_ctrl >> 8) & 3);
    if (!(cable.flags & L_IRQ) &&
        (((sio1_ctrl & 0x800) && cable.count >= threshold) ||
         ((sio1_ctrl & 0x1000) && (cable.flags & L_DSR)) ||
         ((sio1_ctrl & 0x401) == 0x401 && (cable.flags & L_CTS) && !cable.pending))) {
        cable.flags |= L_IRQ;
        psx_irq_raise(8, 0);
        if (cable.trace) fprintf(stderr, "[SIO1] IRQ ctrl %04x count %u\n", sio1_ctrl, cable.count);
    }
}

void sio1_link_poll(void) {
    if (!sio1_link_active) return;
#ifdef _WIN32
    if (!link_flush()) return;
#endif
    if (cable.lines_dirty && link_send(LINK_LINES, sio1_ctrl & 0x22))
        cable.lines_dirty = 0;
    if (!sio1_link_active) return;
    /* Bound work per poll even if the other console is running faster. */
    for (int i = 0; i < 8; ++i) {
        uint8_t p[2];
        /* AC1 pulses RTS three times for discovery before resetting the FIFO.
         * A faster peer can already be sending its first block. Keep its
         * first byte outside the FIFO until RX IRQ and RTS are both armed.
         * Leave the rest queued so later line transitions stay ordered. */
        if (cable.held) {
            if ((sio1_ctrl & LINK_RX_READY) != LINK_RX_READY) break;
            p[0] = LINK_BYTE;
            p[1] = cable.held_byte;
            cable.held = 0;
        } else {
#ifdef _WIN32
            if (cable.end - cable.first < 2) {
                if (cable.first) {
                    cable.end -= cable.first;
                    if (cable.end) cable.rx[0] = cable.rx[cable.first];
                    cable.first = 0;
                }
                int n = recv(cable.fd, (char*)cable.rx + cable.end, sizeof cable.rx - cable.end, 0);
                if (n < 0 && WSAGetLastError() == WSAEWOULDBLOCK) break;
                if (n <= 0) { link_disconnect(); return; }
                cable.end += n;
                if (cable.end < 2) break;
            }
            p[0] = cable.rx[cable.first++];
            p[1] = cable.rx[cable.first++];
#else
            ssize_t n = recv(cable.fd, p, sizeof p, MSG_DONTWAIT);
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) break;
            if (n != 2) { link_disconnect(); return; }
#endif
        }
        if (p[0] == LINK_LINES) {
            if (cable.trace) fprintf(stderr, "[SIO1] peer lines %02x\n", p[1]);
            cable.flags &= ~(L_CTS | L_DSR);
            if (p[1] & 2) cable.flags |= L_DSR;
            if (p[1] & 32) cable.flags |= L_CTS;
        } else if (p[0] == LINK_BYTE && (sio1_ctrl & 4)) {
            if ((sio1_ctrl & LINK_FIFO_EIGHT) == LINK_FIFO_EIGHT &&
                (sio1_ctrl & LINK_RX_READY) != LINK_RX_READY) {
                if (cable.trace) fprintf(stderr, "[SIO1] deferred block ctrl %04x\n", sio1_ctrl);
                cable.held_byte = p[1];
                cable.held = 1;
                break;
            }
            if (cable.trace) fprintf(stderr, "[SIO1] rx %02x\n", p[1]);
            if (cable.count == 8) {
                cable.flags |= L_OE;
                cable.fifo[7] = p[1];
            } else cable.fifo[cable.count++] = p[1];
        }
    }
    if (cable.pending && !cable.lines_dirty && (sio1_ctrl & 1) &&
        (cable.flags & L_CTS) && link_send(LINK_BYTE, cable.tx))
        cable.pending = 0;
    link_irq();
}

static void link_init(void) {
    static int opened;
    if (!opened) {
        opened = 1;
        if (!link_attach()) return;
        cable.trace = getenv("PSX_SIO1_TRACE") != NULL;
        sio1_link_active = 1;
        fprintf(stderr, "[SIO1] local cable attached\n");
    }
    if (sio1_link_active) {
        cable.flags = cable.count = cable.pending = cable.held = 0;
        cable.lines_dirty = 1;
        sio1_link_poll();
    }
}

static void link_control(uint16_t old, uint16_t value) {
    if (!sio1_link_active) return;
    if (cable.trace && old != sio1_ctrl)
        fprintf(stderr, "[SIO1] control %04x mode %04x baud %04x\n", sio1_ctrl, sio1_mode, sio1_baud);
    if (value & 0x50) cable.flags &= ~(L_IRQ | L_OE);
    if (value & 0x40) cable.pending = 0;
    if ((value & 0x40) || !(value & 4)) cable.count = 0;
    if ((old ^ sio1_ctrl) & 0x22) cable.lines_dirty = 1;
    sio1_link_poll();
}

static void link_write(uint8_t byte) {
    if (!sio1_link_active) return;
    cable.pending = 1;
    cable.tx = byte;
    sio1_link_poll();
}

static uint32_t link_status(void) {
    sio1_link_poll();
    unsigned ready = (cable.flags & L_CTS) && !cable.pending;
    return cable.flags | (cable.count ? L_RX : 0) | (ready ? L_TX : 0) |
           (ready && (sio1_ctrl & 1) ? L_IDLE : 0);
}

static uint32_t link_read(unsigned width) {
    sio1_link_poll();
    uint32_t result = 0;
    for (unsigned i = 0; i < width && i < cable.count; ++i)
        result |= (uint32_t)cable.fifo[i] << (8 * i);
    if (cable.trace) fprintf(stderr, "[SIO1] read%u %08x count %u\n", width, result, cable.count);
    unsigned consume = width == 4 ? 4 : 1;
    if (consume > cable.count) consume = cable.count;
    cable.count -= consume;
    memmove(cable.fifo, cable.fifo + consume, cable.count);
    return result;
}
#else
void sio1_link_poll(void) {}
static void link_init(void) {}
static void link_control(uint16_t old, uint16_t value) { (void)old; (void)value; }
static void link_write(uint8_t byte) { (void)byte; }
static uint32_t link_status(void) { return 0; }
static uint32_t link_read(unsigned width) { (void)width; return 0; }
#endif

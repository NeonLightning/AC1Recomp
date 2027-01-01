/* Local and direct TCP SIO1 cable. Included by sio.c so the standalone SIO tests use the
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
#else
    int fd;
#endif
    uint8_t rx[256], tx_tail;
    int first, end, partial_tx;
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
        peer.ss_family != AF_UNIX || fcntl(fd, F_SETFD, FD_CLOEXEC) ||
        fcntl(fd, F_SETFL, O_NONBLOCK)) return 0;
    cable.fd = (int)fd;
#endif
    return 1;
}

// Direct Link VS connections use the launcher's wire format. Setup runs in
// the host event loop, including while paused. Only hand off a complete hello.
#ifdef _WIN32
#include <ws2tcpip.h>
typedef SOCKET LinkSocket;
#define LINK_INVALID INVALID_SOCKET
#define link_close closesocket
#define LINK_SEND_FLAGS 0
static int link_busy(void) { return WSAGetLastError() == WSAEWOULDBLOCK; }
static int link_nonblock(LinkSocket fd) {
    u_long on = 1;
    return !ioctlsocket(fd, FIONBIO, &on);
}
#else
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <poll.h>
typedef int LinkSocket;
#define LINK_INVALID (-1)
#define link_close close
#define LINK_SEND_FLAGS MSG_NOSIGNAL
static int link_busy(void) {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == EINPROGRESS;
}
static int link_nonblock(LinkSocket fd) {
    return !fcntl(fd, F_SETFD, FD_CLOEXEC) && !fcntl(fd, F_SETFL, O_NONBLOCK);
}
#endif
static LinkSocket listener = LINK_INVALID, pending_peer = LINK_INVALID;
static int dialing, sent, received, direct;
static uint64_t expires;

static void drop_peer(void) {
    if (pending_peer != LINK_INVALID) link_close(pending_peer);
    pending_peer = LINK_INVALID;
    dialing = sent = received = 0;
}

static void stop_listening(void) {
    if (listener != LINK_INVALID) link_close(listener);
    listener = LINK_INVALID;
}

static int net_started;
void sio1_net_cancel(void) {
    drop_peer();
    stop_listening();
    if (direct) link_disconnect();
    direct = 0;
#ifdef _WIN32
    if (net_started) WSACleanup();
#endif
    net_started = 0;
}

static int link_startup(void) {
#ifdef _WIN32
    WSADATA ws;
    if (WSAStartup(MAKEWORD(2,2), &ws)) return 0;
#endif
    return 1;
}

void sio1_local_address(char *buf, int size) {
    const char *bound = getenv("AC1_LINK_BIND");
    if (bound && *bound && strcmp(bound, "0.0.0.0")) {
        snprintf(buf, size, "%s", bound);
        return;
    }
    snprintf(buf, size, "Unavailable");
    if (!link_startup()) return;
    LinkSocket fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd != LINK_INVALID) {
        struct sockaddr_in route = {0};
        route.sin_family = AF_INET;
        route.sin_port = htons(9);
        route.sin_addr.s_addr = htonl(0xc0000201u);
        socklen_t len = sizeof route;
        if (!connect(fd, (struct sockaddr*)&route, len) &&
            !getsockname(fd, (struct sockaddr*)&route, &len))
            inet_ntop(AF_INET, &route.sin_addr, buf, size);
        link_close(fd);
    }
#ifdef _WIN32
    WSACleanup();
#endif
}

// The launcher bridge uses the same 11-byte greeting. AC1 keeps its original
// wire ID across both revisions. Reject a different game before attaching.
static char link_hello[] = "AC1/SIO1/1\n";
int sio1_net_start_game(const char *address, unsigned port, uint64_t now, char game) {
    if (game != '1' && game != 'P' && game != 'M') return 0;
    if (sio1_link_active || !port || port > 65535) return 0;
    sio1_net_cancel();
    link_hello[2] = game;
    if (!link_startup()) return 0;
    net_started = 1;
    struct sockaddr_in dst = {0};
    dst.sin_family = AF_INET;
    dst.sin_port = htons((uint16_t)port);
    const char *ip = address ? address : getenv("AC1_LINK_BIND");
    if (ip && inet_pton(AF_INET, ip, &dst.sin_addr) != 1) goto fail;
    LinkSocket fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd == LINK_INVALID) goto fail;
    pending_peer = fd;
    if (!link_nonblock(fd)) goto fail;
    if (!address) {
        int on = 1;
#ifdef _WIN32
        int opt = SO_EXCLUSIVEADDRUSE;
#else
        int opt = SO_REUSEADDR;
#endif
        if (setsockopt(fd, SOL_SOCKET, opt, (const char*)&on, sizeof on) ||
            bind(fd, (struct sockaddr*)&dst, sizeof dst) || listen(fd, 1)) goto fail;
        listener = fd;
        pending_peer = LINK_INVALID;
    } else {
        dialing = connect(fd, (struct sockaddr*)&dst, sizeof dst) != 0;
        if (dialing && !link_busy()) goto fail;
        expires = now + 8000;
    }
    return 1;
fail:
    sio1_net_cancel();
    return 0;
}

int sio1_net_start(const char *address, unsigned port, uint64_t now) {
    return sio1_net_start_game(address, port, now, '1');
}

int sio1_net_step(uint64_t now) {
    const int length = sizeof link_hello - 1;
    if (!net_started) return -1;
    if (pending_peer == LINK_INVALID) {
        if (listener == LINK_INVALID) return -1;
        pending_peer = accept(listener, NULL, NULL);
        if (pending_peer == LINK_INVALID) {
            if (link_busy()) return 0;
            sio1_net_cancel();
            return -1;
        }
        if (!link_nonblock(pending_peer)) goto fail;
        expires = now + 5000;
    }
    LinkSocket fd = pending_peer;
    if (now >= expires) goto fail;
    if (dialing) {
#ifdef _WIN32
        WSAPOLLFD watch = {fd, POLLWRNORM, 0};
        int ready = WSAPoll(&watch, 1, 0);
#else
        struct pollfd watch = {fd, POLLOUT, 0};
        int ready = poll(&watch, 1, 0);
#endif
        if (!ready) return 0;
        int error = 0;
        socklen_t len = sizeof error;
        if (ready < 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, (char*)&error, &len) || error) goto fail;
        dialing = 0;
    }
    if (!sent) {
        int on = 1;
        if (setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof on)) goto fail;
    }
    if (sent < length) {
        int n = send(fd, link_hello + sent, length - sent, LINK_SEND_FLAGS);
        if (n < 0 && link_busy()) return 0;
        if (n <= 0) goto fail;
        sent += n;
        if (sent < length) return 0;
    }
    char data[sizeof link_hello];
    int n = recv(fd, data, length - received, 0);
    if (n < 0 && link_busy()) return 0;
    if (n <= 0 || memcmp(data, link_hello + received, n)) goto fail;
    received += n;
    if (received < length) return 0;
    stop_listening();
    pending_peer = LINK_INVALID;
    net_started = 0; // The cable now owns the socket and Winsock reference.
    cable.fd = fd;
    cable.lines_dirty = 1;
    cable.trace = getenv("PSX_SIO1_TRACE") != NULL;
    direct = sio1_link_active = 1;
    return 1;
fail:
    drop_peer();
    if (listener != LINK_INVALID) return 0;
    sio1_net_cancel();
    return -1;
}

// A short write commits the first byte. Flush its second byte before
// accepting another packet, even when the guest has changed control lines.
static int link_flush(void) {
    if (!cable.partial_tx) return 1;
    int n = send(cable.fd, (const char*)&cable.tx_tail, 1, LINK_SEND_FLAGS);
    if (n == 1) { cable.partial_tx = 0; return 1; }
    if (n == 0 || !link_busy()) link_disconnect();
    return 0;
}

static int link_send(uint8_t kind, uint8_t byte) {
    uint8_t packet[2] = {kind, byte};
    if (!link_flush()) return 0;
    int n = send(cable.fd, (const char*)packet, 2, LINK_SEND_FLAGS);
    if (n == 1) { cable.partial_tx = 1; cable.tx_tail = byte; }
    if (n > 0) {
        if (cable.trace) fprintf(stderr, "[SIO1] %s %02x\n",
                                kind == LINK_BYTE ? "tx" : "lines", byte);
        return 1;
    }
    if (n == 0 || !link_busy()) link_disconnect();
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
    if (!link_flush()) return;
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
            if (cable.end - cable.first < 2) {
                if (cable.first) {
                    cable.end -= cable.first;
                    if (cable.end) cable.rx[0] = cable.rx[cable.first];
                    cable.first = 0;
                }
                int n = recv(cable.fd, (char*)cable.rx + cable.end, sizeof cable.rx - cable.end, 0);
                if (n < 0 && link_busy()) break;
                if (n <= 0) { link_disconnect(); return; }
                cable.end += n;
                if (cable.end < 2) break;
            }
            p[0] = cable.rx[cable.first++];
            p[1] = cable.rx[cable.first++];
        }
        if ((p[0] != LINK_LINES && p[0] != LINK_BYTE) ||
            (p[0] == LINK_LINES && (p[1] & ~0x22))) { link_disconnect(); return; }
        if (direct && p[0] == LINK_BYTE && !(sio1_ctrl & 32)) {
            cable.held_byte = p[1];
            cable.held = 1;
            break;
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
void sio1_local_address(char *buf, int size) { if (size) *buf = 0; }
void sio1_net_cancel(void) {}
int sio1_net_start(const char *ip, unsigned port, uint64_t now) { return 0; }
int sio1_net_start_game(const char *ip, unsigned port, uint64_t now, char game) { return 0; }
int sio1_net_step(uint64_t now) { return -1; }
void sio1_link_poll(void) {}
static void link_init(void) {}
static void link_control(uint16_t old, uint16_t value) { (void)old; (void)value; }
static void link_write(uint8_t byte) { (void)byte; }
static uint32_t link_status(void) { return 0; }
static uint32_t link_read(unsigned width) { (void)width; return 0; }
#endif

#include "net/net_socket.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace cd {

namespace {

#ifdef _WIN32
bool ensure_wsa() {
    static bool s_init = false;
    if (!s_init) {
        WSADATA wd{};
        if (WSAStartup(MAKEWORD(2, 2), &wd) == 0) s_init = true;
    }
    return s_init;
}
#endif

constexpr u32 kStunMagicCookie = 0x2112A442u;

inline u16 rd_be16(const u8* p) { return static_cast<u16>((static_cast<u16>(p[0]) << 8u) | p[1]); }
inline u32 rd_be32(const u8* p) {
    return (static_cast<u32>(p[0]) << 24u) | (static_cast<u32>(p[1]) << 16u) |
           (static_cast<u32>(p[2]) << 8u) | static_cast<u32>(p[3]);
}
inline void wr_be16(u8* p, u16 v) { p[0] = static_cast<u8>(v >> 8u); p[1] = static_cast<u8>(v & 0xFFu); }
inline void wr_be32(u8* p, u32 v) {
    p[0] = static_cast<u8>((v >> 24u) & 0xFFu);
    p[1] = static_cast<u8>((v >> 16u) & 0xFFu);
    p[2] = static_cast<u8>((v >> 8u) & 0xFFu);
    p[3] = static_cast<u8>(v & 0xFFu);
}

}  // namespace

void format_net_addr(const NetAddr& a, char* out, std::size_t out_sz) {
    if (!out || out_sz == 0) return;
    u32 b0 = (a.ipv4 >> 24u) & 0xFFu;
    u32 b1 = (a.ipv4 >> 16u) & 0xFFu;
    u32 b2 = (a.ipv4 >> 8u) & 0xFFu;
    u32 b3 = a.ipv4 & 0xFFu;
    if (a.port != 0) {
        std::snprintf(out, out_sz, "%u.%u.%u.%u:%u", b0, b1, b2, b3, static_cast<unsigned>(a.port));
    } else {
        std::snprintf(out, out_sz, "%u.%u.%u.%u", b0, b1, b2, b3);
    }
}

bool parse_net_addr(const char* text, u16 default_port, NetAddr& out) {
    if (!text || !text[0]) return false;
#ifdef _WIN32
    ensure_wsa();
#endif
    char host[128] = {};
    u16 port = default_port;

    const char* colon = std::strchr(text, ':');
    if (colon) {
        std::size_t hlen = static_cast<std::size_t>(colon - text);
        if (hlen == 0 || hlen >= sizeof(host)) return false;
        std::memcpy(host, text, hlen);
        host[hlen] = '\0';
        unsigned long p = std::strtoul(colon + 1, nullptr, 10);
        if (p == 0 || p > 65535UL) return false;
        port = static_cast<u16>(p);
    } else {
        std::strncpy(host, text, sizeof(host) - 1);
        host[sizeof(host) - 1] = '\0';
    }

    // Fast path: dotted IPv4 literal (works completely offline without DNS!)
    unsigned a = 0, b = 0, c = 0, d = 0;
    char extra = 0;
    if (std::sscanf(host, "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) == 4 &&
        a <= 255u && b <= 255u && c <= 255u && d <= 255u) {
        out.ipv4 = (a << 24u) | (b << 16u) | (c << 8u) | d;
        out.port = port;
        return out.valid();
    }

    // DNS fallback for hostnames (e.g. stun.l.google.com or friends' DDNS hostnames!)
    struct addrinfo hints{};
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    struct addrinfo* res = nullptr;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0 || !res) return false;
    const auto* sin = reinterpret_cast<const struct sockaddr_in*>(res->ai_addr);
    out.ipv4 = ntohl(sin->sin_addr.s_addr);
    out.port = port;
    freeaddrinfo(res);
    return out.valid();
}

bool UdpSocket::open(u16 bind_port, bool enable_broadcast) {
    close();
#ifdef _WIN32
    if (!ensure_wsa()) return false;
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    BOOL reuse = TRUE;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    if (enable_broadcast) {
        BOOL bc = TRUE;
        setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bc), sizeof(bc));
    }
    struct sockaddr_in sa{};
    sa.sin_family      = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port        = htons(bind_port);
    if (::bind(s, reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa)) == SOCKET_ERROR) {
        ::closesocket(s);
        return false;
    }
    int slen = sizeof(sa);
    if (::getsockname(s, reinterpret_cast<struct sockaddr*>(&sa), &slen) == 0) {
        bound_port = ntohs(sa.sin_port);
    }
    handle    = static_cast<i64>(s);
    open_flag = true;
    return true;
#else
    int s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) return false;
    int flags = fcntl(s, F_GETFL, 0);
    if (flags >= 0) fcntl(s, F_SETFL, flags | O_NONBLOCK);
    int reuse = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    if (enable_broadcast) {
        int bc = 1;
        setsockopt(s, SOL_SOCKET, SO_BROADCAST, &bc, sizeof(bc));
    }
    struct sockaddr_in sa{};
    sa.sin_family      = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port        = htons(bind_port);
    if (::bind(s, reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa)) < 0) {
        ::close(s);
        return false;
    }
    socklen_t slen = sizeof(sa);
    if (::getsockname(s, reinterpret_cast<struct sockaddr*>(&sa), &slen) == 0) {
        bound_port = ntohs(sa.sin_port);
    }
    handle    = static_cast<i64>(s);
    open_flag = true;
    return true;
#endif
}

void UdpSocket::close() {
    if (!open_flag) return;
#ifdef _WIN32
    ::closesocket(static_cast<SOCKET>(handle));
#else
    ::close(static_cast<int>(handle));
#endif
    handle     = -1;
    bound_port = 0;
    open_flag  = false;
}

i32 UdpSocket::send_to(const NetAddr& dst, const void* data, std::size_t len) {
    if (!open_flag || !dst.valid() || !data || len == 0) return -1;
    struct sockaddr_in sa{};
    sa.sin_family      = AF_INET;
    sa.sin_addr.s_addr = htonl(dst.ipv4);
    sa.sin_port        = htons(dst.port);
#ifdef _WIN32
    int sent = ::sendto(static_cast<SOCKET>(handle), reinterpret_cast<const char*>(data),
                        static_cast<int>(len), 0, reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa));
    return (sent == SOCKET_ERROR) ? -1 : static_cast<i32>(sent);
#else
    ssize_t sent = ::sendto(static_cast<int>(handle), data, len, 0,
                            reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa));
    return (sent < 0) ? -1 : static_cast<i32>(sent);
#endif
}

i32 UdpSocket::recv_from(NetAddr& out_src, void* buf, std::size_t cap) {
    if (!open_flag || !buf || cap == 0) return 0;
    struct sockaddr_in sa{};
#ifdef _WIN32
    int slen = sizeof(sa);
    int r = ::recvfrom(static_cast<SOCKET>(handle), reinterpret_cast<char*>(buf),
                       static_cast<int>(cap), 0, reinterpret_cast<struct sockaddr*>(&sa), &slen);
    if (r <= 0) return 0;
#else
    socklen_t slen = sizeof(sa);
    ssize_t r = ::recvfrom(static_cast<int>(handle), buf, cap, 0,
                           reinterpret_cast<struct sockaddr*>(&sa), &slen);
    if (r <= 0) return 0;
#endif
    out_src.ipv4 = ntohl(sa.sin_addr.s_addr);
    out_src.port = ntohs(sa.sin_port);
    return static_cast<i32>(r);
}

bool UdpSocket::send_stun_probe(const char* stun_host, u16 stun_port) {
    if (!open_flag) return false;
    NetAddr srv{};
    if (!parse_net_addr(stun_host, stun_port, srv)) return false;

    // 20-byte RFC-5389 STUN Binding Request (Type=0x0001, Length=0, Magic=0x2112A442, TxID="CDiXMAS2026!")
    u8 pkt[20] = {};
    wr_be16(pkt + 0, 0x0001u);
    wr_be16(pkt + 2, 0x0000u);
    wr_be32(pkt + 4, kStunMagicCookie);
    const char tx[12] = {'C','D','i','X','M','A','S','2','0','2','6','!'};
    std::memcpy(pkt + 8, tx, 12);
    return send_to(srv, pkt, sizeof(pkt)) == static_cast<i32>(sizeof(pkt));
}

bool UdpSocket::try_parse_stun_response(const u8* data, std::size_t len, NetAddr& out_public) {
    if (!data || len < 20) return false;
    if (rd_be16(data + 0) != 0x0101u) return false;       // STUN Binding Success Response
    if (rd_be32(data + 4) != kStunMagicCookie) return false;
    u16 msg_len = rd_be16(data + 2);
    std::size_t end = min_val(len, static_cast<std::size_t>(20u + msg_len));
    std::size_t pos = 20;
    while (pos + 4 <= end) {
        u16 atype = rd_be16(data + pos);
        u16 alen  = rd_be16(data + pos + 2);
        pos += 4;
        if (pos + alen > end) break;
        if ((atype == 0x0020u || atype == 0x8020u) && alen >= 8 && data[pos + 1] == 0x01u) {
            // XOR-MAPPED-ADDRESS (IPv4)
            u16 xport = rd_be16(data + pos + 2) ^ static_cast<u16>(kStunMagicCookie >> 16u);
            u32 xip   = rd_be32(data + pos + 4) ^ kStunMagicCookie;
            out_public = {xip, xport};
            return out_public.valid();
        }
        if (atype == 0x0001u && alen >= 8 && data[pos + 1] == 0x01u) {
            // MAPPED-ADDRESS (IPv4 fallback)
            out_public = {rd_be32(data + pos + 4), rd_be16(data + pos + 2)};
            return out_public.valid();
        }
        pos += static_cast<std::size_t>((alen + 3u) & ~3u);  // 4-byte padded
    }
    return false;
}

void VirtualNetBus::send(const NetAddr& src, const NetAddr& dst, const u8* data, std::size_t len, f64 now_sec) {
    total_bytes_sent += len + 28u;  // Include 28-byte IPv4+UDP header overhead in honest bandwidth checks!
    // Deterministic splitmix64 PRNG for packet loss & jitter
    rng_state += 0x9E3779B97F4A7C15ULL;
    u64 z = rng_state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z = z ^ (z >> 31);
    f32 r01 = static_cast<f32>(z & 0xFFFFFFu) / 16777216.0f;
    if (r01 < impair.loss_rate) return;

    f32 j01 = static_cast<f32>((z >> 24u) & 0xFFFFu) / 65535.0f;
    f64 delay = max_val(0.0, impair.latency_sec + (j01 * 2.0 - 1.0) * impair.jitter_sec);
    LoopbackPacket lp{};
    lp.src          = src;
    lp.dst          = dst;
    lp.deliver_time = now_sec + delay;
    lp.payload.assign(data, data + len);
    queue.push_back(std::move(lp));
}

bool VirtualNetBus::recv_for(const NetAddr& self, f64 now_sec, NetAddr& out_src, std::vector<u8>& out_data) {
    for (std::size_t i = 0; i < queue.size(); ++i) {
        if (queue[i].dst == self && queue[i].deliver_time <= now_sec) {
            out_src  = queue[i].src;
            out_data = std::move(queue[i].payload);
            queue.erase(queue.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

}  // namespace cd

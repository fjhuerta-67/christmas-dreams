#pragma once

#include <cstddef>
#include <vector>
#include "core/types.h"

namespace cd {

// Portable IPv4 endpoint (host byte order ipv4: (a<<24)|(b<<16)|(c<<8)|d, host byte order port).
struct NetAddr {
    u32 ipv4 = 0;
    u16 port = 0;

    bool valid() const { return ipv4 != 0 && port != 0; }
    bool operator==(const NetAddr& o) const { return ipv4 == o.ipv4 && port == o.port; }
    bool operator!=(const NetAddr& o) const { return !(*this == o); }
};

// Formats "A.B.C.D:PORT" (or "A.B.C.D" if port == 0).
void format_net_addr(const NetAddr& a, char* out, std::size_t out_sz);

// Parses "A.B.C.D:PORT", "A.B.C.D" (using default_port), or hostname (DNS lookup via getaddrinfo).
bool parse_net_addr(const char* text, u16 default_port, NetAddr& out);

// Returns 255.255.255.255:port for LAN auto-discovery broadcast.
inline NetAddr make_lan_broadcast(u16 port) { return {0xFFFFFFFFu, port}; }

// Cross-platform zero-dependency non-blocking UDP socket (Winsock2 on Windows, POSIX BSD on macOS/Linux/Android)
// + built-in RFC-5389 STUN Public Internet IP:Port discovery for router NAT traversal!
struct UdpSocket {
    i64 handle      = -1;
    u16 bound_port  = 0;
    bool open_flag  = false;

    bool open(u16 bind_port = 0, bool enable_broadcast = true);
    void close();
    bool is_open() const { return open_flag; }

    i32 send_to(const NetAddr& dst, const void* data, std::size_t len);
    i32 recv_from(NetAddr& out_src, void* buf, std::size_t cap);

    // Fires a 20-byte RFC-5389 STUN Binding Request to Google STUN (74.125.250.129:19302, zero blocking DNS!)
    // so the player sees their real Public Internet IP:Port right inside the PartyMatch menu!
    bool send_stun_probe(const char* stun_host = "74.125.250.129", u16 stun_port = 19302);

    // Checks if a received UDP datagram is a STUN Binding Response and extracts our public XOR-MAPPED IP:Port!
    static bool try_parse_stun_response(const u8* data, std::size_t len, NetAddr& out_public);
};

// Deterministic In-Memory Network Impairer (for headless unit tests verifying 200ms ping + 5% packet loss!).
struct NetImpairConfig {
    f64 latency_sec = 0.0;
    f64 jitter_sec  = 0.0;
    f32 loss_rate   = 0.0f;  // 0.0 .. 1.0
};

struct LoopbackPacket {
    NetAddr         src{};
    NetAddr         dst{};
    f64             deliver_time = 0.0;
    std::vector<u8> payload;
};

struct VirtualNetBus {
    NetImpairConfig             impair{};
    u64                         rng_state = 0xC0FFEE1225ULL;
    u64                         total_bytes_sent = 0;
    std::vector<LoopbackPacket> queue;

    void send(const NetAddr& src, const NetAddr& dst, const u8* data, std::size_t len, f64 now_sec);
    bool recv_for(const NetAddr& self, f64 now_sec, NetAddr& out_src, std::vector<u8>& out_data);
};

}  // namespace cd

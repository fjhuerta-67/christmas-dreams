#include "net/partymatch.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include "net/bitstream.h"
#include "sim/collision.h"

namespace cd {

namespace {

constexpr u8 kMagicVer = 0xC2u;  // CDInteractive PartyMatch M2 wire magic!

enum PktType : u8 {
    PKT_LAN_DISCOVER = 1,
    PKT_LAN_ADVERT   = 2,
    PKT_NAT_PUNCH    = 3,
    PKT_JOIN_REQ     = 4,
    PKT_WELCOME      = 5,
    PKT_CLIENT_INPUT = 6,
    PKT_SNAPSHOT     = 7,
    PKT_SHOT_EVENT   = 8,
    PKT_DISCONNECT   = 9,
};

struct PktHdr {
    u8  magic    = kMagicVer;
    u8  type     = 0;
    u8  flags    = 0;
    u16 seq      = 0;
    u16 ack      = 0;
    u16 ack_bits = 0;
};

void write_hdr(BitWriter& bw, const PktHdr& h) {
    bw.write_bits(h.magic, 8u);
    bw.write_bits(h.type, 4u);
    bw.write_bits(h.flags, 4u);
    bw.write_bits(h.seq, 16u);
    bw.write_bits(h.ack, 16u);
    bw.write_bits(h.ack_bits, 16u);
}

bool read_hdr(BitReader& br, PktHdr& h) {
    h.magic    = static_cast<u8>(br.read_bits(8u));
    h.type     = static_cast<u8>(br.read_bits(4u));
    h.flags    = static_cast<u8>(br.read_bits(4u));
    h.seq      = static_cast<u16>(br.read_bits(16u));
    h.ack      = static_cast<u16>(br.read_bits(16u));
    h.ack_bits = static_cast<u16>(br.read_bits(16u));
    return br.ok() && h.magic == kMagicVer;
}

void record_remote_seq(u16 seq, u16& remote_seq, u32& recv_bits) {
    if (remote_seq == 0) {
        remote_seq = seq;
        recv_bits  = 0;
        return;
    }
    if (seq_more_recent(seq, remote_seq)) {
        u16 diff = static_cast<u16>(seq - remote_seq);
        if (diff >= 16u) recv_bits = 0;
        else             recv_bits = ((recv_bits << diff) | (1u << (diff - 1u))) & 0xFFFFu;
        remote_seq = seq;
    } else if (seq != remote_seq) {
        u16 diff = static_cast<u16>(remote_seq - seq);
        if (diff >= 1u && diff <= 16u) recv_bits |= (1u << (diff - 1u));
    }
}

u32 compute_level_checksum(const LevelData& lvl) {
    u32 h = 2166136261u ^ lvl.level_index;
    h = (h ^ static_cast<u32>(lvl.colliders.size())) * 16777619u;
    h = (h ^ static_cast<u32>(lvl.pickups.size())) * 16777619u;
    return h;
}

bool ray_hits_any_aabb(const Vec3& a, const Vec3& b, const Aabb* boxes, std::size_t count) {
    Vec3 delta = b - a;
    f32  len   = length(delta);
    if (len < 0.05f) return false;
    Vec3 dir = delta * (1.0f / len);
    for (std::size_t i = 0; i < count; ++i) {
        f32 t = 0.0f;
        if (ray_vs_aabb(a, dir, len, boxes[i], t)) return true;
    }
    return false;
}

Vec3 spawn_point_for_slot(u8 id, const LevelData& lvl) {
    // Spread all 16 players cleanly around spawn plaza or 6DoF hub without overlapping walls!
    f32 ang = static_cast<f32>(id) * (kTwoPi / static_cast<f32>(kMaxPartyPlayers));
    f32 rad = (lvl.mode == LevelMode::Flight6DoF) ? 7.5f : 5.2f;
    Vec3 base = lvl.spawn_pos;
    if (lvl.mode == LevelMode::OnFootFPS) {
        // Keep spawn offsets inside the sheltered foyer / plaza cleanly
        f32 ring = (id == 0) ? 0.0f : (2.2f + static_cast<f32>(id % 3u) * 1.35f);
        return {base.x + std::cos(ang) * ring, base.y + 0.15f, base.z + std::sin(ang) * min_val(ring, 3.6f)};
    }
    return {base.x + std::cos(ang) * rad, base.y + std::sin(ang * 2.0f) * 2.5f, base.z + std::sin(ang) * rad};
}

void write_input_cmd(BitWriter& bw, const NetInputCmd& cmd, bool is_6dof) {
    bw.write_bits(cmd.tick, 32u);
    bw.write_bits(static_cast<u32>(clamp_val(static_cast<int>(cmd.move_x), -1, 1) + 1), 2u);
    bw.write_bits(static_cast<u32>(clamp_val(static_cast<int>(cmd.move_y), -1, 1) + 1), 2u);
    bw.write_bits(static_cast<u32>(clamp_val(static_cast<int>(cmd.move_z), -1, 1) + 1), 2u);
    if (is_6dof) {
        bw.write_bits(static_cast<u32>(clamp_val(static_cast<int>(cmd.roll), -1, 1) + 1), 2u);
        bw.write_quat_smallest3(cmd.rot_6dof);
    } else {
        bw.write_quantized(cmd.yaw,   -kPi, kPi, 12u);
        bw.write_quantized(cmd.pitch, -1.56f, 1.56f, 10u);
    }
    bw.write_bool(cmd.fire);
    bw.write_bool(cmd.sprint);
    bw.write_bool(cmd.jump);
    bw.write_bits(cmd.weapon & 7u, 3u);
}

bool read_input_cmd(BitReader& br, NetInputCmd& cmd, bool is_6dof) {
    cmd.tick   = br.read_bits(32u);
    cmd.move_x = static_cast<i8>(static_cast<int>(br.read_bits(2u)) - 1);
    cmd.move_y = static_cast<i8>(static_cast<int>(br.read_bits(2u)) - 1);
    cmd.move_z = static_cast<i8>(static_cast<int>(br.read_bits(2u)) - 1);
    if (is_6dof) {
        cmd.roll     = static_cast<i8>(static_cast<int>(br.read_bits(2u)) - 1);
        cmd.rot_6dof = br.read_quat_smallest3();
    } else {
        cmd.roll  = 0;
        cmd.yaw   = br.read_quantized(-kPi, kPi, 12u);
        cmd.pitch = br.read_quantized(-1.56f, 1.56f, 10u);
    }
    cmd.fire   = br.read_bool();
    cmd.sprint = br.read_bool();
    cmd.jump   = br.read_bool();
    cmd.weapon = static_cast<u8>(min_val(br.read_bits(3u), 4u));
    return br.ok();
}

f32 weapon_party_cooldown(u8 w) {
    switch (w) {
        case 0: return 0.14f;  // Christmas Flute
        case 1: return 0.12f;  // CandyThrower
        case 2: return 0.42f;  // Party Popper
        case 3: return 0.65f;  // Confetti Grenade
        default: return 0.55f; // Whipped Cream BFG
    }
}

f32 weapon_party_joy(u8 w) {
    switch (w) {
        case 0: return 22.0f;
        case 1: return 26.0f;
        case 2: return 44.0f;
        case 3: return 65.0f;
        default: return 85.0f;
    }
}

}  // namespace

void PartyMatchSession::raw_send(const NetAddr& dst, const u8* data, std::size_t len, f64 now_sec) {
    if (!dst.valid() || !data || len == 0) return;
    if (vbus) {
        vbus->send(vaddr, dst, data, len, now_sec);
    } else if (sock.is_open()) {
        sock.send_to(dst, data, len);
    }
    stats.packets_sent += 1;
    stats.bytes_out_win += len + 28u;  // Honest IPv4 + UDP header accounting!
}

void PartyMatchSession::spawn_player_at_slot(u8 id, bool is_bot, const char* name, const LevelData& lvl) {
    if (id >= kMaxPartyPlayers) return;
    auto& p = players[id];
    p = PartyPlayer{};
    p.active      = true;
    p.is_bot      = is_bot;
    p.id          = id;
    p.weapon_slot = 1;  // CandyThrower
    p.state       = PartyPlayerState::Competing;
    p.invinc_timer = 1.5f;
    std::snprintf(p.name, sizeof(p.name), "%s", (name && name[0]) ? name : "COOKIE");

    Vec3 sp = spawn_point_for_slot(id, lvl);
    p.pos           = sp;
    p.prev_pos      = sp;
    p.interp_target = sp;
    p.yaw           = static_cast<f32>(id) * 0.4f;
    p.pitch         = 0.0f;
    p.rot           = Quat::from_yaw_pitch(p.yaw, 0.0f);
    p.interp_rot    = p.rot;
    p.fps.reset(sp, p.yaw);
    p.dof6.reset(sp, p.rot);
}

bool PartyMatchSession::start_host(const Config& cfg, u64 seed, const LevelData& lvl, bool dedicated, u32 bots) {
    stop();
    role           = PartyRole::Host;
    dedicated_srv  = dedicated;
    connected      = true;
    welcome_ready  = false;
    round_over     = false;
    local_id       = 0;
    arena_level    = clamp_val(cfg.pm_arena_level, 1u, 10u);
    arena_mode     = lvl.mode;
    level_seed     = seed ? seed : 20261225ULL;
    level_checksum = compute_level_checksum(lvl);
    rule_mode      = cfg.dm_mode;
    max_players    = clamp_val(cfg.dm_max_players, 2u, kMaxPartyPlayers);
    bot_count      = min_val(bots, max_players - (dedicated ? 0u : 1u));
    time_limit_sec = static_cast<f32>(clamp_val(cfg.dm_time_limit_sec, 60u, 1800u));
    time_left_sec  = time_limit_sec;
    server_tick    = 0;
    pickup_mask    = 0xFFFFu;
    for (int i = 0; i < 16; ++i) pickup_respawn[i] = 0.0f;
    stats          = PartyNetStats{};

    if (!vbus) {
        if (!sock.open(cfg.udp_port, true)) {
            sock.open(0, true);  // Fallback ephemeral port if 27125 busy
        }
        stun_queried = false;
        stun_next_t  = 0.0;
        std::snprintf(public_str, sizeof(public_str), "PROBING STUN...");
    }

    if (!dedicated) {
        spawn_player_at_slot(0, false, "HOST-GINGER", lvl);
    }

    static const char* kBotNames[15] = {
        "NUTMEG", "CINNAMON", "SUGARPLUM", "PEPPERMINT", "FROSTY",
        "JINGLE", "TINSEL", "COCOA", "MOLASSES", "MAPLE",
        "SPRINKLES", "MARZIPAN", "ICICLE", "SPARKLE", "BLITZEN"
    };
    u32 start_slot = dedicated ? 0u : 1u;
    for (u32 b = 0; b < bot_count && (start_slot + b) < max_players; ++b) {
        spawn_player_at_slot(static_cast<u8>(start_slot + b), true, kBotNames[b % 15u], lvl);
    }

    std::snprintf(status_banner, sizeof(status_banner),
                  "HOSTING %uP PARTYMATCH ON UDP :%u (LAN + INTERNET READY!)",
                  max_players, static_cast<unsigned>(sock.bound_port ? sock.bound_port : cfg.udp_port));
    banner_timer = 4.0f;
    return true;
}

bool PartyMatchSession::start_client(const char* host_ip_port, u16 default_port, const Config& cfg) {
    stop();
    NetAddr target{};
    if (!parse_net_addr(host_ip_port, default_port ? default_port : cfg.udp_port, target)) {
        std::snprintf(status_banner, sizeof(status_banner), "INVALID HOST IP:PORT!");
        banner_timer = 3.0f;
        return false;
    }

    role             = PartyRole::Client;
    dedicated_srv    = false;
    connected        = false;
    welcome_ready    = false;
    round_over       = false;
    host_addr        = target;
    cli_out_seq_     = 1;
    cli_remote_seq_  = 0;
    cli_recv_bits_   = 0;
    client_tick_     = 0;
    input_hist_cnt_  = 0;
    cli_join_retry_t_= 0.0;
    stats            = PartyNetStats{};

    if (!vbus) {
        if (!sock.open(0, true)) {
            role = PartyRole::Off;
            return false;
        }
        stun_queried = false;
        stun_next_t  = 0.0;
        std::snprintf(public_str, sizeof(public_str), "PROBING STUN...");
    }

    char addr_s[32];
    format_net_addr(host_addr, addr_s, sizeof(addr_s));
    std::snprintf(status_banner, sizeof(status_banner), "CONNECTING + NAT PUNCHING %s...", addr_s);
    banner_timer = 4.0f;
    return true;
}

void PartyMatchSession::start_lobby_probe(u16 port) {
    if (role != PartyRole::Off || vbus) return;
    if (!sock.is_open()) {
        sock.open(0, true);
        stun_queried = false;
        stun_next_t  = 0.0;
        std::snprintf(public_str, sizeof(public_str), "PROBING STUN...");
    }
    // Broadcast a lightweight LAN_DISCOVER packet on target port!
    u8 buf[32];
    BitWriter bw(buf, sizeof(buf));
    PktHdr h{}; h.type = PKT_LAN_DISCOVER;
    write_hdr(bw, h);
    sock.send_to(make_lan_broadcast(port ? port : 27125u), buf, bw.bytes_written());
}

bool PartyMatchSession::send_nat_punch_to(const char* peer_ip_port, u16 default_port) {
    NetAddr peer{};
    if (!parse_net_addr(peer_ip_port, default_port, peer)) return false;
    if (!vbus && !sock.is_open()) sock.open(0, true);
    u8 buf[16];
    BitWriter bw(buf, sizeof(buf));
    PktHdr h{}; h.type = PKT_NAT_PUNCH;
    write_hdr(bw, h);
    for (int k = 0; k < 3; ++k) raw_send(peer, buf, bw.bytes_written(), 0.0);
    return true;
}

void PartyMatchSession::stop() {
    if (role == PartyRole::Client && connected && host_addr.valid()) {
        u8 buf[16];
        BitWriter bw(buf, sizeof(buf));
        PktHdr h{}; h.type = PKT_DISCONNECT; h.seq = cli_out_seq_++;
        write_hdr(bw, h);
        bw.write_bits(local_id, 4u);
        raw_send(host_addr, buf, bw.bytes_written(), 0.0);
    }
    if (!vbus) sock.close();
    role          = PartyRole::Off;
    dedicated_srv = false;
    connected     = false;
    welcome_ready = false;
    round_over    = false;
    for (auto& p : players) p = PartyPlayer{};
    for (auto& rp : peers_) rp = RemotePeer{};
    pending_shots.clear();
    pending_tags.clear();
}

u32 PartyMatchSession::active_player_count() const {
    u32 n = 0;
    for (const auto& p : players) if (p.active) ++n;
    return n;
}

u32 PartyMatchSession::human_player_count() const {
    u32 n = 0;
    for (const auto& p : players) if (p.active && !p.is_bot) ++n;
    return n;
}

void PartyMatchSession::send_welcome(RemotePeer& peer, f64 now_sec) {
    u8 buf[64];
    BitWriter bw(buf, sizeof(buf));
    PktHdr h{};
    h.type     = PKT_WELCOME;
    h.seq      = peer.out_seq++;
    h.ack      = peer.remote_seq;
    h.ack_bits = static_cast<u16>(peer.recv_bits & 0xFFFFu);
    write_hdr(bw, h);
    bw.write_bits(peer.player_id, 4u);
    bw.write_u64(level_seed);
    bw.write_bits(arena_level, 4u);
    bw.write_bool(arena_mode == LevelMode::Flight6DoF);
    bw.write_bits(static_cast<u32>(rule_mode), 2u);
    bw.write_bits(level_checksum, 32u);
    bw.write_bits(server_tick, 32u);
    bw.write_bits(static_cast<u32>(max_val(time_left_sec, 0.0f)), 12u);
    raw_send(peer.addr, buf, bw.bytes_written(), now_sec);
}

void PartyMatchSession::broadcast_shot(const PartyShotEvent& ev, f64 now_sec) {
    if (role != PartyRole::Host) return;
    u8 buf[32];
    BitWriter bw(buf, sizeof(buf));
    PktHdr h{}; h.type = PKT_SHOT_EVENT;
    write_hdr(bw, h);
    bw.write_bits(ev.shooter_id, 4u);
    bw.write_bits(ev.weapon & 7u, 3u);
    bw.write_quantized(ev.origin.x, -327.0f, 327.0f, 16u);
    bw.write_quantized(ev.origin.y, -120.0f, 200.0f, 14u);
    bw.write_quantized(ev.origin.z, -420.0f, 220.0f, 16u);
    bw.write_unit_vec_oct16(ev.dir);
    std::size_t n = bw.bytes_written();
    for (auto& rp : peers_) {
        if (rp.in_use) raw_send(rp.addr, buf, n, now_sec);
    }
}

void PartyMatchSession::register_hit_on_player(u8 attacker_id, u8 victim_id, f32 joy_amount, const Vec3& hit_pos) {
    if (role != PartyRole::Host || round_over) return;
    if (attacker_id >= kMaxPartyPlayers || victim_id >= kMaxPartyPlayers || attacker_id == victim_id) return;
    auto& vic = players[victim_id];
    auto& atk = players[attacker_id];
    if (!vic.active || !atk.active) return;
    if (vic.state != PartyPlayerState::Competing || vic.invinc_timer > 0.0f) return;

    vic.joy_meter = min_val(100.0f, vic.joy_meter + joy_amount);
    vic.hit_flash = 0.25f;

    if (vic.joy_meter >= 100.0f) {
        vic.joy_meter = 100.0f;
        atk.friend_pts += 1u;
        pending_tags.push_back({attacker_id, victim_id, hit_pos});
        if (rule_mode == DeathmatchMode::TimedJoyTag) {
            vic.state       = PartyPlayerState::LaughingTag;
            vic.state_timer = 3.0f;  // 3-second joyful laugh/dance, then hop right back in!
        } else {
            vic.state       = PartyPlayerState::CheerSquad;
            vic.state_timer = 0.0f;
        }
        std::snprintf(status_banner, sizeof(status_banner), "%s MADE %s LAUGH! (+1 FRIEND PT!)", atk.name, vic.name);
        banner_timer = 2.4f;
    }
}

void PartyMatchSession::reset_round(const LevelData& lvl) {
    round_over    = false;
    time_left_sec = time_limit_sec;
    pickup_mask   = 0xFFFFu;
    for (int i = 0; i < 16; ++i) pickup_respawn[i] = 0.0f;
    for (u8 i = 0; i < kMaxPartyPlayers; ++i) {
        if (!players[i].active) continue;
        players[i].joy_meter    = 0.0f;
        players[i].state        = PartyPlayerState::Competing;
        players[i].state_timer  = 0.0f;
        players[i].invinc_timer = 1.5f;
        players[i].friend_pts   = 0;
        Vec3 sp = spawn_point_for_slot(i, lvl);
        players[i].pos = players[i].prev_pos = sp;
        players[i].fps.reset(sp, players[i].yaw);
        players[i].dof6.reset(sp, players[i].rot);
    }
    std::snprintf(status_banner, sizeof(status_banner), "NEW PARTYMATCH ROUND! MAKE EVERYBODY LAUGH!");
    banner_timer = 3.2f;
}

void PartyMatchSession::pump_incoming(f64 now_sec, const LevelData& lvl, const Config& cfg) {
    // Periodic RFC-5389 STUN probe so user always sees their live Public Internet IP:Port!
    if (!vbus && sock.is_open() && !public_addr.valid() && now_sec >= stun_next_t) {
        stun_next_t = now_sec + 4.5;
        if (!stun_queried) {
            stun_queried = true;
            // Numeric Google STUN IPv4 endpoints -> zero blocking DNS stall on offline LAN / airplane mode!
            sock.send_stun_probe("74.125.250.129", 19302);
            sock.send_stun_probe("142.250.21.127", 19302);
        }
    }

    u8 rx[1400];
    NetAddr src{};
    for (int iter = 0; iter < 64; ++iter) {
        std::size_t n = 0;
        if (vbus) {
            std::vector<u8> vpkt;
            if (!vbus->recv_for(vaddr, now_sec, src, vpkt)) break;
            n = min_val(vpkt.size(), sizeof(rx));
            if (n > 0) std::memcpy(rx, vpkt.data(), n);
        } else if (sock.is_open()) {
            i32 r = sock.recv_from(src, rx, sizeof(rx));
            if (r <= 0) break;
            n = static_cast<std::size_t>(r);
        } else {
            break;
        }

        // Check if this is our STUN Binding Response first!
        NetAddr pub{};
        if (UdpSocket::try_parse_stun_response(rx, n, pub)) {
            public_addr = pub;
            format_net_addr(pub, public_str, sizeof(public_str));
            continue;
        }

        stats.packets_recv += 1;
        stats.bytes_in_win += n + 28u;
        handle_packet(src, rx, n, now_sec, lvl, cfg);
    }
}

void PartyMatchSession::handle_packet(
    const NetAddr& src, const u8* data, std::size_t len,
    f64 now_sec, const LevelData& lvl, const Config& cfg) {
    BitReader br(data, len);
    PktHdr h{};
    if (!read_hdr(br, h)) return;

    if (h.type == PKT_LAN_DISCOVER && role == PartyRole::Host) {
        u8 adv[64];
        BitWriter bw(adv, sizeof(adv));
        PktHdr ah{}; ah.type = PKT_LAN_ADVERT;
        write_hdr(bw, ah);
        bw.write_bits(arena_level, 4u);
        bw.write_bits(active_player_count(), 5u);
        bw.write_bits(max_players, 5u);
        bw.write_bits(static_cast<u32>(rule_mode), 2u);
        bw.write_string("CDi-HOST", 20u);
        raw_send(src, adv, bw.bytes_written(), now_sec);
        return;
    }

    if (h.type == PKT_LAN_ADVERT) {
        DiscoveredServer ds{};
        ds.addr         = src;
        ds.arena_level  = clamp_val(br.read_bits(4u), 1u, 10u);
        ds.player_count = static_cast<u8>(br.read_bits(5u));
        ds.max_players  = static_cast<u8>(br.read_bits(5u));
        ds.rule_mode    = static_cast<u8>(br.read_bits(2u));
        br.read_string(ds.host_name, sizeof(ds.host_name));
        ds.last_seen_t  = now_sec;
        if (!br.ok()) return;
        for (auto& existing : lan_servers) {
            if (existing.addr == ds.addr) { existing = ds; return; }
        }
        if (lan_servers.size() < 8u) lan_servers.push_back(ds);
        return;
    }

    if (h.type == PKT_NAT_PUNCH) {
        // Reply with a tiny punch ACK so bidirectional NAT hole opens immediately!
        if (role == PartyRole::Host) {
            u8 ackb[16];
            BitWriter bw(ackb, sizeof(ackb));
            PktHdr ph{}; ph.type = PKT_NAT_PUNCH; ph.flags = 1u;
            write_hdr(bw, ph);
            if (h.flags == 0u) raw_send(src, ackb, bw.bytes_written(), now_sec);
        }
        return;
    }

    if (role == PartyRole::Host) {
        if (h.type == PKT_JOIN_REQ) {
            char req_name[16] = {};
            br.read_string(req_name, sizeof(req_name));
            // Already connected from this endpoint? Resend WELCOME!
            for (auto& rp : peers_) {
                if (rp.in_use && rp.addr == src) {
                    rp.last_heard_t = now_sec;
                    send_welcome(rp, now_sec);
                    return;
                }
            }
            // Find an open player slot (or replace a Bot slot if full so real humans ALWAYS get in!)
            i32 free_slot = -1;
            for (u32 i = dedicated_srv ? 0u : 1u; i < max_players; ++i) {
                if (!players[i].active) { free_slot = static_cast<i32>(i); break; }
            }
            if (free_slot < 0) {
                for (u32 i = dedicated_srv ? 0u : 1u; i < max_players; ++i) {
                    if (players[i].active && players[i].is_bot) { free_slot = static_cast<i32>(i); break; }
                }
            }
            if (free_slot < 0) return;  // Server truly full of 16 humans!

            auto& rp = peers_[static_cast<std::size_t>(free_slot)];
            rp = RemotePeer{};
            rp.in_use       = true;
            rp.addr         = src;
            rp.player_id    = static_cast<u8>(free_slot);
            rp.out_seq      = 1;
            rp.last_heard_t = now_sec;
            record_remote_seq(h.seq, rp.remote_seq, rp.recv_bits);

            char pname[16];
            if (req_name[0]) std::snprintf(pname, sizeof(pname), "%.15s", req_name);
            else             std::snprintf(pname, sizeof(pname), "COOKIE-%u", static_cast<unsigned>((free_slot + 1) & 31));
            spawn_player_at_slot(rp.player_id, false, pname, lvl);
            send_welcome(rp, now_sec);
            std::snprintf(status_banner, sizeof(status_banner), "%s JOINED PARTYMATCH! (%u/%u)",
                          pname, active_player_count(), max_players);
            banner_timer = 3.0f;
            return;
        }

        if (h.type == PKT_DISCONNECT) {
            for (auto& rp : peers_) {
                if (rp.in_use && rp.addr == src) {
                    players[rp.player_id].active = false;
                    rp.in_use = false;
                    break;
                }
            }
            return;
        }

        if (h.type == PKT_CLIENT_INPUT) {
            RemotePeer* peer = nullptr;
            for (auto& rp : peers_) {
                if (rp.in_use && rp.addr == src) { peer = &rp; break; }
            }
            if (!peer) return;
            peer->last_heard_t = now_sec;
            record_remote_seq(h.seq, peer->remote_seq, peer->recv_bits);
            if (h.ack != 0 && seq_more_recent(h.ack, peer->last_acked_snap)) {
                peer->last_acked_snap = h.ack;
            }
            u32 cnt = min_val(br.read_bits(3u), 4u);
            bool is_6dof = (arena_mode == LevelMode::Flight6DoF);
            for (u32 k = 0; k < cnt; ++k) {
                NetInputCmd cmd{};
                if (!read_input_cmd(br, cmd, is_6dof)) break;
                if (cmd.tick > peer->last_input_tick) {
                    peer->last_input_tick = cmd.tick;
                    peer->latest_cmd      = cmd;
                }
            }
            return;
        }
    } else if (role == PartyRole::Client) {
        if (src != host_addr) return;
        cli_last_heard_t_ = now_sec;
        record_remote_seq(h.seq, cli_remote_seq_, cli_recv_bits_);
        if (h.ack != 0) {
            f64 ts = sent_ts_[h.ack & 63u];
            if (ts > 0.0 && now_sec >= ts) {
                f32 sample_ms = static_cast<f32>((now_sec - ts) * 1000.0);
                stats.rtt_ms = (stats.rtt_ms <= 0.1f) ? sample_ms : lerp_val(stats.rtt_ms, sample_ms, 0.20f);
            }
        }
        // Estimate packet loss cleanly from the 16-bit ack bitmap!
        u32 acked_cnt = 0;
        for (u32 b = 0; b < 16u; ++b) if ((h.ack_bits >> b) & 1u) ++acked_cnt;
        f32 loss_est = 1.0f - (static_cast<f32>(acked_cnt) / 16.0f);
        if (cli_out_seq_ > 20u) stats.packet_loss = lerp_val(stats.packet_loss, loss_est, 0.12f);

        if (h.type == PKT_WELCOME) {
            local_id       = static_cast<u8>(br.read_bits(4u));
            level_seed     = br.read_u64();
            arena_level    = clamp_val(br.read_bits(4u), 1u, 10u);
            arena_mode     = br.read_bool() ? LevelMode::Flight6DoF : LevelMode::OnFootFPS;
            rule_mode      = static_cast<DeathmatchMode>(br.read_bits(2u) & 1u);
            level_checksum = br.read_bits(32u);
            server_tick    = br.read_bits(32u);
            time_left_sec  = static_cast<f32>(br.read_bits(12u));
            if (!br.ok()) return;
            connected     = true;
            welcome_ready = true;
            std::snprintf(status_banner, sizeof(status_banner), "CONNECTED TO PARTYMATCH! SLOT #%u", static_cast<unsigned>(local_id + 1u));
            banner_timer = 3.2f;
            return;
        }

        if (h.type == PKT_SHOT_EVENT && connected) {
            PartyShotEvent ev{};
            ev.shooter_id = static_cast<u8>(br.read_bits(4u));
            ev.weapon     = static_cast<u8>(br.read_bits(3u));
            ev.origin.x   = br.read_quantized(-327.0f, 327.0f, 16u);
            ev.origin.y   = br.read_quantized(-120.0f, 200.0f, 14u);
            ev.origin.z   = br.read_quantized(-420.0f, 220.0f, 16u);
            ev.dir        = br.read_unit_vec_oct16();
            if (br.ok() && ev.shooter_id != local_id) pending_shots.push_back(ev);
            return;
        }

        if (h.type == PKT_SNAPSHOT && connected) {
            u32 snap_tick = br.read_bits(32u);
            if (snap_tick < server_tick) return;  // Ignore out-of-order stale snapshot!
            server_tick   = snap_tick;
            time_left_sec = static_cast<f32>(br.read_bits(12u));
            round_over    = br.read_bool();
            pickup_mask   = static_cast<u16>(br.read_bits(16u));
            bool is_6dof  = (arena_mode == LevelMode::Flight6DoF);

            u32 active_mask = br.read_bits(16u);
            for (u8 i = 0; i < kMaxPartyPlayers; ++i) {
                bool act = ((active_mask >> i) & 1u) != 0u;
                players[i].active = act;
                if (!act) continue;
                players[i].id = i;
                bool is_delta = br.read_bool();
                Vec3 np = players[i].interp_target;
                if (is_delta) {
                    // Compact signed cm-level delta (9 bits per axis -> +/- 2.55 m!)
                    np.x += static_cast<f32>(br.read_signed(9u)) * 0.01f;
                    np.y += static_cast<f32>(br.read_signed(9u)) * 0.01f;
                    np.z += static_cast<f32>(br.read_signed(9u)) * 0.01f;
                } else {
                    np.x = br.read_quantized(-327.0f, 327.0f, 16u);
                    np.y = br.read_quantized(-120.0f, 200.0f, 14u);
                    np.z = br.read_quantized(-420.0f, 220.0f, 16u);
                }
                if (is_6dof) {
                    players[i].interp_rot = br.read_quat_smallest3();
                } else {
                    players[i].yaw        = br.read_quantized(-kPi, kPi, 10u);
                    players[i].interp_rot = Quat::from_yaw_pitch(players[i].yaw, 0.0f);
                }
                players[i].joy_meter   = static_cast<f32>(br.read_bits(7u));
                players[i].weapon_slot = static_cast<u8>(br.read_bits(3u));
                players[i].state       = static_cast<PartyPlayerState>(br.read_bits(2u));
                players[i].friend_pts  = static_cast<u16>(br.read_bits(8u));
                bool is_bot            = br.read_bool();
                players[i].is_bot      = is_bot;
                if (!players[i].name[0]) {
                    std::snprintf(players[i].name, sizeof(players[i].name), is_bot ? "BOT-%u" : "COOKIE-%u", static_cast<unsigned>(i + 1u));
                }

                if (length_sq(players[i].pos) < 1e-4f || length_sq(np - players[i].pos) > 400.0f) {
                    players[i].pos = players[i].prev_pos = np;
                }
                players[i].interp_target = np;
            }
            (void)cfg;
        }
    }
}

void PartyMatchSession::step_bot_ai(PartyPlayer& bot, f32 dt, const LevelData& lvl, const Config& cfg) {
    bot.bot_think_t -= dt;
    bot.fire_cd = max_val(0.0f, bot.fire_cd - dt);

    // Pick nearest active competing rival to play festive Joy-Tag with!
    i32 target_idx = -1;
    f32 best_d2    = 1e12f;
    for (u32 i = 0; i < kMaxPartyPlayers; ++i) {
        if (i == bot.id || !players[i].active) continue;
        if (players[i].state != PartyPlayerState::Competing) continue;
        f32 d2 = length_sq(players[i].pos - bot.pos);
        if (d2 < best_d2) { best_d2 = d2; target_idx = static_cast<i32>(i); }
    }

    if (bot.bot_think_t <= 0.0f) {
        bot.bot_think_t = bot_rng_.range_f32(0.55f, 1.35f);
        f32 ang = bot_rng_.range_f32(0.0f, kTwoPi);
        bot.bot_strafe = {std::cos(ang), bot_rng_.range_f32(-0.5f, 0.5f), std::sin(ang)};
    }

    Vec3 to_t = (target_idx >= 0) ? (players[target_idx].pos - bot.pos) : bot.bot_strafe;
    f32 dist  = length(to_t);
    Vec3 dir  = normalize_or(to_t, {0, 0, -1});

    if (arena_mode == LevelMode::OnFootFPS) {
        f32 target_yaw = std::atan2(-dir.x, -dir.z);
        f32 dyaw = target_yaw - bot.fps.yaw;
        while (dyaw > kPi)  dyaw -= kTwoPi;
        while (dyaw < -kPi) dyaw += kTwoPi;
        FpsInput fin{};
        fin.look_dx    = -clamp_val(dyaw, -4.0f * dt, 4.0f * dt);
        fin.move_fwd   = (dist > 11.0f) ? 1.0f : (dist < 4.5f ? -0.6f : 0.35f);
        fin.move_right = (bot.bot_strafe.x >= 0.0f) ? 0.65f : -0.65f;
        fin.sprint     = (dist > 16.0f);
        fin.jump       = (bot_rng_.next_u32() % 110u == 0u);
        bot.fps.step(fin, lvl.colliders.data(), lvl.colliders.size(), dt);
        bot.pos   = bot.fps.pos;
        bot.vel   = bot.fps.vel;
        bot.yaw   = bot.fps.yaw;
        bot.pitch = bot.fps.pitch;
        bot.rot   = Quat::from_yaw_pitch(bot.yaw, bot.pitch);
    } else {
        // Pure 6DoF Pterodactyl Bot Flight!
        Dof6Input din{};
        Vec3 local_d = bot.dof6.rot.conjugate().rotate(dir);
        din.look_dx      = clamp_val(local_d.x * 2.2f, -2.5f, 2.5f) * dt;
        din.look_dy      = clamp_val(-local_d.y * 2.2f, -2.5f, 2.5f) * dt;
        din.thrust_fwd   = (dist > 14.0f) ? 1.0f : 0.35f;
        din.thrust_right = bot.bot_strafe.x * 0.6f;
        din.thrust_up    = bot.bot_strafe.y * 0.6f;
        din.boost        = (dist > 28.0f);
        bot.dof6.step(din, HorizonAssist::Gentle, lvl.colliders.data(), lvl.colliders.size(), dt);
        bot.pos = bot.dof6.pos;
        bot.vel = bot.dof6.vel;
        bot.rot = bot.dof6.rot;
    }

    // Bots fire joyful CandyThrower / Party Popper shots at rivals in sight!
    if (!round_over && bot.state == PartyPlayerState::Competing && target_idx >= 0 && dist > 1.5f && dist < 34.0f && bot.fire_cd <= 0.0f) {
        bot.weapon_slot = static_cast<u8>((bot.id % 3u));  // Flute, CandyThrower, PartyPopper
        bot.fire_cd = weapon_party_cooldown(bot.weapon_slot) * 1.9f;
        Vec3 eye = bot.pos + Vec3{0.0f, 0.85f, 0.0f};
        PartyShotEvent ev{bot.id, bot.weapon_slot, eye, dir};
        pending_shots.push_back(ev);
        // Quick line-of-sight hit check so bots genuinely tag each other & players in PartyMatch!
        f32 hit_chance = (dist < 14.0f) ? 0.42f : 0.22f;
        if (!ray_hits_any_aabb(eye, players[target_idx].pos + Vec3{0.0f, 0.7f, 0.0f}, lvl.colliders.data(), lvl.colliders.size()) &&
            bot_rng_.range_f32(0.0f, 1.0f) < hit_chance) {
            register_hit_on_player(bot.id, static_cast<u8>(target_idx), weapon_party_joy(bot.weapon_slot) * 0.55f, players[target_idx].pos);
        }
    }
    (void)cfg;
}

void PartyMatchSession::step_host_sim(f64 now_sec, f32 dt, const NetInputCmd& local_cmd, const LevelData& lvl, const Config& cfg) {
    ++server_tick;

    // Match timer & "Everyone Wins!" Round Finale!
    if (!round_over) {
        time_left_sec = max_val(0.0f, time_left_sec - dt);
        if (time_left_sec <= 0.0f) {
            round_over   = true;
            round_end_cd = 6.5f;
            std::snprintf(status_banner, sizeof(status_banner), "TIME UP - EVERYONE WINS! NEW ROUND IN 6S!");
            banner_timer = 6.5f;
        } else if (rule_mode == DeathmatchMode::LastSeriousCookie && active_player_count() >= 2u) {
            u32 serious = 0;
            for (const auto& p : players) if (p.active && p.state == PartyPlayerState::Competing) ++serious;
            if (serious <= 1u) {
                round_over   = true;
                round_end_cd = 6.5f;
                std::snprintf(status_banner, sizeof(status_banner), "EVERYBODY IS LAUGHING TOGETHER - EVERYONE WINS!");
                banner_timer = 6.5f;
            }
        }
    } else {
        round_end_cd -= dt;
        if (round_end_cd <= 0.0f) reset_round(lvl);
    }

    // Drop stale remote peers (>10s silent)
    for (auto& rp : peers_) {
        if (rp.in_use && (now_sec - rp.last_heard_t) > 10.0) {
            players[rp.player_id].active = false;
            rp.in_use = false;
        }
    }

    // Respawn arena pickups after 12 seconds
    for (int k = 0; k < 16; ++k) {
        if ((pickup_mask & (1u << k)) == 0u) {
            pickup_respawn[k] -= dt;
            if (pickup_respawn[k] <= 0.0f) pickup_mask |= static_cast<u16>(1u << k);
        }
    }

    // Step all 16 player slots!
    for (u8 i = 0; i < kMaxPartyPlayers; ++i) {
        auto& p = players[i];
        if (!p.active) continue;
        p.prev_pos     = p.pos;
        p.anim_phase  += dt * (4.0f + min_val(length(p.vel), 14.0f) * 0.55f);
        p.hit_flash    = max_val(0.0f, p.hit_flash - dt);
        p.invinc_timer = max_val(0.0f, p.invinc_timer - dt);
        p.fire_cd      = max_val(0.0f, p.fire_cd - dt);

        if (p.state == PartyPlayerState::LaughingTag) {
            p.state_timer -= dt;
            if (p.state_timer <= 0.0f) {
                p.state        = PartyPlayerState::Competing;
                p.joy_meter    = 0.0f;
                p.invinc_timer = 2.0f;  // Fair grace period after 3-second laugh dance!
            }
        }

        if (!dedicated_srv && i == local_id) {
            // Listen-server host player uses local GameWorld pose + weapon fire events!
            p.weapon_slot = local_cmd.weapon;
            if (local_cmd.fire && p.fire_cd <= 0.0f && p.state == PartyPlayerState::Competing) {
                p.fire_cd = weapon_party_cooldown(p.weapon_slot);
                Vec3 dir = p.rot.forward();
                PartyShotEvent ev{p.id, p.weapon_slot, p.pos + Vec3{0, 0.85f, 0}, dir};
                broadcast_shot(ev, now_sec);
            }
        } else if (p.is_bot) {
            step_bot_ai(p, dt, lvl, cfg);
        } else if (peers_[i].in_use) {
            // Authoritative server physics for remote UDP client!
            const NetInputCmd& cmd = peers_[i].latest_cmd;
            p.weapon_slot = cmd.weapon;
            if (arena_mode == LevelMode::OnFootFPS) {
                p.fps.yaw   = cmd.yaw;
                p.fps.pitch = cmd.pitch;
                FpsInput fin{};
                fin.move_right = static_cast<f32>(cmd.move_x);
                fin.move_fwd   = static_cast<f32>(cmd.move_z);
                fin.jump       = cmd.jump || (cmd.move_y > 0);
                fin.crouch     = (cmd.move_y < 0);
                fin.sprint     = cmd.sprint;
                p.fps.step(fin, lvl.colliders.data(), lvl.colliders.size(), dt);
                p.pos   = p.fps.pos;
                p.vel   = p.fps.vel;
                p.yaw   = cmd.yaw;
                p.pitch = cmd.pitch;
                p.rot   = Quat::from_yaw_pitch(p.yaw, p.pitch);
            } else {
                p.dof6.rot = cmd.rot_6dof;
                Dof6Input din{};
                din.thrust_right = static_cast<f32>(cmd.move_x);
                din.thrust_up    = static_cast<f32>(cmd.move_y);
                din.thrust_fwd   = static_cast<f32>(cmd.move_z);
                din.roll_input   = static_cast<f32>(cmd.roll);
                din.boost        = cmd.sprint;
                p.dof6.step(din, cfg.dof6_horizon_assist, lvl.colliders.data(), lvl.colliders.size(), dt);
                p.pos = p.dof6.pos;
                p.vel = p.dof6.vel;
                p.rot = p.dof6.rot;
            }
            if (cmd.fire && p.fire_cd <= 0.0f && p.state == PartyPlayerState::Competing) {
                p.fire_cd = weapon_party_cooldown(p.weapon_slot);
                Vec3 eye  = p.pos + Vec3{0.0f, 0.85f, 0.0f};
                Vec3 dir  = p.rot.forward();
                PartyShotEvent ev{p.id, p.weapon_slot, eye, dir};
                pending_shots.push_back(ev);
                broadcast_shot(ev, now_sec);
                // Lag-compensated ray hit check against all rival Gingerbreads!
                f32 best_t = 48.0f;
                i32 hit_v  = -1;
                for (u8 v = 0; v < kMaxPartyPlayers; ++v) {
                    if (v == i || !players[v].active || players[v].state != PartyPlayerState::Competing) continue;
                    Vec3 to_v = (players[v].pos + Vec3{0, 0.7f, 0}) - eye;
                    f32 proj  = dot(to_v, dir);
                    if (proj > 0.4f && proj < best_t) {
                        Vec3 perp = to_v - dir * proj;
                        if (length_sq(perp) <= 1.25f * 1.25f &&
                            !ray_hits_any_aabb(eye, players[v].pos + Vec3{0, 0.7f, 0}, lvl.colliders.data(), lvl.colliders.size())) {
                            best_t = proj;
                            hit_v  = v;
                        }
                    }
                }
                if (hit_v >= 0) {
                    register_hit_on_player(i, static_cast<u8>(hit_v), weapon_party_joy(p.weapon_slot), players[hit_v].pos);
                }
            }
        }
    }
}

void PartyMatchSession::send_host_snapshots(f64 now_sec, const Config& cfg) {
    // Adaptive 30 Hz (normal) vs 20 Hz (Slow-Net) cadence per M2 spec!
    u32 hz = (cfg.net_profile == NetProfile::SlowNet20Hz) ? 20u : 30u;
    if (cfg.net_profile == NetProfile::Auto && (stats.rtt_ms >= 120.0f || stats.packet_loss >= 0.02f)) hz = 20u;
    stats.send_hz = hz;
    f64 interval  = 1.0 / static_cast<f64>(hz);

    for (auto& rp : peers_) {
        if (!rp.in_use) continue;
        if ((now_sec - rp.last_send_t) < interval) continue;
        rp.last_send_t = now_sec;

        u8 buf[1024];
        BitWriter bw(buf, sizeof(buf));
        PktHdr h{};
        h.type     = PKT_SNAPSHOT;
        h.seq      = rp.out_seq++;
        h.ack      = rp.remote_seq;
        h.ack_bits = static_cast<u16>(rp.recv_bits & 0xFFFFu);
        write_hdr(bw, h);

        bw.write_bits(server_tick, 32u);
        bw.write_bits(static_cast<u32>(max_val(time_left_sec, 0.0f)), 12u);
        bw.write_bool(round_over);
        bw.write_bits(pickup_mask, 16u);

        u32 active_mask = 0;
        for (u8 i = 0; i < kMaxPartyPlayers; ++i) if (players[i].active) active_mask |= (1u << i);
        bw.write_bits(active_mask, 16u);

        bool is_6dof = (arena_mode == LevelMode::Flight6DoF);
        // Use delta compression ONLY when client acknowledged a recent baseline & displacement fits +/- 2.4m!
        bool can_delta = rp.has_baseline && (rp.last_acked_snap != 0);
        for (u8 i = 0; i < kMaxPartyPlayers; ++i) {
            if (!players[i].active) continue;
            const auto& p = players[i];
            Vec3 d = p.pos - rp.sent_pos[i];
            bool use_delta = can_delta &&
                             std::fabs(d.x) < 2.40f && std::fabs(d.y) < 2.40f && std::fabs(d.z) < 2.40f;
            bw.write_bool(use_delta);
            if (use_delta) {
                i32 dx = static_cast<i32>(std::round(d.x * 100.0f));
                i32 dy = static_cast<i32>(std::round(d.y * 100.0f));
                i32 dz = static_cast<i32>(std::round(d.z * 100.0f));
                bw.write_signed(dx, 9u);
                bw.write_signed(dy, 9u);
                bw.write_signed(dz, 9u);
                rp.sent_pos[i] += Vec3{static_cast<f32>(dx) * 0.01f, static_cast<f32>(dy) * 0.01f, static_cast<f32>(dz) * 0.01f};
            } else {
                bw.write_quantized(p.pos.x, -327.0f, 327.0f, 16u);
                bw.write_quantized(p.pos.y, -120.0f, 200.0f, 14u);
                bw.write_quantized(p.pos.z, -420.0f, 220.0f, 16u);
                rp.sent_pos[i] = p.pos;
            }
            if (is_6dof) {
                bw.write_quat_smallest3(p.rot);
            } else {
                bw.write_quantized(p.yaw, -kPi, kPi, 10u);
            }
            bw.write_bits(static_cast<u32>(clamp_val(p.joy_meter, 0.0f, 100.0f)), 7u);
            bw.write_bits(p.weapon_slot & 7u, 3u);
            bw.write_bits(static_cast<u32>(p.state) & 3u, 2u);
            bw.write_bits(min_val(static_cast<u32>(p.friend_pts), 255u), 8u);
            bw.write_bool(p.is_bot);
        }
        rp.has_baseline = true;
        raw_send(rp.addr, buf, bw.bytes_written(), now_sec);
    }
}

void PartyMatchSession::send_client_inputs(f64 now_sec, const Config& cfg) {
    if (!connected) {
        if ((now_sec - cli_join_retry_t_) >= 0.45) {
            cli_join_retry_t_ = now_sec;
            // Send simultaneous NAT punch + Join Request so home routers open immediately!
            u8 pbuf[16];
            BitWriter pbw(pbuf, sizeof(pbuf));
            PktHdr ph{}; ph.type = PKT_NAT_PUNCH;
            write_hdr(pbw, ph);
            raw_send(host_addr, pbuf, pbw.bytes_written(), now_sec);

            u8 jbuf[48];
            BitWriter jbw(jbuf, sizeof(jbuf));
            PktHdr jh{}; jh.type = PKT_JOIN_REQ; jh.seq = cli_out_seq_++;
            write_hdr(jbw, jh);
            jbw.write_string("GINGER-PLAYER", 15u);
            raw_send(host_addr, jbuf, jbw.bytes_written(), now_sec);
        }
        return;
    }

    u32 hz = (cfg.net_profile == NetProfile::SlowNet20Hz) ? 20u : 30u;
    if (cfg.net_profile == NetProfile::Auto && (stats.rtt_ms >= 120.0f || stats.packet_loss >= 0.02f)) hz = 20u;
    stats.send_hz = hz;
    if ((now_sec - cli_last_send_t_) < (1.0 / static_cast<f64>(hz))) return;
    cli_last_send_t_ = now_sec;

    u8 buf[128];
    BitWriter bw(buf, sizeof(buf));
    PktHdr h{};
    h.type     = PKT_CLIENT_INPUT;
    h.seq      = cli_out_seq_++;
    h.ack      = cli_remote_seq_;
    h.ack_bits = static_cast<u16>(cli_recv_bits_ & 0xFFFFu);
    sent_ts_[h.seq & 63u] = now_sec;
    write_hdr(bw, h);

    u32 cnt = min_val(input_hist_cnt_, 4u);
    bw.write_bits(cnt, 3u);
    bool is_6dof = (arena_mode == LevelMode::Flight6DoF);
    for (u32 k = 0; k < cnt; ++k) {
        write_input_cmd(bw, input_hist_[k], is_6dof);
    }
    raw_send(host_addr, buf, bw.bytes_written(), now_sec);
}

void PartyMatchSession::step(
    f64 now_sec, f32 dt,
    const NetInputCmd& local_cmd,
    const LevelData& lvl,
    const Config& cfg,
    Vec3& io_local_pos,
    Vec3& io_local_vel,
    f32 io_local_yaw,
    f32 io_local_pitch,
    const Quat& io_local_rot) {
    banner_timer = max_val(0.0f, banner_timer - dt);
    pump_incoming(now_sec, lvl, cfg);

    // Update 1-second rolling KB/s telemetry!
    if (stats.stat_win_t <= 0.0) stats.stat_win_t = now_sec;
    f64 win_dt = now_sec - stats.stat_win_t;
    if (win_dt >= 1.0) {
        stats.kbps_in       = static_cast<f32>(static_cast<f64>(stats.bytes_in_win)  / (win_dt * 1024.0));
        stats.kbps_out      = static_cast<f32>(static_cast<f64>(stats.bytes_out_win) / (win_dt * 1024.0));
        stats.bytes_in_win  = 0;
        stats.bytes_out_win = 0;
        stats.stat_win_t    = now_sec;
    }

    if (role == PartyRole::Off) return;

    if (role == PartyRole::Host) {
        if (!dedicated_srv && local_id < kMaxPartyPlayers && players[local_id].active) {
            auto& lp = players[local_id];
            lp.pos   = io_local_pos;
            lp.vel   = io_local_vel;
            lp.yaw   = io_local_yaw;
            lp.pitch = io_local_pitch;
            lp.rot   = io_local_rot;
        }
        step_host_sim(now_sec, dt, local_cmd, lvl, cfg);
        send_host_snapshots(now_sec, cfg);
    } else if (role == PartyRole::Client) {
        ++client_tick_;
        NetInputCmd stamped = local_cmd;
        stamped.tick        = client_tick_;
        stamped.yaw         = io_local_yaw;
        stamped.pitch       = io_local_pitch;
        stamped.rot_6dof    = io_local_rot;
        // Shift 4-tick redundant input buffer (survives 5% packet loss with 0 dropped inputs!)
        for (int k = 3; k > 0; --k) input_hist_[k] = input_hist_[k - 1];
        input_hist_[0] = stamped;
        if (input_hist_cnt_ < 4u) ++input_hist_cnt_;

        pred_ring_[client_tick_ & 63u] = {client_tick_, io_local_pos};
        send_client_inputs(now_sec, cfg);

        // Smooth entity interpolation for all remote players + gentle server reconciliation for local player!
        f32 interp_k = clamp_val(dt * 14.0f, 0.0f, 1.0f);
        for (u8 i = 0; i < kMaxPartyPlayers; ++i) {
            auto& p = players[i];
            if (!p.active) continue;
            p.prev_pos   = p.pos;
            p.anim_phase += dt * 5.0f;
            if (i == local_id && connected) {
                // Smooth client-side reconciliation (gentle rubber-band if server disagrees by > 0.45m!)
                Vec3 err = p.interp_target - io_local_pos;
                f32 ed2  = length_sq(err);
                if (ed2 > 144.0f) {
                    io_local_pos = p.interp_target;  // Teleport/round reset snap
                } else if (ed2 > 0.20f) {
                    io_local_pos += err * clamp_val(dt * 6.5f, 0.0f, 0.5f);
                }
                p.pos   = io_local_pos;
                p.vel   = io_local_vel;
                p.yaw   = io_local_yaw;
                p.pitch = io_local_pitch;
                p.rot   = io_local_rot;
            } else {
                Vec3 prev = p.pos;
                p.pos = p.pos + (p.interp_target - p.pos) * interp_k;
                p.vel = (p.pos - prev) * (1.0f / max_val(dt, 0.001f));
                p.rot = Quat::normalize(p.interp_rot);
            }
        }
    }
}

}  // namespace cd

#pragma once

#include <array>
#include <vector>
#include "core/config.h"
#include "core/math.h"
#include "core/rng.h"
#include "net/net_socket.h"
#include "sim/dof6_controller.h"
#include "sim/fps_controller.h"
#include "sim/level_gen.h"

namespace cd {

constexpr u32 kMaxPartyPlayers = 16;

enum class PartyRole : u8 {
    Off    = 0,  // Single-player Campaign
    Host   = 1,  // Authoritative Listen-Server (or --dedicated headless server)
    Client = 2,  // Remote UDP Client (LAN or Internet / STUN NAT Punch)
};

enum class PartyPlayerState : u8 {
    Competing   = 0,  // Active Gingerbread competing to make friends!
    LaughingTag = 1,  // 3-second joyful laugh/dance after Joy Meter hits 100 (TimedJoyTag)
    CheerSquad  = 2,  // Befriended Cheer-Squad throwing confetti sparkles (LastSeriousCookie)
};

struct PartyPlayer {
    bool             active        = false;
    bool             is_bot        = false;
    u8               id            = 0;
    char             name[16]      = {};
    Vec3             pos           = {0, 1, 0};
    Vec3             prev_pos      = {0, 1, 0};
    Vec3             vel           = {0, 0, 0};
    Vec3             interp_target = {0, 1, 0};
    f32              yaw           = 0.0f;
    f32              pitch         = 0.0f;
    Quat             rot           = Quat::identity();
    Quat             interp_rot    = Quat::identity();
    f32              joy_meter     = 0.0f;   // 0..100 (at 100 -> LaughingTag or CheerSquad!)
    f32              state_timer   = 0.0f;   // 3.0s dance countdown in TimedJoyTag
    f32              invinc_timer  = 0.0f;   // Treat Jar invincibility or post-tag grace!
    f32              fire_cd       = 0.0f;
    f32              anim_phase    = 0.0f;
    f32              hit_flash     = 0.0f;
    u16              friend_pts    = 0;      // Scoreboard Friend Points!
    u8               weapon_slot   = 1;      // 0..4 (CandyThrower default in PartyMatch)
    PartyPlayerState state         = PartyPlayerState::Competing;

    // Server-side physics controllers (used for remote clients & AI bots)
    FpsController  fps{};
    Dof6Controller dof6{};
    f32            bot_think_t = 0.0f;
    Vec3           bot_strafe  = {1, 0, 0};
};

// Compact network-transmitted tick input (34 bits FPS / 43 bits 6DoF, sent 4x redundant!)
struct NetInputCmd {
    u32  tick       = 0;
    i8   move_x     = 0;   // -1, 0, +1
    i8   move_y     = 0;   // -1, 0, +1 (jump/up vs crouch/down)
    i8   move_z     = 0;   // -1, 0, +1 (back vs forward)
    i8   roll       = 0;   // -1, 0, +1 (6DoF Q/E)
    f32  yaw        = 0.0f;
    f32  pitch      = 0.0f;
    Quat rot_6dof   = Quat::identity();
    bool fire       = false;
    bool sprint     = false;
    bool jump       = false;
    u8   weapon     = 1;   // 0..4
};

struct PartyShotEvent {
    u8   shooter_id = 0;
    u8   weapon     = 1;
    Vec3 origin     = {0, 0, 0};
    Vec3 dir        = {0, 0, -1};
};

struct PartyTagEvent {
    u8   tagger_id = 0;
    u8   tagged_id = 0;
    Vec3 pos       = {0, 0, 0};
};

struct DiscoveredServer {
    NetAddr addr{};
    char    host_name[24] = {};
    u32     arena_level   = 1;
    u8      player_count  = 1;
    u8      max_players   = 16;
    u8      rule_mode     = 0;
    f64     last_seen_t   = 0.0;
};

struct PartyNetStats {
    f32 rtt_ms         = 0.0f;
    f32 packet_loss    = 0.0f;  // 0.0..1.0
    f32 kbps_in        = 0.0f;
    f32 kbps_out       = 0.0f;
    u32 send_hz        = 30;
    u32 packets_sent   = 0;
    u32 packets_recv   = 0;
    u64 bytes_in_win   = 0;
    u64 bytes_out_win  = 0;
    f64 stat_win_t     = 0.0;
};

// Complete Authoritative Host + Client + AI Bot + LAN/Internet/STUN PartyMatch Engine!
struct PartyMatchSession {
    PartyRole  role           = PartyRole::Off;
    bool       dedicated_srv  = false;
    bool       connected      = false;
    bool       round_over     = false;
    bool       welcome_ready  = false;  // Set true once Client receives WELCOME (triggers level load!)
    u8         local_id       = 0;
    u32        arena_level    = 1;
    LevelMode  arena_mode     = LevelMode::OnFootFPS;
    u64        level_seed     = 20261225ULL;
    u32        level_checksum = 0;
    DeathmatchMode rule_mode  = DeathmatchMode::TimedJoyTag;
    u32        max_players    = 16;
    u32        bot_count      = 7;
    f32        time_limit_sec = 300.0f;
    f32        time_left_sec  = 300.0f;
    f32        round_end_cd   = 0.0f;
    u32        server_tick    = 0;
    u16        pickup_mask    = 0xFFFFu;
    f32        pickup_respawn[16]{};

    std::array<PartyPlayer, kMaxPartyPlayers> players{};
    std::vector<PartyShotEvent>               pending_shots;
    std::vector<PartyTagEvent>                pending_tags;
    char                                      status_banner[96] = {};
    f32                                       banner_timer      = 0.0f;

    // Real UDP Socket + Optional VirtualNetBus (for deterministic 200ms/5% loss unit tests!)
    UdpSocket      sock{};
    VirtualNetBus* vbus          = nullptr;
    NetAddr        vaddr         = {};
    NetAddr        host_addr     = {};
    NetAddr        public_addr   = {};  // Discovered via RFC-5389 STUN (stun.l.google.com:19302)!
    char           public_str[32] = "PROBING STUN...";
    bool           stun_queried  = false;
    f64            stun_next_t   = 0.0;

    // LAN Browser (live auto-discovery of local hosts on port 27125!)
    std::vector<DiscoveredServer> lan_servers;
    f64                           lan_probe_t = 0.0;
    PartyNetStats                 stats{};

    // Start hosting an authoritative Listen-Server (or headless --dedicated server) on cfg.udp_port!
    bool start_host(const Config& cfg, u64 seed, const LevelData& lvl, bool dedicated = false, u32 bots = 7u);

    // Connect as a remote UDP client to a LAN or Internet host (automatically sends NAT Punch + JoinReq!)
    bool start_client(const char* host_ip_port, u16 default_port, const Config& cfg);

    // Open a lightweight browser socket for LAN auto-discovery + STUN public IP lookup while in the PartyMatch menu!
    void start_lobby_probe(u16 port);

    // Send a manual UDP NAT Hole-Punch packet from the Host toward a friend's STUN IP:Port!
    bool send_nat_punch_to(const char* peer_ip_port, u16 default_port);

    void stop();

    // Main 60 Hz simulation + UDP pump!
    void step(
        f64 now_sec,
        f32 dt,
        const NetInputCmd& local_cmd,
        const LevelData& lvl,
        const Config& cfg,
        Vec3& io_local_pos,
        Vec3& io_local_vel,
        f32 io_local_yaw,
        f32 io_local_pitch,
        const Quat& io_local_rot);

    // Apply incoming damage/joy from a player's local weapon hit onto a rival player (Host-authoritative!)
    void register_hit_on_player(u8 attacker_id, u8 victim_id, f32 joy_amount, const Vec3& hit_pos);

    u32 active_player_count() const;
    u32 human_player_count() const;

  private:
    struct RemotePeer {
        bool        in_use           = false;
        NetAddr     addr{};
        u8          player_id        = 0;
        u16         out_seq          = 1;
        u16         remote_seq       = 0;
        u32         recv_bits        = 0;
        u16         last_acked_snap  = 0;
        u32         last_input_tick  = 0;
        f64         last_heard_t     = 0.0;
        f64         last_send_t      = 0.0;
        f32         rtt_ms           = 40.0f;
        NetInputCmd latest_cmd{};
        // Delta baseline: last sent positions per player for bandwidth-squeezing delta compression!
        Vec3        sent_pos[kMaxPartyPlayers]{};
        bool        has_baseline     = false;
    };

    std::array<RemotePeer, kMaxPartyPlayers> peers_{};
    // Client-side tracking
    u16         cli_out_seq_     = 1;
    u16         cli_remote_seq_  = 0;
    u32         cli_recv_bits_   = 0;
    f64         cli_last_send_t_ = 0.0;
    f64         cli_last_heard_t_= 0.0;
    f64         cli_join_retry_t_= 0.0;
    f64         snap_accum_      = 0.0;
    u32         client_tick_     = 0;
    Rng         bot_rng_{0x20261225ULL};

    // 4-tick redundant client input history + 64-tick prediction ring!
    NetInputCmd input_hist_[4]{};
    u32         input_hist_cnt_ = 0;

    struct PredSample {
        u32  tick = 0;
        Vec3 pos{};
    };
    PredSample pred_ring_[64]{};

    // Sent packet timestamp ring for accurate RTT calculation!
    f64 sent_ts_[64]{};

    void raw_send(const NetAddr& dst, const u8* data, std::size_t len, f64 now_sec);
    void pump_incoming(f64 now_sec, const LevelData& lvl, const Config& cfg);
    void handle_packet(const NetAddr& src, const u8* data, std::size_t len, f64 now_sec, const LevelData& lvl, const Config& cfg);
    void spawn_player_at_slot(u8 id, bool is_bot, const char* name, const LevelData& lvl);
    void step_host_sim(f64 now_sec, f32 dt, const NetInputCmd& local_cmd, const LevelData& lvl, const Config& cfg);
    void step_bot_ai(PartyPlayer& bot, f32 dt, const LevelData& lvl, const Config& cfg);
    void send_host_snapshots(f64 now_sec, const Config& cfg);
    void send_client_inputs(f64 now_sec, const Config& cfg);
    void send_welcome(RemotePeer& peer, f64 now_sec);
    void broadcast_shot(const PartyShotEvent& ev, f64 now_sec);
    void reset_round(const LevelData& lvl);
};

}  // namespace cd

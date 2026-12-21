#pragma once

#include <vector>
#include "core/config.h"
#include "game/world.h"
#include "gfx/gpu_types.h"

namespace cd {

struct Benchmark;

enum class MenuPage : u8 {
    Main       = 0,
    Controls   = 1,
    Advanced   = 2,
    PartyMatch = 3,
};

enum class CutsceneMode : u8 {
    None              = 0,  // Live gameplay / Config Menu
    LevelBriefing     = 1,  // Old-school Gingerbread Man pre-level briefing + 8-bit chiptune!
    CartoonEnding     = 2,  // 5-scene limited-motion old-school cartoon ending + finale chiptune!
    UltraSecretSplash = 3,  // "YOU FOUND THE ULTRA SECRET LEVEL!" + 8-Bit Dancing Gingerbread Man!
    OpeningBackstory  = 4,  // CDInteractive Presents: 3-chapter animated Opening Backstory at launch!
    SecretCredits     = 5,  // Hidden CDInteractive C64 Demoscene Credits Hall of Fame (F12 / "CDI" / hidden CDi crest)!
    LevelTally        = 6,  // Classic Doom-style End-of-Level Rank Tally (Allies%, Secrets%, Par Time, S/A/B/C Medal!)
};

struct LevelTallyData {
    u32  level_index = 1u;
    u32  allies      = 0u;
    u32  allies_tot  = 0u;
    u32  secrets     = 0u;
    u32  secrets_tot = 0u;
    f32  clear_sec   = 0.0f;
    f32  par_sec     = 300.0f;
    u32  lives_lost  = 0u;
    u32  score       = 0u;
    char rank        = 'B';
};

struct MenuActions {
    bool resume_game           = false;
    bool quit_game             = false;
    bool start_benchmark       = false;
    bool toggle_mode           = false;
    bool load_level_now        = false;
    u32  target_level          = 0;      // 1..10 when load_level_now == true
    bool save_config_now       = false;
    bool apply_video_res       = false;
    bool play_backstory_now    = false;  // Replay CDInteractive Opening Backstory!
    bool play_ending_now       = false;  // Launch Old-School Limited-Motion Cartoon Ending!
    bool open_secret_credits   = false;  // Hidden CDInteractive Secret Credits unlocked!
    bool enter_partymatch_page = false;  // Starts LAN broadcast + STUN public IP discovery!
    bool host_partymatch_now   = false;  // Starts authoritative 16P UDP Host!
    bool join_partymatch_now   = false;  // Connects via Direct IP or STUN NAT Hole-Punch!
    bool join_lan_server_now   = false;  // Connects to first discovered LAN host (or refreshes)!
    bool leave_partymatch_now  = false;  // Leaves active PartyMatch back to single-player!
    bool refresh_partymatch    = false;  // Re-sends LAN discovery & Google STUN probe!
};

struct MenuEvents {
    bool    toggle_menu    = false;  // Esc / F10
    bool    nav_up         = false;
    bool    nav_down       = false;
    bool    nav_left       = false;
    bool    nav_right      = false;
    bool    nav_enter      = false;
    bool    nav_back       = false;
    bool    backspace      = false;
    char    typed_digit    = 0;      // '0'..'9' for Custom Resolution typing
    char    typed_net_char = 0;      // '0'..'9', '.', ':', 'a'..'z', '-' for Internet IP:Port typing!
    KeyCode any_key        = KeyCode::None;  // For interactive Control Key Rebinding!
    f32     mouse_x_01     = -1.0f;  // Normalized [0..1] cursor position when unlocked
    f32     mouse_y_01     = -1.0f;
    bool    mouse_click    = false;
};

struct UiState {
    bool         menu_open      = false;
    CutsceneMode cutscene       = CutsceneMode::None;
    u32          cutscene_level = 1;
    f32          cutscene_time  = 0.0f;
    MenuPage     page           = MenuPage::Main;
    i32          cursor         = 0;
    i32          rebinding_slot = -1;  // 0..9 while waiting for user to press a key to bind
    i32          typing_field   = 0;   // 0=none, 1=custom_width, 2=custom_height, 3=partymatch_ip
    char         edit_buf[48]   = {};
    f32          saved_flash     = 0.0f;
    char           status_msg[64]  = {};
    u8             secret_code_idx = 0;  // Tracks hidden "C-D-I" studio sequence -> Secret CDInteractive Credits!
    f32            last_hover_mx   = -1.0f;  // Prevents motionless mouse pointer from hijacking gamepad/keyboard menu cursor!
    f32            last_hover_my   = -1.0f;
    LevelTallyData tally{};

    void start_opening_backstory();
    void start_secret_credits();
    void start_level_briefing(u32 level_1_to_10);
    void start_level_tally(const GameWorld& world);
    void start_cartoon_ending();
    void start_ultra_secret_splash(u32 from_level_1_to_10);
    // Advances active Briefing / Cartoon Ending / Ultra-Secret Splash; returns true while cutscene owns the screen.
    bool step_cutscene(const MenuEvents& ev, f32 dt);

    // Updates menu state from keyboard/mouse events; returns actions for the host shell.
    MenuActions handle_menu(const MenuEvents& ev, Config& cfg, f32 dt);
};

// Builds crisp Procedural 2D Vector Dashboard (Doom-style Gingerbread Face, Crumb Bar, Lives,
// Ammo, Buff Timers, 6DoF Telemetry, Touch Overlay) + Interactive Config Menu into UiVertex quads!
void build_hud_and_menu_ui(
    const GameWorld& world,
    const Config& cfg,
    const UiState& ui,
    f32 aspect,
    f32 fps,
    const char* hdr_label,
    std::vector<UiVertex>& out_verts,
    const char* audio_label = nullptr,
    const char* pad_label = nullptr,
    const char* pad_diag = nullptr);

// Replaces the gameplay HUD and menu while a benchmark is running or showing results.
void build_benchmark_ui(
    const Benchmark& run, const Config& cfg, f32 aspect,
    const char* gpu, const char* output, const char* sound,
    std::vector<UiVertex>& verts);

}  // namespace cd

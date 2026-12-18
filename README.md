# CDInteractive — Christmas Dreams

> **Download & Play Now (Windows x64 & Native Apple Silicon M1/M2/M3/M4 Mac):**  
> 👉 **[Download Latest Builds (Releases Page)](https://github.com/fjhuerta-67/christmas-dreams/releases/latest)**  
> * **Windows x64 (16P Internet/LAN UDP + Vulkan HDR10 + Adaptive Dolby Atmos 7.1.4 + XInput/PS5/PS4/Switch Pads):** `ChristmasDreams.exe` (`< 720 KB`, zero external DLLs)  
> * **macOS Apple Silicon (16P Internet/LAN UDP + Native Metal EDR/HDR + CoreAudio 32f + Apple GameController):** `ChristmasDreams-macos-arm64.zip` → unzip `ChristmasDreams.app` *(first launch: `xattr -dr com.apple.quarantine ~/Downloads/ChristmasDreams.app && open ~/Downloads/ChristmasDreams.app`)*

> **A 100% procedural Toy-Story CGI × C64/Amiga demoscene 3D holiday adventure under 1 MB** — created by **CDInteractive** (Designer: **Javier Huerta**, Developer: **Antigravity**, Special Thanks: **Arturo Garza**).

## Highlights (Milestone 2 — Real 16-Player Internet & LAN Multiplayer!)
* **Real 16-Player Internet & LAN UDP PartyMatch (`Esc → 4. PartyMatch Setup`, Mac ↔ PC Cross-Play!):**
  * **LAN Auto-Discovery:** Host on UDP `27125`; friends on the same Wi-Fi automatically see your server and click **JOIN LAN**!
  * **Play Over the Internet (STUN Public IP + NAT Hole-Punching):** Built-in **RFC-5389 STUN** (`stun.l.google.com:19302`) shows your Public Internet `IP:PORT` right inside the PartyMatch menu and `Tab` scoreboard, with simultaneous UDP NAT hole-punching and **built-in `--dedicated` headless cloud server mode** (`ChristmasDreams --dedicated --level 1 --port 27125 --bots 7`).
  * **Slow-Network Protocol (`< 10–15 KB/s` at 16 Players):** 29-bit Smallest-Three 6DoF Quaternions, 4× redundant inputs, adaptive `30 Hz → 20 Hz` delta snapshots, playable at **200 ms ping & 5% packet loss**, plus up to **15 Smart AI Gingerbread Bots**!
* **Sealed Exit Sanctums, Key Succession Chains & True Campaign Progression:** Every FPS level (including L1!) guards its Exit Gate inside a roofed **Sealed Exit Sanctum** behind a **Red → Blue → Gold Key Chain** and Sanctum Guardians / Bosses, unlocking levels `L1 → L10` progressively (with password-protected **Dev Mode** in `Esc → Main Menu`)!
* **6-Scene Cartoon Ending + Crispy Pixar Cinema Graphics (`Esc → Advanced`):** Includes the brand-new **Gingerbread Man Flying on Santa's Reindeer** ending scene, hardware **`Texture2DArray`** with 8-level **Toksvig mipmaps**, live **Bilinear / Trilinear / 16× Anisotropic Filtering**, perceptual HDR **FXAA**, **RCAS sharpening**, and **75%–200% SSAA Supersampling**!
* **CDInteractive Opening Backstory + Hidden Secret Credits Hall of Fame:** 3-chapter animated storybook intro at launch, plus a hidden C64 demoscene credits Easter egg!
* **10 Distinct Mega-Maps (Strict Separation):**
  * **7 Classic Doom/Wolfenstein/Duke 3D Multi-Story FPS Strongholds (`L1, L2, L4, L6, L7, L9, L10`)** with silky zero-jump 16-step guardrailed stairs, populated sniper rooftops/balconies, sheltered vestibules, findable Bubble-Blower Jetpacks, and **Ultra-Secret Pac-Man Candy Mazes**.
  * **3 Pure-6DoF *Descent* 3D Voxel Tunnel Networks (`L3, L5, L8`)** riding your befriended **Giant Pterodactyl** (zero auto-level default!) with 4-story vertical shafts and locked iris bulkheads.
* **Progressive 3D Character Armor Tiers & Tactical 5-Weapon Friendship Arsenal:** Tin Plate (`L3–L5`), Glacial Ice Mail (`L6–L8`), and Royal Golden Plate (`L9–L10`) — break armor tiers with Quiet Flute `[1]`, CandyThrower `[2]`, Party Popper `[3]`, Confetti Grenade Launcher `[4]`, and Whipped Cream BFG `[5]`.
* **Expanded Bonus Power-Ups:** Treat Jar Invincibility, Super Hot Cocoa, **Frost Shield Bell (+60 Cyan Overshield)**, **Rapid-Fire Candy Clock (2.1×)**, **Spring Boots Box (1.62× Super-Jump)**, and **North Star Magnet Charm (13.5m pull + 2× score)**.
* **7 Reality-Bending Visual+Audio FX Modes (`F4`) & Adaptive 40–60 Hz Home-Theater Atmos:** 8-Bit, Classic CRT/RGB (pink noise), Hallucination (360° circling Doppler swooshes), Elf DJ Disco, Blizzard Snowstorm, 1940s Holiday Noir, and Flat 2D Comic Mode — plus live 40–60 Hz LFE heartbeat & danger tension!

### Controls (Keyboard/Mouse + Universal PC/Mac Gamepad)
| Action | Keyboard / Mouse | PC (Xbox/PS5/PS4/Switch) & Mac Gamepad |
| :--- | :--- | :--- |
| Move / Look | `W A S D` / Mouse | Left Stick / Right Stick |
| Fire / Scope Zoom | `LMB` / `RMB` (or `Z`) | `RT (R2)` / `LT (L2)` (`R3` zoom step) |
| Switch Unlocked Weapon | **Scroll Wheel** or `1–5` | `LB / RB` (FPS), `Y`, or D-Pad `L/R` |
| Jump / Bubble Jetpack | `Space` (or `J` mid-air) | `A (Cross)` (hold mid-air for Jetpack) |
| Crouch / 6DoF Descend | `Ctrl` or `C` | `B (Circle)` |
| 6DoF Barrel Roll | `Q / E` | `LB / RB` (6DoF) |
| Sprint / Boost | `Shift` | `L3` |
| 1st/3rd Person • Automap • Cycle 7 FX | `V` • `M` • `F4` (`F5–F8`) | `X` • `Back` • D-Pad `Up` |
| Fullscreen • Levels • Config Menu | `F11`/`Alt+Enter` • `[` `]` • `Esc` | `Start (Options)` Menu |

---

## Building & Testing

### 1. Automatic Windows `.exe` Builds via GitHub Actions CI (Zero Local Cross-Compiler!)
Push this repository to GitHub — [`.github/workflows/ci.yml`](.github/workflows/ci.yml) automatically:
1. Compiles and runs all headless C++20 core unit tests on **Linux (`ubuntu-latest`)**.
2. Compiles `shaders/m0_greybox.slang` → SPIR-V via official **Slang**, builds size-optimized **`ChristmasDreams.exe`** on **Windows (`windows-latest`)**, enforces the **≤ 150 KB** M0 byte budget, runs Windows unit tests, and uploads **`ChristmasDreams-win64-M0`** as a downloadable build artifact ready to run on your Windows RTX 4070 PC!

### 2. Local Linux Headless Core Tests (`g++`)
```bash
g++ -std=c++20 -Os -fno-exceptions -fno-rtti -Wall -Wextra -Isrc \
  src/core/config.cpp src/sim/collision.cpp src/sim/level_gen.cpp \
  src/sim/fps_controller.cpp src/sim/dof6_controller.cpp src/game/world.cpp \
  tests/test_m0_core.cpp -o build/test_m0_core && ./build/test_m0_core
```

### 3. Local Windows Build (MSVC + Slang)
Run `build_win.bat` from a Visual Studio x64 Developer Command Prompt (or use CMake).

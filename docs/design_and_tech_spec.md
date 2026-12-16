# Living Game & Technical Design Spec: Christmas Dreams

> [!NOTE]
> **Status:** **ALL SPECS LOCKED (v1.0) — READY FOR MILESTONE 0!** Master Architecture & M0 Plan (this doc), [M1 Graphics & Art Direction](./m1_graphics_spec.md), [M2 UDP Netcode & 16-Player Deathmatch](./m2_netcode_spec.md), [M3 Hi-Fi Spherical Audio](./m3_audio_spec.md), and [M4 Campaign Bible & Santa Final Boss](./m4_campaign_spec.md) are all approved and locked.

---

## 1. Vision & Hard Engineering Budgets

Build the **lightest, fastest, most portable photorealistic 3D shooter ever** — fusing old-school **Doom / Duke Nukem** velocity and attitude with **Descent** pure-6DoF flight inside a joyful, non-violent **ChristmasLand** world, engineered with hardcore demoscene discipline.

| Dimension | Hard Target | Strategy |
| :--- | :--- | :--- |
| **Total Size Budget** | **≤ 1 MB (1,024 KB)** *(executable + all procedural recipes)* | Zero pre-baked textures, meshes, or audio files. Load-time GPU/CPU procedural synthesis. |
| **Visual Pipeline** | **HDR10 Linear 16-bit** (`RGBA16F` → ST.2084 PQ / Rec.2020) | Procedural 2K/4K PBR materials (albedo, normal, roughness, metallic, SSS), anamorphic HDR lens flares, **Adaptive Hybrid Raytracing**. |
| **Performance** | **120+ FPS** at 1080p on integrated GPUs; **240+ FPS** on discrete GPUs | Load-time procedural baking (1–2s launch) + lean runtime rendering. |
| **Audio** | **True 3D Spherical Audio + Open HRTF Binaural** | Built-in compact HRTF filter bank (~20 KB) + procedural synth SFX/music + optional OS Spatial Audio (Atmos) passthrough. |
| **Networking** | **Raw UDP**, playable at **< 20 KB/s, 200 ms ping, 5% packet loss** | Seed-based zero-download maps (8-byte seed), bit-packed delta snapshots (~20–40 bytes/player), prediction & lag compensation. |
| **Portability** | **Pure Native** (Windows, Linux, macOS) | Dynamically loaded GPU/OS APIs (0 bytes of bundled runtime frameworks). |

---

## 2. Game Design: Story, World & Mechanics

### Premise & Protagonist
* **Hero:** A brave **Gingerbread Man** starting at the **Border of the North Pole**.
* **Conflict:** Everyone in ChristmasLand wants to **eat you**, but you want to **make friends**!
* **Ultimate Goal:** Journey across ChristmasLand, gather the pieces of the **Map to the North Pole**, and reach **Santa (Final Boss)** to convince him you are a nice Gingerbread Man.
* **Non-Violent Core Rule:** **Nobody dies.** Instead of health bars, every hungry creature has a **Friendship / Joy Meter**. Filling it turns them from a hungry chaser into a cheerful **ally** who stops trying to eat you (and celebrates or distracts other hungry foes).

### Strict Level Separation (Never Mixed)
Movement modes are **strictly separated by level** so each mode has tailored level geometry, pacing, and controls:

1. **On-Foot Classic FPS Levels** *(Doom / Duke Nukem feel)*
   * **Movement:** Fast grounded horizontal motion, tight strafing, snappy turns, ledges/elevators, secret alcoves — rendered in hyper-sharp photorealistic 3D.
   * **Hungry Foes:** **Candy Canes**, **Elves**, **Reindeer**, **Penguins**, and **Polar Bears** chasing you for a bite.
   * **Level 2 Pivotal Event:** You meet and **befriend a huge Pterodactyl**, unlocking your aerial companion for the flight levels!
   * **Climax:** **Santa (Final Boss)** — multi-phase friendship showdown at the North Pole Workshop.

2. **Pure 6DoF Flight Levels** *(Descent feel)*
   * **Movement:** Full 6 Degrees of Freedom (pitch, yaw, roll + 3-axis thrust/strafe) riding your befriended **giant Pterodactyl** through soaring aurora skies, ice canyons, and crystalline caverns.
   * **Objective:** Evade (and pacify/distract) **nasty hungry birds** trying to eat you mid-air while hunting down **pieces of the Map to the North Pole**.

### The Friendship Arsenal
| Slot | Weapon | Role | Procedural Visual & Audio Signature |
| :--- | :--- | :--- | :--- |
| **1** | **Christmas Flute** | Charm / short-to-mid aura & rhythmic beams | Real-time procedural woodwind/chime Christmas melodies in 3D HRTF + glowing HDR musical ribbons & sparkles. |
| **2** | **CandyThrower** | Rapid-fire workhorse (chaingun/shotgun feel) | Glossy procedural peppermints & gumdrops with crisp raytraced specular glints + crunchy pop synths. |
| **3** | **Party Popper** | Crowd-control burst that makes everyone laugh | Explosive procedural confetti/streamer burst + comical party-horn/laughter synths that stop hungry mobs in their tracks. |
| **4** | **Whipped Cream Launcher** | Ultimate BFG-tier friendship cannon | Heavy pressurized stream of glossy, subsurface-scattered HDR whipped cream that blankets foes, making everyone laugh and instantly become your friend. |

### Game Modes
* **Single-Player Campaign:** Border of the North Pole → On-Foot FPS Levels (L1, L2 Pterodactyl Befriending) → Dedicated 6DoF Pterodactyl Map-Piece Levels → North Pole Gauntlet → **Santa Final Boss**.
  * **Win Condition:** Turn hungry enemies into allies and reach Santa to convince him you are a nice Gingerbread Man.
* **Deathmatch Mode ("Everyone Wins" — Up to 16 Players):** Online UDP multiplayer with strictly separate playlists/arenas for **On-Foot FPS** and **Pure 6DoF Flight**, tunable via **Config Options** (`config.ini` + in-game menu).
  * **Default Mode (`Timed Joy-Tag`):** Filling a rival's Joy Meter triggers a 3-second laugh/dance (`+1 Friend Point`) before hopping right back into nonstop classic-FPS/6DoF action; round ends in an **"Everyone Wins!"** celebration.
  * **Config-Selectable Mode (`Last Serious Cookie`):** Befriended rivals stay active in **Cheer Mode** laughing and tossing harmless confetti until only 1 serious Gingerbread Man remains — everyone ends up friends laughing together!

---

## 3. Technical Architecture & Stack Selection

### Why Pure Native Is Best (and Why ≤ 1 MB Is Realistic)
Demoscene productions like *.kkrieger* shipped a complete 3D FPS in **96 KB**, and modern 64 KB intros routinely render raytraced PBR scenes with volumetric lighting and synth music. With a **1,024 KB (1 MB)** budget — over **10×** the classic 96 KB ceiling — we can write clean, readable, maintainable systems code while still achieving hardcore demoscene size.

**Frameworks to Avoid:** Unreal, Unity, Godot, Bevy, static SDL3, and OpenAL Soft all blow past 1 MB on runtime overhead alone.

### Multi-Platform Expansion Strategy (Windows, Xbox, Android, Linux, macOS)

To run on **Windows (RTX 4070), Android, Xbox Series X|S, Linux/Steam Deck, and macOS** while preserving the **≤ 1 MB** budget, **HDR10**, **Raytracing**, **Open HRTF**, and **UDP**, we enforce a strict **90 / 10 Core-vs-Shell Split**:

* **90% Portable Core (`src/core/`, `src/sim/`, `src/procgen/`, `src/audio_dsp/`, `src/net_codec/`, `src/game/`):** Zero OS or GPU includes. Pure C++20 math, fixed-step FPS & 6DoF physics, procedural recipes, Open HRTF DSP mixer, AI, weapons, and UDP packet codec. Compiles identically everywhere (including headless unit tests on Linux right now).
* **Single-Source Shaders (`Slang` or `HLSL`):** Write procedural PBR compute generators, HDR10 tonemapper, lens flares, and Ray Query / SDF raytracer **once** — compile to **SPIR-V** (Vulkan), **DXIL** (DirectX 12), and **MSL** (Metal) at build time.
* **10% Thin Platform Shells (4 tiny HALs — ~300–600 LOC per target):**

| Target Platform | Graphics Backend | Hardware RT | HDR10 / Spatial Audio | UDP | Size Feasibility |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Windows PC (RTX 4070)** | Vulkan *or* DX12 | `VK_KHR_ray_query` / DXR | HDR10 + Windows Spatial (Atmos) + Open HRTF | Winsock2 | **≤ 1 MB `.exe`** |
| **Android (Phones / Quest / Handhelds)** | Vulkan (NDK) | `VK_KHR_ray_query` (Snapdragon 8 Gen2+) + SDF fallback | HDR10 + AAudio + Open HRTF | POSIX UDP | **≤ 1 MB `.apk`** |
| **Xbox Series X\|S (Dev Mode / GDK)** | **DirectX 12** *(Xbox does not support Vulkan)* | Hardware DXR (`RayQuery`) | **HDR10 + Dolby Vision + Dolby Atmos!** | Winsock2 | **≤ 1 MB binary** *(small UWP/GDK manifest wrapper)* |
| **Linux / Steam Deck** | Vulkan | `VK_KHR_ray_query` (RDNA2+/RTX) + SDF fallback | Wayland/Gamescope HDR10 + PipeWire + Open HRTF | POSIX UDP | **≤ 1 MB ELF** |
| **macOS / iOS** | Native Metal *(avoids multi-MB MoltenVK)* | Metal RT (M3+/A17 Pro) + SDF fallback | Native EDR/HDR10 + CoreAudio + Open HRTF | POSIX UDP | **≤ 1 MB app** |

> [!TIP]
> **Key Strategic Fork — Vulkan-First vs. DX12-First:**
> * **Vulkan-First (Best for Windows + Linux + Steam Deck + Android):** One graphics backend immediately covers 4 platforms (including Android phones & RTX 4070!). Add a thin **DX12** shell later for Xbox Series X|S, reusing 100% of the same Slang/HLSL shaders.
> * **DX12-First (Best for Windows + Xbox + Dolby Vision/Atmos):** Windows RTX 4070 and Xbox Series X|S share **100% of the exact same renderer**, unlocking **native Dolby Vision + Dolby Atmos** right away. Add a thin **Vulkan** shell later for Linux & Android.
> * *(Why not WebGPU/WASM or `wgpu`/SDL3?)* WebGPU runs everywhere (even Xbox Edge) with zero installs, **but** loses raw UDP (needs WebRTC + signaling server), hardware Ray Query, and native Atmos; `wgpu`/SDL3 adds ~2–6 MB of runtime overhead, breaking the ≤ 1 MB target.

### Solving "No Local Windows Cross-Compiler" (3 Clean Build Options)
You do **not** need a local Windows cross-compiler on Linux to develop this cleanly:
1. **Free Cloud CI (GitHub Actions — Recommended for C++20):** Push your repo to GitHub; free `windows-latest` (MSVC + DX12 + Vulkan SDK), `ubuntu-latest`, `macos-latest`, and Android NDK runners automatically compile and attach your **≤ 1 MB** `.exe`, `.apk`, and Linux builds on every commit (~30s). Zero local cross-compiler setup!
2. **Build Directly on Your Windows RTX 4070 PC:** Free Visual Studio Build Tools + Vulkan/Windows SDK gives 1-second local compiles plus live RTX 4070 GPU profiling (RenderDoc / NVIDIA Nsight).
3. **Switch Toolchain to `Zig` (`zig cc` / Zig language):** A single self-contained compiler (~50 MB) that cross-compiles C++20 (or pure Zig) straight to **Windows `.exe`, Linux, macOS, and Android `.so`** from any OS with one command — no MinGW or Visual Studio required (only Xbox GDK/UWP later requires Windows MSVC).

### The 5 Core Subsystems

1. **Procedural Asset Engine (Load-Time Synthesis)**
   * **GPU Compute Texture Graphs:** Generates 2K/4K Albedo, Normal, Roughness, Metallic, and Subsurface Scattering (SSS) maps at launch (~1–2s). ChristmasLand surfaces (crispy gingerbread, glossy candy-cane enamel, sparkling powder snow, shiny ornaments, fluffy whipped cream, iridescent ice) are mathematically ideal for procedural PBR!
   * **Procedural Geometry (SDF / CSG → Meshes):** Compact signed-distance & parametric recipes tessellated at load time into crisp LOD meshes for levels, weapons, Gingerbread hero, Candy Canes, Elves, Reindeer, Penguins, Polar Bears, Giant Pterodactyl, Nasty Birds, and Santa.
   * **Procedural Synth Engine:** Subtractive/FM/physical-modeling synthesizer for the Christmas Flute melodies, candy pops, whipped cream foam whoosh, Pterodactyl wingbeats, and festive soundtrack.

2. **HDR10 & Adaptive Hybrid Raytracing Renderer**
   * **Linear 16-bit HDR Pipeline:** All lighting computed in linear `RGBA16F` with wide-gamut Rec.2020 color, high-luminance emissive fairy lights/aurora/candy speculars, **physically inspired anamorphic HDR lens flares & bloom**, and **AgX / ACES → ST.2084 PQ (HDR10)** output (with automatic SDR fallback if no HDR display is attached).
   * **Adaptive Hybrid Raytracing:** Fast rasterized primary visibility (for 120–240 FPS razor-sharp silhouettes) paired with **real-time raytraced shadows, glossy ice/candy reflections, and diffuse GI**:
     * *Tier 1 (RT-capable GPUs):* Hardware **Vulkan Ray Query (`VK_KHR_ray_query`)** directly in shading/compute passes.
     * *Tier 2 (Integrated / non-RT GPUs):* **Procedural SDF + Screen-Space Raytracing** fallback (shares the exact same procedural world math, keeping 120+ FPS everywhere!).

3. **Dual-Mode Deterministic Physics & Movement Core**
   * Fixed-timestep simulation (e.g., 120 Hz) with two cleanly separated controllers:
     * **On-Foot FPS Controller:** High-speed Doom/Duke acceleration, air-control, crisp collision sliding.
     * **Pure 6DoF Flight Controller:** Full quaternion orientation (no gimbal lock), 6-axis thruster impulses, subtle optional auto-leveling toggle, and smooth Pterodactyl flight inertia.

4. **3D Spherical Open-HRTF Audio Engine**
   * Full elevation + azimuth spherical spatialization (critical for hearing nasty birds above/below you in 6DoF!).
   * Compact parametric/spherical-harmonic **Open HRTF** (derived from KEMAR/MIT public datasets, ~15–25 KB) for pinpoint headphone binaural localization, plus optional OS spatial object passthrough when Dolby Atmos is enabled.

5. **Low-Bandwidth UDP Netcode**
   * **Zero-Download Maps:** Server sends an **8-byte level seed** + mode ID; clients synthesize the identical level locally.
   * **Bit-Packed Delta Snapshots:** Quantized positions + smallest-three quaternion compression for 6DoF (~20–40 bytes per player update; < 15 KB/s for 8-player deathmatch at 30–60 Hz).
   * **Lag Resilience:** Client-side prediction, server reconciliation, entity interpolation, and server-side rewind lag compensation so shots feel instant even at 200 ms ping and 5% packet loss.

### Projected ≤ 1 MB Byte Budget
| Subsystem | Target Size (Uncompressed) |
| :--- | ---: |
| Engine core, math, dual physics (FPS + 6DoF) | ~80 KB |
| Thin OS shim (Window, Input, Audio I/O, UDP) | ~60 KB |
| Vulkan + HDR10 + Hybrid Raytracing renderer & SPIR-V shaders | ~150 KB |
| Procedural PBR textures, character & world recipes | ~200 KB |
| 3D Spherical Open-HRTF mixer + procedural synth/music | ~80 KB |
| Gameplay, Friendship/Ally AI, 4 weapons, UDP netcode | ~150 KB |
| Level seeds, vector UI font, HUD & metadata | ~50 KB |
| **Projected Total** | **~770 KB** *(~250 KB headroom under 1,024 KB)* |

---

## 4. Risk-Killing Milestone Roadmap

| Milestone | Goal | Exit Criteria (Definition of Done) |
| :--- | :--- | :--- |
| **M0 — Greybox Movement Toys** | Prove core feel & binary size discipline first. | Two separate untextured levels: (1) On-Foot FPS corridor test, (2) Pure 6DoF flight canyon test. **240+ FPS**, zero motion-sickness glitches, executable **< 150 KB**. |
| **M1 — Procedural Photorealism, HDR10 & Hybrid RT** | Prove hyper-sharp procedural visuals + HDR10 + raytracing at speed. | Load-time 2K/4K PBR textures (snow, gingerbread, candy cane, ice), HDR10 16-bit output, anamorphic lens flares, hybrid RT reflections/shadows. **120+ FPS**, load **< 2s**, executable **< 450 KB**. |
| **M2 — Slow-Network UDP Deathmatch** | De-risk multiplayer early under hostile network conditions. | 2–8 player UDP Deathmatch in both an FPS arena and a 6DoF arena, verified smooth under built-in **200 ms ping / 5% loss / 20 KB/s** throttle. |
| **M3 — 3D Spherical HRTF Audio & Friendship Arsenal** | Deliver signature sound, spatial feel, and joyful combat. | Open HRTF 3D audio + procedural synth voices; all 4 weapons (**Christmas Flute**, **CandyThrower**, **Party Popper**, **Whipped Cream Launcher**) + enemy-to-ally conversion animations & SFX. |
| **M4 — ChristmasLand Single-Player Campaign & Size Lock** | Assemble the complete story & lock final ≤ 1 MB budget. | Border of the North Pole → L1 FPS → L2 FPS (**befriend Giant Pterodactyl**) → Pure 6DoF Flight Levels (nasty birds + North Pole map pieces) → North Pole FPS → **Santa Final Boss**. Final audited binary **≤ 1,024 KB**. |

---

## 5. Detailed Milestone 0 (M0) Plan — "Greybox Movement Toys"

**Objective:** Build a minimal, ultra-clean C++20 + dynamic Vulkan vertical slice proving **both strictly separated movement modes** at **240+ FPS** with a binary **< 150 KB** — zero external asset files.

### Proposed Project Layout
```text
gingerbread-fps/
├── CMakeLists.txt              # Size-optimized C++20 build (MSVC / Clang / MinGW)
├── build_size_check.py         # Enforces hard byte budget per milestone (M0 <= 150 KB)
├── src/
│   ├── main.cpp                # Fixed-timestep 120 Hz game loop + mode selector (F1: FPS, F2: 6DoF)
│   ├── core/
│   │   ├── math.h              # Tiny SIMD-friendly Vec3, Mat4, Quat (no GLM bloat)
│   │   └── rng.h               # Deterministic 64-bit PRNG (seed-driven levels)
│   ├── platform/
│   │   ├── platform.h          # Thin OS interface (window, raw mouse/kbd, high-res timer)
│   │   └── platform_win32.cpp  # Win32 + Raw Input (zero external window libs!)
│   ├── gfx/
│   │   ├── vk_loader.h/cpp     # Dynamic LoadLibrary("vulkan-1.dll") minimal function loader
│   │   ├── renderer.h/cpp      # Vulkan swapchain (HDR10-ready RGBA16F), depth buffer, flat/wireframe greybox pass
│   │   └── shaders/            # Minimal GLSL -> embedded SPIR-V uint32 arrays
│   ├── sim/
│   │   ├── level_gen.h/cpp     # Seed-based procedural greybox arenas:
│   │   │                       #   Level A: On-Foot FPS North Pole Outpost (corridors, stairs, ledges)
│   │   │                       #   Level B: Pure 6DoF Ice Canyon & Tunnels (360° flight paths)
│   │   ├── fps_controller.h/cpp   # Doom/Duke grounded movement (fast accel, crisp strafe, slide collision)
│   │   └── dof6_controller.h/cpp  # Descent quaternion 6DoF flight (pitch/yaw/roll + 6-axis thrust, no gimbal lock)
│   └── game/
│       └── greybox_targets.h/cpp  # Simple greybox "hungry" blocks -> turn golden/bouncing "allies" on hit
```

### Controls Design (M0 Test Bench)
* **On-Foot FPS Level (Mode 1 — Doom/Duke Feel):**
  * `W/A/S/D`: High-speed strafe/move • `Mouse`: Raw yaw/pitch • `Space`: Jump • `Left Click`: Test Friendship Pulse • `Shift`: Gingerbread Sprint
* **Pure 6DoF Flight Level (Mode 2 — Descent Pterodactyl Feel):**
  * `W/S`: Forward/Back thrust • `A/D`: Left/Right lateral thrust • `Space / Ctrl`: Up/Down vertical thrust • `Q/E`: Bank/Roll • `Mouse`: Free pitch/yaw (quaternion basis, zero gimbal lock!) • `R`: Gentle horizon-leveling assist (optional) • `Left Click`: Test Friendship Pulse
* **Debug / Benchmark Keys:**
  * `1` / `2`: Load On-Foot FPS Level vs. Pure 6DoF Flight Level (strictly separate resets)
  * `F3`: Minimal HUD overlay (FPS, frame time ms, binary size, seed, velocity)

### M0 Verification Checklist
1. **Binary Size Audit:** Release `.exe` compiles cleanly with zero external runtime DLLs (beyond standard Windows OS + `vulkan-1.dll`) and measures **≤ 150 KB**.
2. **Framerate & Frame-Pacing:** Smooth **240+ FPS** on RTX 4070 with zero stutter at 120 Hz fixed simulation tick.
3. **Movement Feel Gate:**
   * FPS level feels snappy, fast, and wall-sliding never snags on corners.
   * 6DoF level has zero gimbal lock when pitching straight up/down and clean 3D sphere-vs-box/tunnel collision sliding.
4. **HDR10 Readiness Hook:** Swapchain creation already detects HDR10 (`VK_COLOR_SPACE_HDR10_ST2084_EXT` / `RGBA16F`) and falls back gracefully to SDR so M1 drops straight in.

---

## 6. Planning Queue (Before Writing Code)

We stay in **planning mode** until all core specs are locked:
1. ~~**Architecture Fork:**~~ **LOCKED** — **Vulkan-First** (Windows RTX 4070 + Linux/Steam Deck + Android from one backend; DX12/Xbox & Metal/macOS plug in cleanly later via thin HAL + **Slang** single-source shaders) + **GitHub Actions CI** (automated cross-platform builds & byte-budget gates, zero local cross-compiler needed).
2. ~~**M1 Deep-Dive Spec (Graphics & Procedural Photorealism):**~~ **LOCKED** → [m1_graphics_spec.md](./m1_graphics_spec.md).
3. ~~**M2 Deep-Dive Spec (Slow-Network UDP Netcode & Deathmatch):**~~ **LOCKED** → [m2_netcode_spec.md](./m2_netcode_spec.md).
4. ~~**M3 Deep-Dive Spec (3D Spherical Hi-Fi Audio & Synth):**~~ **LOCKED** → [m3_audio_spec.md](./m3_audio_spec.md).
5. ~~**M4 Campaign Bible & Santa Final Boss:**~~ **LOCKED** → [m4_campaign_spec.md](./m4_campaign_spec.md).

# Christmas Dreams

> **Download & Play Now (Windows RTX 4070 & Native Apple Silicon M1/M2/M3/M4 Mac):**  
> 👉 **[Download Latest Builds (Releases Page)](https://github.com/fjhuerta-67/christmas-dreams/releases/latest)**  
> * **Windows x64 (Vulkan + HDR10):** `ChristmasDreams.exe` (`~75 KB`, zero external DLLs)  
> * **macOS Apple Silicon (Native Metal + EDR/HDR):** `ChristmasDreams-macos-arm64.zip` → unzip `ChristmasDreams.app` *(first launch: Right-click → Open, or `xattr -dr com.apple.quarantine ChristmasDreams.app`)*

> **The lightest, fastest, most portable photorealistic 3D shooter ever** — built with hardcore demoscene engineering (**≤ 1 MB total binary**), **Toy Story CGI** stylized photorealism, **HDR10 linear 16-bit** visuals, **Adaptive Hybrid Raytracing**, **3D Spherical Hi-Fi Audio (Dolby Atmos & 48 kHz 24-bit+ PCM / Open HRTF)**, and **16-player slow-network UDP Deathmatch (< 10 KB/s)**.

## Premise
You are a brave **Gingerbread Man** starting at the **Border of the North Pole**. Everyone in ChristmasLand wants to eat you — Candy Canes, Giggly Elves, Penguins, Reindeer, Polar Bears, and Nasty Birds — but you just want to make friends and reach **Santa (Final Boss)** to convince him you're a nice Gingerbread Man!

* **Nobody dies:** Your Friendship Arsenal (**Christmas Flute**, **CandyThrower**, **Party Popper**, **Whipped Cream Launcher**) turns hungry chasers into cheerful allies.
* **Strict Level Separation (Never Mixed):**
  * **On-Foot Classic FPS Levels** *(Doom / Duke Nukem speed)* — crisp polar blue/cyan Aurora Borealis + happy warm golden fairy lights.
  * **Pure 6DoF Flight Levels** *(Descent 360° quaternion flight)* — riding your befriended **Giant Pterodactyl** under bright snowy moonlight with blazing optical halos, evading nasty birds and collecting the 3 **North Pole Map Pieces**.

## Blueprint & Milestone Docs
* [Master Design & Technical Architecture (`M0–M4`)](docs/design_and_tech_spec.md)
* [M1: Graphics, Toy-Story Procedural PBR, HDR10 & Adaptive Hybrid RT](docs/m1_graphics_spec.md)
* [M2: 16-Player Slow-Network UDP Netcode, Deathmatch & Config Options](docs/m2_netcode_spec.md)
* [M3: 3D Spherical Hi-Fi Audio (Dolby Atmos + PCM / Open HRTF) & Synths](docs/m3_audio_spec.md)
* [M4: 8-Level Campaign Bible, Cast AI & 3-Phase Santa Final Boss](docs/m4_campaign_spec.md)

---

## Current Status: Milestone 0 — Greybox Movement Toys

Proves our **90/10 Portable Core + Thin Native HAL** architecture, both strictly separated movement toys (**On-Foot FPS** and **Pure 6DoF Flight**), deterministic seed-based procedural greybox arenas, `config.ini`, dynamic Vulkan (`vulkan-1.dll`, zero linked SDK libs, HDR10-ready swapchain), and automated **≤ 150 KB** binary size enforcement.

### Controls (M0 Test Bench)
| Input | On-Foot FPS Mode (`1`) | Pure 6DoF Flight Mode (`2`) |
| :--- | :--- | :--- |
| `W / A / S / D` | Fast Doom-style move / strafe | Forward/Back & Left/Right thrust |
| `Space / Ctrl` | Jump | Up / Down vertical thrust |
| `Q / E` | — | Roll / Bank (Pterodactyl 6DoF) |
| `Mouse` | Raw yaw & pitch | Free quaternion pitch & yaw (zero gimbal lock) |
| `Shift` | Gingerbread Sprint | Boost Thrust |
| `R` | — | Gentle Horizon-Leveling Assist |
| `Left Click` | Fire Friendship Pulse (turns red hungry blocks into bouncing golden Allies!) | Fire Friendship Pulse |
| `1` / `2` | Switch strictly to **On-Foot FPS** level (full reset) | Switch strictly to **Pure 6DoF Flight** level (full reset) |
| `N` | Generate new random 64-bit level seed | Generate new random 64-bit level seed |
| `Esc` | Release mouse cursor / Quit | Release mouse cursor / Quit |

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

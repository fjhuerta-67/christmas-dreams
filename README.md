# CDInteractive — Christmas Dreams

> **Download & Play Now (Windows x64, Apple Silicon Mac, Linux / Steam Deck & Android APK — All < 1 MB!):**  
> 👉 **[Download Latest Builds (Releases Page)](https://github.com/fjhuerta-67/christmas-dreams/releases/latest)**  
> * **Windows x64 (Vulkan HDR10 + SSAO + God-Rays + Dolby Atmos 7.1.4 + XInput Rumble):** `ChristmasDreams.exe` (`< 720 KB`, zero external DLLs!)  
> * **macOS Apple Silicon (Metal EDR/HDR + SSAO + God-Rays + CoreAudio 32f + Haptics):** `ChristmasDreams-macos-arm64.zip` → unzip `ChristmasDreams.app` *(first launch: `xattr -dr com.apple.quarantine ~/Downloads/ChristmasDreams.app && open ~/Downloads/ChristmasDreams.app`)*  
> * **Linux / Steam Deck x64 (Native Vulkan 1.2 + X11 + ALSA 48kHz + Steam Deck Pad):** `ChristmasDreams-linux-steamdeck-x64.tar.gz`  
> * **Android arm64-v8a (NativeActivity Vulkan 1.2 + AAudio + Touch Twin-Stick & Bluetooth Pad):** `ChristmasDreams-android-arm64.apk`

> **A 100% procedural Toy-Story CGI × C64/Amiga demoscene 3D holiday adventure under 1 MB** — created by **CDInteractive** (Designer: **Javier Huerta** `fjhuerta@gmail.com`, Developer: **Antigravity**, Special Thanks: **Arturo Garza**).

## Highlights
* **Real 16-Player Internet & LAN Cross-Play PartyMatch (`Esc → 4. PartyMatch Setup`, Windows ↔ macOS ↔ Linux/Steam Deck ↔ Android!):**
  * **LAN Auto-Discovery:** Host on UDP `27125`; friends on the same Wi-Fi automatically see your server and click **JOIN LAN**!
  * **Play Over the Internet (STUN Public IP + NAT Hole-Punching):** Built-in **RFC-5389 STUN** displays your Public Internet `IP:PORT` right inside the PartyMatch menu and `Tab` scoreboard, with simultaneous UDP NAT hole-punching and **built-in `--dedicated` headless cloud server mode** (`ChristmasDreams --dedicated --level 1 --port 27125 --bots 7`).
  * **Slow-Network Protocol (`< 10–15 KB/s` at 16 Players):** 29-bit Smallest-Three 6DoF Quaternions, 4× redundant inputs, adaptive `30 Hz → 20 Hz` delta snapshots, playable at **200 ms ping & 5% packet loss**, plus up to **15 Smart AI Gingerbread Bots**!
* **Duke-3D World Toys, Dedicated Mid-Bosses & End-of-Level `S/A/B/C` Rank Tally:**
  * Interactive **Gumdrop Jump-Pads**, **Moving Candy-Cane Elevators**, **Slippery Glacial Ice Skating Rinks**, and **Blastable Cracked Secret Vault Walls** across FPS mega-maps!
  * Four Iconic Boss Fights: **L2 Giant Pterodactyl**, **L5 Clockwork Nutcracker Mech**, **L8 Queen Frost-Owl**, and **L10 3-Phase Santa Claus**!
  * **Gamepad Rumble / Haptics**, crisp crosshair **Hit-Markers & Joy Streaks**, and Doom-style **End-of-Level `S/A/B/C` Intermission Tally** saved to `config.ini`!
* **Pixar-Crisp Graphics (`Esc → Advanced`):** Analytic **Contact SSAO** shadows, subtle **Volumetric Aurora / Polar Moon God-Rays**, ring-buffered **3D Snow / Confetti / Whipped-Cream Splat Decals**, hardware **`Texture2DArray`** with 8-level **Toksvig mipmaps**, live **Bilinear / Trilinear / 16× Anisotropic Filtering**, **FXAA**, **RCAS sharpening**, and **75%–200% SSAA Supersampling**!
* **Sealed Exit Sanctums, Key Succession Chains, Dev Mode & 6-Scene Cartoon Ending:** Roofed Sealed Exit Sanctums on every FPS level (`L1–L10`), progressive level unlocks (plus password-protected **Dev Mode** in `Esc → Main Menu`), **Gingerbread Man Flying on Santa's Reindeer** finale scene, and **"Special Thanks to: Arturo Garza"**!
* **10 Distinct Mega-Maps + Ultra-Secret Pac-Man Candy Mazes:** 7 multi-story Doom/Wolfenstein/Duke-3D FPS strongholds (`L1, L2, L4, L6, L7, L9, L10`) + 3 pure-6DoF *Descent* 3D tunnel networks (`L3, L5, L8`, zero auto-level default!) + 7 Reality-Bending Visual+Audio FX modes (`F4`) + adaptive 40–60 Hz Home-Theater Atmos!

### Controls (Keyboard/Mouse + Universal PC / Mac / Steam Deck / Android Gamepad & Touch)
| Action | Keyboard / Mouse | Xbox / PS5 / Switch / Steam Deck / Android Pad |
| :--- | :--- | :--- |
| Move / Look | `W A S D` / Mouse | Left Stick / Right Stick (or Android Dual-Touch) |
| Fire / Scope Zoom | `LMB` / `RMB` (or `Z`) | `RT (R2)` / `LT (L2)` (`R3` zoom step) |
| Switch Unlocked Weapon | **Scroll Wheel** or `1–5` | `LB / RB` (FPS), `Y`, or D-Pad `L/R` |
| Jump / Bubble Jetpack | `Space` (or `J` mid-air) | `A (Cross)` (hold mid-air for Jetpack) |
| Crouch / 6DoF Descend | `Ctrl` or `C` | `B (Circle)` |
| 6DoF Barrel Roll | `Q / E` | `LB / RB` (6DoF) |
| Sprint / Boost | `Shift` | `L3` |
| 1st/3rd Person • Automap • Cycle 7 FX | `V` • `M` • `F4` (`F5–F8`) | `X` • `Back` • D-Pad `Up` |
| Fullscreen • Scoreboard • Config Menu | `F11` • `Tab` • `Esc` | `Start (Options)` Menu |

---

## License, Privacy & Code Signing
* **License:** Released as free, open-source software under the **[Apache License 2.0](LICENSE)** (see [`NOTICE`](NOTICE)).
* **Privacy Policy:** Zero telemetry, zero analytics, and zero background network activity — see **[`PRIVACY.md`](PRIVACY.md)** and **[`SECURITY.md`](SECURITY.md)**.
* **Code Signing:** **Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).**  
  All official release binaries are built transparently from this public repository on GitHub-hosted CI runners. See our **[Code Signing Policy](docs/CODE_SIGNING_POLICY.md)** and **[Code Signing Setup Guide](docs/CODE_SIGNING.md)**.


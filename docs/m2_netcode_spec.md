# M2 Deep-Dive Spec: Slow-Network UDP Netcode & "Everyone Wins" Deathmatch

> [!NOTE]
> **Status:** **LOCKED (v1.0)** — Up to **16 players**, **Timed Joy-Tag** default Deathmatch mode, **Last Serious Cookie** selectable, and full **Config Options** system added.  
> **Parent Spec:** [design_and_tech_spec.md](./design_and_tech_spec.md)  
> **Scope:** Complete raw-UDP multiplayer architecture (up to **16 players**), bit-packed wire protocol, lag-resilience pipeline, built-in network impairer, **Config Options**, and **"Everyone Wins" Deathmatch** ruleset — targeting **< 20 KB/s** (projected **~6.3–9.5 KB/s** even at full 16 players!), smooth play at **200 ms ping & 5% packet loss**, and **≤ 50 KB compiled code** with **0 bytes** of external networking libraries.

---

## 1. Topology & Cross-Platform `NetHAL`

### Authoritative Server over Raw UDP (Listen-Server or Dedicated)
* **Why Client-Server (not P2P Lockstep):** In peer-to-peer lockstep, one lagging player stalls everyone. An authoritative server lets low-ping players stay razor-sharp while a 200 ms player remains smooth via client-side prediction — and scales bandwidth linearly `O(N)` instead of `O(N²)`.
* **Two Hosting Modes from the Exact Same Binary:**
  1. **Listen-Server (Default):** Any player clicks *Host Deathmatch*; their binary runs the lightweight authoritative simulation thread locally while playing.
  2. **Headless Dedicated Server (`--dedicated`):** Launches with zero GPU/window dependencies (uses **< 5 MB RAM** on any cheap Linux/Windows VPS).
* **Zero-Dependency `NetHAL` (~150 LOC):** Wraps non-blocking **Winsock2** (Windows / Xbox) and **POSIX BSD UDP sockets** (Linux / Steam Deck / Android / macOS).
* **Discovery & Connectivity:**
  * **LAN Auto-Discovery:** Single UDP broadcast ping for instant zero-config local/home play.
  * **Direct IP:Port + Optional UDP Hole-Punching:** Lightweight stateless STUN-style punch packet (~100 LOC) so friends behind home routers can connect across the Internet without port forwarding.

---

## 2. Tick Rates & Zero-Download Procedural Map Sync

### Simulation vs. Adaptive Network Cadence
* **Local Render Rate:** Uncapped **120–240+ FPS** (smoothly interpolated/extrapolated).
* **Fixed Deterministic Simulation Tick:** **60 Hz** (`16.67 ms` step) — identical `fps_controller` and `dof6_controller` code runs on server and client.
* **Adaptive Network Send Rate:**
  * **Normal Network (`RTT < 120 ms`, `loss < 2%`):** **30 Hz** snapshots & input bundles (`33.3 ms`).
  * **Slow-Network Auto-Throttle (`RTT ≥ 120 ms` or `loss ≥ 2%`):** Drops seamlessly to **20 Hz** (`50 ms`) with extra input redundancy — cutting bandwidth by 33% without altering gameplay feel.

### Zero-Download Map Sync (**8 Bytes Total!**)
Because all ChristmasLand arenas are procedurally synthesized at load time:
* Server sends a **24-byte `WELCOME` packet** containing:
  * `level_seed` (`uint64_t` — **8 bytes**)
  * `mode_id` (`1 bit`: `0 = On-Foot FPS Arena`, `1 = Pure 6DoF Flight Arena` — strictly separated!)
  * `arena_archetype` (`7 bits`: Polar Village, Candy Courtyard, Moonlit Ice Canyon, Aurora Cavern, etc.)
  * `rule_variant` (`4 bits`), `level_checksum` (`uint32_t`), `server_tick` (`uint32_t`)
* **Cross-Platform Determinism:** Procedural collision geometry uses deterministic integer-seeded `PCG64` math and fixed canonical ordering so Windows, Linux, Android, and Xbox generate the exact same collision world and verify `level_checksum` before spawning.

---

## 3. Exact Bit-Packed Wire Protocol

All packets use a tiny custom **BitWriter / BitReader** (~200 LOC) with **no JSON, no Protobuf, no TCP**.

### Common UDP Header (`8 bytes = 64 bits`)
```text
[ magic_ver: 8b ][ pkt_type: 4b ][ flags: 4b ]
[ seq: 16b ][ ack: 16b ][ ack_bits: 16b ]
```
* **`seq` / `ack` / `ack_bits`** (classic Glenn Fiedler pattern) simultaneously give us:
  1. Instant per-packet **RTT** and **packet-loss %** telemetry.
  2. A **zero-bloat Reliable-Ordered mini-channel** (retransmits critical events like Match Start/End, `WELCOME`, and "Became Laughing Ally!" until acked — zero TCP head-of-line blocking!).
  3. Exact **delta-compression baseline selection** for snapshots.

### Client → Server: `INPUT` Packet (`~24–32 bytes` payload)
Each packet carries the current tick's `InputCmd` **plus redundant copies of the previous 3 unacked ticks** so **5% random packet loss results in 0% dropped inputs**.

| Field | On-Foot FPS Bits | Pure 6DoF Flight Bits | Encoding |
| :--- | :---: | :---: | :--- |
| `move_axes` (X/Y/Z) | `6 bits` | `6 bits` | 2 bits per axis (`-1, 0, +1`) — WASD+Jump or 6-axis thrust |
| `roll_axis` | `0 bits` | `2 bits` | Q/E Pterodactyl banking (`-1, 0, +1`) |
| `orientation` | `22 bits` | `29 bits` | FPS: `12b yaw (0.088°) + 10b pitch (0.176°)` • 6DoF: **Smallest-Three Quaternion** (`2b max_idx + 3×9b signed`, `~0.1°`, zero gimbal lock) |
| `buttons` | `6 bits` | `6 bits` | Fire, Weapon 1–4, Sprint / Horizon-Assist, Cheer/Laugh |
| **Per-Tick Total** | **`34 bits (~4.3 B)`** | **`43 bits (~5.4 B)`** | 4 redundant ticks ≈ **18–22 bytes** payload |

### Server → Client: Delta-Compressed `SNAPSHOT` Packet
Server diffs current world state against the **last snapshot `seq` acknowledged by that specific client** (falls back to full state if > 16 packets lost):

* **Per-Player Delta Record (`~10–15 bytes` when actively moving; `1 bit` if idle):**
  * `player_id` (4b) + `delta_mask` (6b)
  * `pos_xyz`: Quantized `1 cm` fixed-point across `655 m` arena (`48b` full, or **`21–27b` signed delta** while moving)
  * `vel_xyz`: `3×10b` (sent only when velocity changes beyond threshold)
  * `orientation`: `22b` (FPS) or `29b` (6DoF Smallest-Three Quaternion)
  * `joy_meter` (7b: `0–100`) + `weapon_id` (2b) + `state_flags` (4b: `COMPETING`, `LAUGHING_ALLY`, `FIRING`, `INVINCIBLE_OR_FLAP`)
* **Bonus Pickup State Bitmask (`2 bytes = 16 bits` per snapshot):**
  * Compact 16-bit mask of active floating pickups in the arena (Peppermint Jars, Confetti Boxes, Whipped Cream Tanks, Warm Milk Mugs, Super Hot Cocoa, and the skill-scaled **Ultimate Christmas Treat Jar** of Invincibility) — zero per-pickup overhead!
* **Event-Driven Projectiles & FX (Zero Per-Frame Projectile Spam!):**
  * CandyThrower pellets, Whipped Cream globs, Party Popper bursts, and Christmas Flute beams are sent **once on spawn** (~10 bytes: `origin + dir_octahedral_16b + spawn_tick + weapon_id`) and deterministically simulated on every client!

### Verified Bandwidth Budget (Including 28-Byte IPv4+UDP Headers!)

| Scenario | Payload + IP/UDP | @ 30 Hz (Normal) | @ 20 Hz (Slow-Net) | Budget Target |
| :--- | :---: | :---: | :---: | :---: |
| **Client Upstream (Input)** | `~60 B` | **`1.80 KB/s`** | **`1.20 KB/s`** | `< 20 KB/s` |
| **4-Player Active Deathmatch (Down)** | `~120 B` | **`3.60 KB/s`** | **`2.40 KB/s`** | `< 20 KB/s` |
| **8-Player Active Deathmatch (Down)** | `~186 B` | **`5.58 KB/s`** | **`3.72 KB/s`** | `< 20 KB/s` |
| **16-Player Chaos Match (Down)** | `~316 B` | **`9.48 KB/s`** | **`6.32 KB/s`** | `< 20 KB/s` |

> [!TIP]
> Even a full **16-player 6DoF Whipped-Cream Deathmatch** fits comfortably in **~6.3–9.5 KB/s** — **less than half** our 20 KB/s ceiling, playable over throttled mobile tethering, hotel Wi-Fi, or satellite links. *(And our 4-bit `player_id` naturally addresses `0..15` with zero wasted bits!)*

---

## 4. Making 200 ms Ping & 5% Loss Feel Snappy (4 Netcode Pillars)

1. **Client-Side Prediction & Smooth Reconciliation (0 ms Local Feel):**
   * Client simulates local movement immediately into a 64-tick ring buffer `(tick, InputCmd, PredictedState)`.
   * When authoritative `ServerState(T)` arrives, compare vs. `PredictedState(T)`: if error `< 1 cm`, ignore; otherwise snap to `ServerState(T)`, replay unacked ticks `T+1..Now`, and exponentially blend any minor visual error over `50 ms` (never snaps the camera harshly).
2. **Adaptive Entity Interpolation (Silky 6DoF Remote Motion):**
   * Remote Gingerbread Men & Pterodactyls render `interp_delay` behind live server time (`2 × snapshot_interval + measured_jitter`, typically `66–110 ms`), using **Cubic Hermite position** + **Quaternion SLERP** for jitter-free 360° barrel rolls.
3. **Server-Side Lag Compensation (Rewind Hit Detection):**
   * Server stores a **500 ms history buffer** (30 ticks) of all player hit-capsules.
   * When a 200 ms-ping player fires, server rewinds target hitboxes back to the shooter's rendered `client_view_tick` (capped at **250 ms max rewind** to keep high-ping fair), runs hit validation for Flute / Candy / Party Popper / Whipped Cream, and restores positions. **What you aim at on screen is what you hit!**
4. **Built-In Hostile Network Simulator (Mandatory from M2 Day 1):**
   * Embedded wrapper around `NetHAL` (`~100 LOC`) controlled via CLI/debug HUD:
     ```text
     --net-sim latency_ms=200 jitter_ms=40 loss_pct=5 dup_pct=1 cap_kbps=20
     ```
   * **GitHub Actions CI Automated Netcode Gate:** Spawns a headless server + 8 simulated bot clients over a synthetic **200 ms / 5% loss / 40 ms jitter** pipe for 1,000 ticks, asserting zero desyncs, zero crashes, and measured downstream `< 10 KB/s`.

---

## 5. "Everyone Wins" Deathmatch Rules & State Machine

### Strictly Separated Playlists
* **On-Foot FPS Arenas** *(Crisp Polar Blue/Cyan Aurora + Warm Fairy Lights)*: Gingerbread plazas, multi-tier candy-cane halls, jump pads, weapon pickups.
* **Pure 6DoF Flight Arenas** *(Bright Snowy Moonlight + Blazing Halos)*: Vast lunar ice canyons, glowing halo rings, vertical glacial tunnels — everyone rides their befriended Giant Pterodactyl!

### Player State Machine & Rules (Up to 16 Players)
Every Gingerbread Man starts with `Joy = 0`, wielding the **Christmas Flute** and **CandyThrower** (picking up **Party Poppers** and the **Whipped Cream Launcher** at glowing arena pedestals).

1. **Default Mode — `Timed Joy-Tag` (Nonstop Classic Doom/Descent Pace):**
   ```text
   [ COMPETING ] --(Joy == 100)--> [ LAUGHING_CELEBRATION (3s) ] --(Joy resets to 0)--> [ COMPETING ]
   ```
   * When a rival fills your Joy Meter to **100**, you burst into Pixar-style belly laughter and a glowing golden icing/confetti dance for **3 seconds** (awarding `+1 Friend Point` to the player who made you laugh — technically you got tagged/"lost" that exchange, though everyone has a blast!), then you hop right back into the fray at a fresh spawn point!
   * When the match timer ends (default **5 minutes**, configurable), the whole 16-player lobby erupts in a shared **"Everyone Wins!"** celebration highlighting **Top Befriender** and **Most Joyful Cookie**.

2. **Selectable Config Mode — `Last Serious Cookie` (Cheer-Squad Elimination):**
   ```text
   [ COMPETING ] --(Joy == 100)--> [ LAUGHING_ALLY (Cheer Mode) ] --(1 Serious Left or Timer=0)--> [ GROUP CELEBRATION ]
   ```
   * When your Joy Meter hits **100**, you become a **Laughing Ally** for the rest of the round — roaming/flying in **Cheer Mode** (tossing harmless rainbow confetti & playing flute harmonies, zero boring spectator wait!) until only 1 serious Gingerbread Man remains and **Everyone Wins!**

---

## 6. Config Options System (`config.ini` + Lightweight In-Game Menu)

A unified, zero-bloat configuration layer (~2 KB compiled parser + vector-font menu) persisted in a tiny human-readable `config.ini` so players can tune every gameplay, visual, control, audio, and slow-network knob:

| Category | Key Options (Defaults in **Bold**) |
| :--- | :--- |
| **Deathmatch & Match** | `dm_mode` (**`timed_joy_tag`** \| `last_serious_cookie`), `dm_max_players` (`2..16`, default **`16`**), `dm_time_limit_sec` (**`300`**), `dm_arena_mode` (**`fps`** \| `6dof`), `dm_seed` (**`random`** or custom 64-bit seed) |
| **Graphics & HDR10** | `hdr_mode` (**`auto`** \| `hdr10` \| `sdr`), `hdr_peak_nits` (`400..4000`, default **`1000`**), `rt_tier` (**`auto`** \| `hardware_rt` \| `sdf_fallback`), `anamorphic_flares` (**`on`** \| `off`), `fov_fps` (**`100`**), `fov_6dof` (**`105`**), `fps_cap` (**`0`** uncapped \| `120` \| `240`) |
| **Controls (FPS & 6DoF)** | `mouse_sens_fps`, `mouse_sens_6dof`, `invert_pitch_fps` (**`off`**), `invert_pitch_6dof` (**`off`**), `dof6_horizon_assist` (`off` \| **`gentle`** \| `strong`), custom keybinds |
| **3D Audio** | `vol_master`, `vol_music`, `vol_sfx`, `spatial_mode` (**`auto_atmos_or_hrtf`** \| `open_hrtf_headphones` \| `surround_pcm` \| `stereo`), `bleep_style` (**`classic_1khz`** \| `sleigh_bell`) |
| **Network** | `net_profile` (**`auto`** \| `normal_30hz` \| `slow_net_20hz`), `net_max_kbps` (**`20`**), `udp_port` (**`27125`**), debug `net_sim_*` impairment toggles |

---

## 7. M2 Exit Criteria (Definition of Done)
1. **LAN + Internet Play (Up to 16 Players):** 2–16 players connect via raw UDP in both an **On-Foot FPS Arena** and a **Pure 6DoF Flight Arena** using only an **8-byte level seed** (0 bytes of map download), supporting both **Timed Joy-Tag** (default) and **Last Serious Cookie** via Config Options.
2. **Hostile Network Gate:** Playable and responsive under `--net-sim latency_ms=200 jitter_ms=40 loss_pct=5` with verified downstream bandwidth **< 10 KB/s at 16 players** (well under our 20 KB/s ceiling).
3. **CI Loopback Verification:** Headless **16-bot** stressed UDP test passes automatically in GitHub Actions CI.
4. **Size Gate:** Netcode + Deathmatch + Config Options stay within **~52 KB**, keeping cumulative M2 executable **≤ 520 KB**.

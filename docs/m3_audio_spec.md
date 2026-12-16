# M3 Deep-Dive Spec: 3D Spherical Open-HRTF Audio & Procedural Synth Engine

> [!NOTE]
> **Status:** **LOCKED (v1.0)** — Upgraded to **Hi-Fi 48 kHz / 24-bit+ (32-bit Float internal, exceeding 20-bit SNR)**, **Unified Object-First Dolby Atmos + PCM** playback, **Full-Spectrum Balanced Bass & Treble Mastering**, **One Signature Song Per Level** (including the Special Clockwork Madness Level), auto-harmonizing festive shooting sounds, and gibberish voices / giggly elves.  
> **Parent Spec:** [design_and_tech_spec.md](./design_and_tech_spec.md)  
> **Scope:** Complete **0-WAV procedural Hi-Fi audio engine** delivering true **3D spherical localization** over **either Dolby Atmos or standard PCM**, studio-grade bass/treble balance, and rich festive synthesis inside **~78 KB** (under our **80 KB** audio budget).

---

## 1. How Spherical 3D Audio Plays Back on BOTH PCM and Dolby Atmos

To support **Dolby Atmos** (home theater `7.1.4` receivers or Atmos for Headphones) **AND standard PCM** (regular headphones, `5.1`/`7.1` surround, or `2.0` stereo) from **one codebase with \$0 licensing fees**, we use an **Object-First Spherical Pipeline**:

```text
  [ 64 Procedural Voices @ 48 kHz / 32-bit Float (Mono + 3D Pos/Vel/Occlusion) ]
  [ + 1st-Order Ambisonic Spherical Bed (Arctic FDN Reverb & Aurora Ambience)  ]
                                      │
                   ┌──────────────────┴──────────────────┐
                   ▼                                     ▼
   PATH A: DOLBY ATMOS (OS Objects)      PATH B: UNIVERSAL PCM (48 kHz 24-bit/32f)
   • Windows 10/11 & Xbox Series X|S     • Windows WASAPI / Linux PipeWire /
   • Native ISpatialAudioClient API        Android AAudio / macOS CoreAudio
   • Submits live 3D objects (x,y,z)     ├─ Headphones: Open-HRTF Binaural PCM
     + 7.1.4 height bed directly to      │  (ITD + ILD + PCA MIT KEMAR Pinna FIR)
     Windows Spatial Sound               ├─ 5.1 / 7.1 Speakers: VBAP + LFE (.1) PCM
   • OS encodes live Dolby Atmos!        └─ 2.0 Stereo Speakers: Wide Hi-Fi PCM
```

### Why This Works Without Proprietary Dolby SDK Bloat
* **Dolby Atmos Mode (`ISpatialAudioClient`):** Windows and Xbox already ship Microsoft's native spatial audio endpoint (`spatialaudioclient.h`, ~5 KB of COM calls, **0 bytes** of third-party SDK). We hand the OS up to **64 live 3D mono objects `(x, y, z, pcm_float)`** plus a `7.1.4` reverb bed. Whenever the user has **Dolby Atmos for Home Theater** or **Dolby Atmos for Headphones** enabled in OS settings, Windows/Xbox natively encodes our spherical objects into a real-time **Dolby Atmos** stream! *(On macOS/iOS later, Apple's `PHASE` / Spatial Audio API plays the exact same role.)*
* **Standard PCM Mode (Universal Fallback & Headphone Gold Standard):**
  1. **Headphones (`Open-HRTF Binaural PCM`):** Renders the exact same 3D objects via analytical **Woodworth ITD** (fractional Lagrange delay) + **ILD head-shadow filter** + **PCA/Spherical-Harmonic compressed MIT KEMAR Pinna FIR filters (`~14 KB`)**, recreating real 6–12 kHz ear-pinna cues so players instantly hear diving birds **above/below/behind** on any regular headphones!
  2. **Surround PCM (`5.1` / `7.1` VBAP, `~1 KB`):** Projects 3D objects onto physical speaker vectors with a dedicated `.1` LFE sub-bass send for standard non-Atmos AVRs.
  3. **Stereo PCM (`2.0`):** Clean, coloration-free stereo image for desktop/bookshelf speakers.

### True 48 kHz / 20-Bit+ Hi-Fi Precision
* Standard OS audio drivers (WASAPI, CoreAudio, PipeWire, AAudio) natively accept **32-bit IEEE float** or **24-bit integer PCM** (rather than non-standard 20-bit containers).
* Our entire internal synthesizer, spatializer, reverb, and mastering chain runs in **48 kHz, 32-bit float (`~144 dB` headroom)** and outputs **48 kHz / 24-bit PCM** (or 32-bit float direct) — cleanly **exceeding 20-bit (`120 dB`) audiophile dynamic range** with zero quantization hiss and optional TPDF dither when outputting 24-bit integer PCM.

---

## 2. 3D Acoustic Environment: Occlusion, Doppler & Arctic Reverb

* **SDF / Ray Acoustic Occlusion (`< 0.02 ms` / tick):** Reuses our existing procedural 3D level SDF to trace 1 occlusion ray per active sound source at 60 Hz. A hungry Polar Bear rumbling behind a gingerbread wall smoothly low-pass filters (`~1.2 kHz`) while retaining subtle hall reverb so you know it's around the corner!
* **True 3D Velocity Doppler:** Computes relative radial velocity between listener and emitter — critical in 6DoF flight so swooping hungry birds, whipped-cream blasts, and rival Pterodactyls *whoosh* past your ears with authentic pitch shift.
* **Air High-Frequency Absorption:** Distance-proportional gentle air low-pass filter makes faraway 6DoF moonlit beacons sound genuinely distant and vast.
* **Procedural 8-Channel FDN (Feedback Delay Network) Reverb (`~3 KB` code!):** Zero convolution WAVs. Dynamically re-tunes decay & damping per biome:
  * *Snowy Polar Plazas (FPS):* Soft, short, high-damped reflections (fluffy snow absorbs treble).
  * *Cozy Gingerbread Halls (FPS):* Warm, woody mid-range early reflections.
  * *Moonlit Glacial Ice Caverns (6DoF):* Crisp, bright, shimmering crystalline echoes!

---

## 3. Hi-Fi Full-Spectrum Sound Quality (Balanced Deep Bass + Sparkling Treble)

Most tiny procedural synths sound thin or harsh because of digital aliasing and weak sub-bass. To deliver a **deeply noticeable, studio-balanced Hi-Fi soundstage** (`~6 KB` extra DSP):

1. **Alias-Free Sparkling Treble (`6 kHz – 20 kHz`):** All oscillators use **PolyBLEP band-limiting** and **2× oversampled waveguides/saturation**, keeping sleigh bells, celesta chimes, candy clinks, and snow sparkles silky, airy, and crystal-clear with zero digital harshness.
2. **Deep, Tactile Bass & LFE Foundation (`30 Hz – 120 Hz`):** Dedicated warm sub-bass & orchestral contrabass/timpani synth voices anchor every track — plus physical low-end punch on the **Party Popper** (`45 Hz` cannon thump), **Whipped Cream Launcher** (`35–80 Hz` pressurized rush), **Polar Bear footsteps**, and **Giant Pterodactyl wingbeats** (`40 Hz` air displacement, routed to LFE `.1` on surround/Atmos rigs!).
3. **Studio Hi-Fi Mastering Bus (`~3 KB` DSP):**
   * **Balanced 3-Band Musical EQ:** Full, tight sub/low-bass (`35–120 Hz`), clean un-muddy midrange (`250 Hz – 4 kHz` so gibberish voices & flutes pop clearly), and luminous high-shelf air (`8–18 kHz`).
   * **Gentle Harmonic Warmth:** Subtle even-order soft saturation on bass/brass for analog richness.
   * **True-Peak Lookahead Mastering Limiter (`-1.0 dBTP`):** Guarantees zero clipping even during 16-player Whipped-Cream chaos while preserving full punchy dynamic contrast.

---

## 4. Procedural Weapon, Voice & Per-Level Soundtrack Engine

All audio renders live at **48 kHz, 32-bit float** on a **lock-free, zero-allocation real-time audio thread** (256-sample blocks = **`5.33 ms` latency**), driven by a 64-voice priority mixer (`~1.5%` of one CPU core).

### Auto-Harmonizing Friendship Arsenal Sound Signatures

| Weapon | Synthesis Technique | Signature Hi-Fi Feel |
| :--- | :--- | :--- |
| **1. Christmas Flute** | **2× Oversampled Physical-Modeling Blown-Tube Waveguide** (breath-jet noise + sigmoid reed + tuned delay line + vibrato) | Warm, breathy concert flute playing expressive festive motifs — never a harsh beep! |
| **2. CandyThrower** | Punchy pneumatic bass pop + **Modal Karplus-Strong glass/peppermint chimes** | Crisp Doom-tempo fire rate where every candy bounce rings in tune with the level's chord! |
| **3. Party Popper** | Deep **`45 Hz` sub-bass cannon *THWUMP-POP!*** + crisp transient crack + **shimmering 14 kHz confetti chimes** + party-horn chord | Huge full-spectrum bass+treble impact that feels punchy like a classic shotgun/rocket! |
| **4. Whipped Cream Launcher** *(BFG)* | Deep pressurized canister **`35–80 Hz` roar** + bubbly swept foam + comical creamy *SPLAT!* + **lush orchestral chime swell** | Unmistakable Hi-Fi sub-bass & sparkling treble powerhouse! |

> [!TIP]
> **Global Musical Quantization for Shooting & Flutes!**  
> Every weapon shot (Christmas Flute notes, CandyThrower chimes, Party Popper horns, Whipped Cream swells) locks onto the **level's live musical tempo & harmonic chord progression**. Firing solo sounds joyfully musical — and in 16-player Deathmatch, multiple players firing simultaneously auto-harmonize into a **3D spatialized Christmas symphony**!

### Gibberish Voices & Giggly Elves (Zero Voice WAVs!)
Using a **3-Band Parallel Formant Vocal Synthesizer** with playful cartoon pitch-contour envelopes:
* **Toy-Story Gibberish Chatter:** Expressive, melodic nonsense syllables (*a la* Pixar/Banjo-Kazooie) that shift tone from cheeky/hungry to ecstatic when befriended!
* **Giggly Elves:** High-pitched, rapid pitch-bouncing formant giggles & mischievous *"hee-hee-hee!"* bursts spatially pinging from behind candy pillars.
* **Distinct Cast Timbres:** Crisp clacking Candy Canes, cheerful chattering Penguins, resonant deep Polar Bear grumbles (with real `60 Hz` chest bass!), jingling Reindeer, Doppler-swooping Nasty Birds, majestic low-whooshing **Giant Pterodactyl**, and warm booming **Santa *"HO-HO-HO!"***!
* **Rare Gingerbread Man *"F—(BLEEEP!)"* Cue (`~80 bytes`):** Discreet, tiny Toy-Story formant `/f/` breathy onset immediately cut off by a crisp comedic `1 kHz` censor bleep (or optional festive sleigh-bell chime via `bleep_style` in `config.ini`), reserved exclusively for rare heartbreak/double-nibble moments (see [m4_campaign_spec.md](./m4_campaign_spec.md)).

### One Signature Song Per Level (Procedural Hi-Fi Orchestration)
Each campaign level has **its own dedicated full-spectrum arrangement** (~10 KB total tracker/score data for all levels!) using synthesized **FM Celesta/Glockenspiel, Sleigh Bells, Karplus-Strong Strings, Warm French Horn/Brass, Timpani/Sub-Bass, and Choir/Aurora Pads**:
* **Standard Levels (100% Public-Domain Christmas Classics, Procedurally Re-Orchestrated):**
  * e.g., *Jingle Bells*, *Deck the Halls*, *Dance of the Sugar Plum Fairy*, *We Wish You a Merry Christmas*, *Joy to the World*, *Carol of the Bells* (1914 *Shchedryk* melody, public domain), *O Holy Night / Silent Night* (soaring moonlit 6DoF arrangement!), and *March of the Wooden Soldiers / Toyland* (1903, public domain).
* **Special "Clockwork Toy Madness" Level:**
  * Designed specifically to capture that **hilarious, escalating *"It's a Small World Holiday"* toy-ride madness** — relentless ticking clockwork, bright glockenspiel/calliope carousel ostinato, giggly elves everywhere, and mischievous key-change modulations!
  * > [!WARNING]
    > **Copyright Note on *"It's a Small World"*:** The Sherman Brothers' *"It's a Small World"* (1964, Disney) is still under copyright (not public domain). For any shared, open-source, or published build (GitHub/Xbox/Android), this special level uses an **original, legally safe hypnotic clockwork-carousel homage** (blended with public-domain *Toyland* & *Jingle Bells* counter-melodies) that nails the exact cheerful madness without Disney DMCA risk!

---

## 5. Real-Time Threading & Byte Budget Breakdown

* **Thread Safety:** 60 Hz sim thread pushes tiny fixed-size sound commands (`PlayVoice`, `UpdateListenerQuat`, `UpdateSourcePos`, `SetOcclusion`, `SetMusicChord`) through a **lock-free SPSC ring buffer** into the OS audio callback. **Zero `malloc`/`new`, zero mutexes, zero dropouts.**

| Audio Sub-Component | Projected Compiled + ROM Size |
| :--- | ---: |
| `AudioHAL` (WASAPI + `ISpatialAudioClient` Atmos / PipeWire / AAudio / CoreAudio + VBAP 5.1/7.1) | `~15 KB` |
| Open-HRTF PCA/SH pinna table + ITD/ILD spatializer (64 voices) | `~18 KB` |
| Procedural 8-ch FDN Arctic Reverb + SDF Occlusion + 3D Doppler | `~8 KB` |
| Hi-Fi Mastering Bus (3-band EQ, harmonic warmth, true-peak limiter) + PolyBLEP | `~6 KB` |
| Physical-model Flute + 3 Weapons + Formant Gibberish/Elves/Laughter DSP | `~21 KB` |
| Per-Level Festive Sequencer + 6 Orchestral Patches + Public-Domain Scores | `~10 KB` |
| **Total M3 Audio Subsystem** | **`~78 KB`** *(under 80 KB budget)* |

---

## 6. M3 Exit Criteria (Definition of Done)
1. **Dual Atmos + PCM Verification:** Plays true 3D spherical audio natively over **Dolby Atmos** (`ISpatialAudioClient` on Windows/Xbox) **and** over **48 kHz / 24-bit+ PCM** (Open-HRTF headphones, 5.1/7.1 surround, 2.0 stereo), selectable in Config Options.
2. **3D Spherical Blind-Test:** With eyes closed on headphones or Atmos, player accurately localizes emitters placed **above, below, behind, and orbiting 360°** in a 6DoF flight arena.
3. **Hi-Fi Full-Spectrum Check:** Spectral check confirms clean, deep bass (`35–120 Hz`), crisp un-aliased treble (`6–18 kHz`), zero clipping at `-1.0 dBTP`, and `< 10 ms` trigger-to-ear latency.
4. **Musical & Size Gate:** One distinct song per level + auto-harmonizing festive shooting + giggly gibberish voices; entire audio subsystem stays **≤ 80 KB** (cumulative M3 executable **≤ 620 KB**).

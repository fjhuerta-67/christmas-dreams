# M4 Deep-Dive Spec: Campaign Bible, Cast AI, Weapons & Santa Final Boss

> [!NOTE]
> **Status:** **LOCKED (v1.2)** — Complete 8-Level Campaign, Friendship Arsenal, 7 Procedural Bonus Pickups (including the Skill-Scaled **Ultimate Christmas Treat Jar** Invincibility!), Classic Doom-Style Dashboard HUD, In-Game Config Menu, Cast AI, 3-Phase Santa Final Boss, and rare discreet Gingerbread Man comedic reaction locked.  
> **Parent Spec:** [design_and_tech_spec.md](./design_and_tech_spec.md)  
> **Scope:** Complete Single-Player Campaign structure (8 strictly separated levels — never mixing FPS and 6DoF), one signature song per level (including the Special Clockwork Madness Level), Friendship Arsenal balancing, non-violent Crumb Meter & Ally AI rules, the **3-Phase Santa Final Boss**, and the final audited **≤ 1,024 KB** whole-game byte budget.

---

## 1. The 8-Level Campaign Arc (Strictly Separated Modes — Never Mixed!)

Each level uses its own **deterministic 64-bit procedural seed**, its own **dedicated Hi-Fi procedural song**, and strictly **one** movement mode & lighting mood:

| Lvl | Name | Mode *(Strict)* | Lighting Mood | Signature Song *(48 kHz Hi-Fi)* | Key Story Beat & Unlock |
| :-: | :--- | :--- | :--- | :--- | :--- |
| **L1** | **Border of the North Pole: Peppermint Outpost** | **On-Foot FPS** | Polar Blue/Cyan Aurora + Warm Fairy Lights | *Jingle Bells* *(High-Tempo Festive Groove)* | Start with **Christmas Flute**; unlock **CandyThrower**; make your first Candy Cane & Giggly Elf allies and open the Candy Gate. |
| **L2** | **The Frozen Nest** | **On-Foot FPS** | Polar Aurora Amphitheater + Warm Lantern Bridges | *Deck the Halls* *(Playful Brass & Sleigh Bells)* | Unlock **Party Popper**; meet & **befriend the Giant Pterodactyl** (climactic befriending encounter!) who reveals the **Map to the North Pole** is split into 3 pieces across the moonlit peaks. |
| **L3** | **Moonlit Frost Canyons** | **Pure 6DoF Flight** *(Pterodactyl)* | **Bright Snowy Moonlight + Blazing Gold/Cyan Halos** | *Silent Night / O Holy Night* *(Soaring Cinematic Flight)* | First pure 6DoF flight riding your Pterodactyl! Evade/pacify **Nasty Hungry Birds** using 3D spherical audio and recover **North Pole Map Piece #1**. |
| **L4** | **Gingerbread Boulevard & Polar Bear Plaza** | **On-Foot FPS** | Crisp Cyan Polar Lights + Cozy Bakery Fairy Lights | *Dance of the Sugar Plum Fairy* *(Celesta + Deep Bass)* | Unlock the **Whipped Cream Launcher (BFG!)**; face charging **Reindeer** and lumbering **Polar Bears** across multi-tier gingerbread courtyards. |
| **L5** | **Aurora Ice Spires & Glacial Tunnels** | **Pure 6DoF Flight** *(Pterodactyl)* | **Bright Moonlight + Mirror Ice + Blazing Prismatic Halos** | *Carol of the Bells* *(Thrilling Fast Flight Theme)* | Descent-style 360° vertical ice shafts & sky arches; swooping **Nasty Bird** flocks attacking from above & below guard **North Pole Map Piece #2**. |
| **L6** | **SPECIAL: Clockwork Toy Carousel *(Madness Level)*** | **On-Foot FPS** | Kaleidoscopic Warm Fairy Lights + Spinning Peppermint Gears + Polar Skylights | *Clockwork Toy World Madness* *(Hypnotic Escalating Carousel Homage — Toyland/Jingle Bells)* | Comedic sensory mayhem! Relentless ticking glockenspiel/calliope music-box energy, waves of **hyper-giggly Elves** bursting from toy doors, sliding Penguins, and spinning candy bridges! |
| **L7** | **The Midnight Starlight Trench** | **Pure 6DoF Flight** *(Pterodactyl)* | **Blazing Full Moonlight + Comet-Trail Halo Rings** | *We Wish You a Merry Christmas* *(Heroic Brass & Celesta)* | Ultimate 6DoF aerial gauntlet dodging dense **Nasty Bird** squadrons through towering crystal arches to claim **North Pole Map Piece #3** and unlock Santa's Gates! |
| **L8** | **Santa's Grand Workshop *(Final Boss)*** | **On-Foot FPS** | Monumental Golden Workshop Fairy Lights under Panoramic Polar Aurora Glass Dome | *Joy to the World* *(Grand Hi-Fi Finale Symphony)* | **3-Phase Santa Final Boss!** Convince Santa you're a nice Gingerbread Man (not his Christmas Eve snack!) and trigger the North Pole Group Celebration! |

---

## 2. Friendship Arsenal Balance Sheet (Campaign & 16-Player Deathmatch)

Every weapon harmonizes musically with the level's active key/tempo and uses zero-violence joyful physics:

| Slot | Weapon | Fire Profile | Ammo / Energy | Joy Power & Tactical Role |
| :-: | :--- | :--- | :--- | :--- |
| **1** | **Christmas Flute** | Continuous harmonic beam/aura *(mid-range)* | **Infinite** *(never runs dry)* | Smoothly builds Joy + **soothes/slows** hungry chasers; auto-harmonizes in 16-player Deathmatch. |
| **2** | **CandyThrower** | Rapid-fire bouncy glazed peppermints *(Doom chaingun pace)* | Candy Hopper *(refills from allies & pedestals)* | High-velocity workhorse; crisp trick-shot bounces around gingerbread corners & 6DoF ice tunnels! |
| **3** | **Party Popper** | Wide burst cone + confetti shockwave *(Doom shotgun/rocket punch, `45 Hz` bass!)* | Popper Charges *(moderate pickups)* | **Crowd-control stun-with-laughter** + playful knockback that stops charging Reindeer & Polar Bears cold! |
| **4** | **Whipped Cream Launcher** *(BFG)* | Heavy pressurized SSS HDR whipped-cream stream & mega-splat | Cream Canisters *(rare / high-value pedestals)* | **Ultimate Friendship Cannon:** huge AoE splash coats whole squads in glossy whipped cream, rapidly maxing Joy Meters into roaring laughter! |

---

## 3. Non-Violent Core Mechanics: Crumb Meter & Ally AI

### Player Survival: The "Crumb Meter" (Nobody Dies!)
* **Hungry Nibbles:** When a hungry enemy catches you, they take a cartoon **"Nibble!"** (comic chomp SFX + sparkling crumb puff), lowering your **Cookie Crispness (`100% → 0%`)**.
* **Healing:** Pick up glowing **Warm Sugar Glaze** or **Cinnamon Hearts** (also gifted by newly befriended allies!) to patch back up to `100%`.
* **Fresh-Baked Respawn:** At `0%`, you playfully crumble into a pile of giggling cookie crumbs and pop out fresh-baked (with warm oven chime!) at the last **Warm Oven Checkpoint**.
* **Rare Discreet Duke-Nukem Moment (The Single *"F—(BLEEEP!)"* Easter Egg):** To preserve a tiny flash of classic Duke Nukem comedy inside wholesome ChristmasLand, the Gingerbread Man lets out one single, discreet, squeaky formant-synthesized ***"F—(BLEEEP!)"*** *(sharp `/f/` cutoff straight into a bright comedic censor bleep — rate-limited to rare special occasions, max once per level so it stays hilariously unexpected!)*:
  1. **Double-Nibble Same Spot:** Nibbled twice within `2.0s` from the exact same direction/attacker.
  2. **Heartbreak Last-Crumb:** Losing your final crumb of Cookie Crispness (`0%`) when `≥ 90%` of the level is cleared (e.g., down to the very last hungry enemy, or Santa at `> 90%` Joy!).
  * *(Selectable `bleep_style` in `config.ini`: **`classic_1khz`** TV censor beep or `sleigh_bell` festive chime!)*

### Cast Roster & Procedural AI Behaviors (Toy-Story Stylized Personalities)

| Creature | Mode | Hungry Behavior | Joy Meter | Befriended Ally Behavior |
| :--- | :---: | :--- | :---: | :--- |
| **Candy Cane** | FPS | Springy hops & zigzag flanking; clacks excitedly | Low (`40`) | Twirls happily like a barber pole, chimes softly, drops Candy refill |
| **Giggly Elf** | FPS | Fast hit-and-run ambushes from alcoves & toy doors; nonstop *"hee-hee!"* giggles | Low (`45`) | Juggles glowing ornaments & distracts nearby hungry Elves with giggles |
| **Penguin** | FPS | High-speed belly-slides across snowy/icy plazas trying to bump-nibble you | Med (`65`) | Claps flippers & belly-slides in joyful figure-eights |
| **Reindeer** | FPS | Telegraphed jingling hoof-stomp followed by a swift straight-line charge | Med-High (`85`) | Prances with glowing fairy-lit antlers, cheering nearby foes |
| **Polar Bear** | FPS | Heavyweight lumbering pursuit (`60 Hz` tummy rumble!); takes big Party Popper/Cream bursts | High (`140`) | Bounces into a giant jolly wave & drops Sugar Glaze + Cream Canister |
| **Giant Pterodactyl** | L2 FPS → 6DoF Mount | **L2 Mini-Boss:** Sweeps overhead in the amphitheater trying to snack on you; dodge & charm! | Boss (`220`) | Swoops down gently, nuzzles you with a melodic chirp, and becomes your **6DoF Aerial Mount**! |
| **Nasty Birds** *(Dive-Owls, Icicle Ravens, Frost-Jays)* | 6DoF Only | 3D spherical dive-bombs from above/below + formation swoops (3D Doppler audio warnings!) | Low–Med (`35–70`) | Burst into sparkling feathers, chirp melodically, and fly alongside in happy formation! |

---

## 3B. Dashboard / HUD, 7 Procedural Bonus Pickups & Skill-Scaled Invincibility (Built First in M1.8!)

### Classic Doom × Toy-Story Procedural Vector Dashboard (Zero Font/Image Bloat!)
* **Bottom-Center Animated Gingerbread Man Portrait:** Reacts live — happy smile when crisp, huge joyful grin when befriending an enemy, startled wince on nibble, shimmering golden rainbow aura during **Treat Jar Invincibility**, and wide-eyed shock during `"F—(BLEEEP!)"`!
* **Left Panel — Crumb Energy & Lives:**
  * **Crumb Meter (`0–100%`)** + **Fresh Batches (Lives)** (starts at `3`, displayed as golden cookie icons).
* **Right Panel — Friendship Arsenal & Ammo:**
  * **`1` Christmas Flute:** `∞` infinite notes
  * **`2` CandyThrower:** Peppermint Rounds (start `60`, max `120`)
  * **`3` Party Popper:** Confetti Shells (start `16`, max `40`)
  * **`4` Whipped Cream Launcher (BFG):** Cream Canisters (start `4`, max `12`)
* **Top Bar — Objective, Active Buff Timers & Flight Telemetry:**
  * **On-Foot FPS:** `Allies Made: X / Y`, active **Invincibility / Super Cocoa countdown bar**, crisp top-right **FPS** counter.
  * **Pure 6DoF Flight:** `Map Pieces: X / 3`, Descent-style pitch ladder, speed bar & 3D directional compass pip toward the next Map Piece.
* **In-Game Procedural Config Menu (`Esc` / `F10`):** Built alongside the Dashboard using the exact same vector 2D UI renderer! Lets players toggle **Skill Level**, **Deathmatch Mode** (`Timed Joy-Tag` / `Last Serious Cookie`), **HDR Mode**, **Anamorphic Flares**, **Raytracing**, **6DoF Horizon Assist**, **FOV**, **Mouse Sensitivity**, **Audio Mode** (`Auto` / `Atmos` / `Open-HRTF` / `Speakers`), and **`bleep_style`** (`Classic 1 kHz` / `Sleigh Bell`), saving directly to `config.ini`.

### The 7 Procedural Bonus Pickup Objects (Floating, Spinning & Glowing!)
Distinct from decorative village gifts/toys so players recognize them instantly at 120+ FPS:

| # | Bonus Pickup (Procedural 3D) | Effect | Respawn *(DM)* |
| :-: | :--- | :--- | :---: |
| **1** | **Peppermint Candy Jar** *(red/white swirling jar)* | `+25` **CandyThrower** rounds | `15s` |
| **2** | **Party Cracker / Confetti Box** *(sparkling striped cracker)* | `+8` **Party Popper** confetti shells | `20s` |
| **3** | **Golden Whipped Cream Tank** *(gleaming brass canister + cream swirl)* | `+2` **Whipped Cream BFG** canisters *(rare!)* | `35s` |
| **4** | **Warm Milk & Frosting Mug** *(steaming ceramic mug)* | `+30%` **Crumb Energy** restore | `20s` |
| **5** | **Golden Star Cookie (1-UP)** *(radiant floating star cookie)* | `+1` **Extra Life** *(secret/high-skill spots!)* | Campaign only |
| **6** | **Super Hot Cocoa** *(glowing cyan-gold holiday mug)* | `10s` **Turbo Speed + Double Joy Power** | `45s` |
| **7** | **Ultimate Christmas Treat Jar** *(crystal jar overflowing with candy, whipped cream, cookies & candy canes!)* | **Sugar-Shield Invincibility** *(zero Crumb damage + golden rainbow sparkle aura!)* — duration scales with **Skill Level**! | `60s` |

### Skill Levels & Variable Treat-Jar Invincibility Duration (Persisted in `config.ini`)

| Skill Level | Display Name | Treat Jar Invincibility | Enemy Nibble Scale |
| :-: | :--- | :---: | :---: |
| `0` | **Cozy Cocoa** *(Easy)* | **`20.0s`** | `0.65×` |
| `1` | **Festive Baker** *(Normal — Default)* | **`15.0s`** | `1.00×` |
| `2` | **Blizzard Blitz** *(Hard)* | **`10.0s`** | `1.35×` |
| `3` | **Santa's Oven** *(Nightmare)* | **`6.0s`** | `1.75×` |

---

## 4. Final Boss Design: Santa Claus (*"Convince Santa You're a Nice Gingerbread Man!"*)

**Setting (Level 8 — Pure On-Foot FPS):** A breathtaking circular Toy-Story Grand Workshop beneath a vast glass Polar Aurora dome, ringed with warm fairy-light balconies, giant wrapped-present cover, and glowing conveyor tracks. Santa spots you beside a colossal steaming mug of milk and booms warmly: *"Ho-ho-ho! My Christmas Eve cookie walked right in!"*

* **Phase 1 — "Milk & Cookie Chase" (`Joy 0 → 33%`):**
  * Santa glides swiftly around the arena on glowing gift tracks, rolling **Giant Mirror-Gloss Ornaments** (dodge/jump Doom-style!) and tossing splashing **Warm Milk Waves** while Giggly Elves scatter in.
  * Weaving **Christmas Flute** melodies + **CandyThrower** volleys makes Santa pause and chuckle (*"Wait — this cookie plays music?!"*).
* **Phase 2 — "The Toy-Bag Jamboree" (`Joy 33% → 66%`):**
  * Santa laughs louder and opens his glowing bottomless sack, releasing **Candy Canes, charging Reindeer, and a jolly Polar Bear**, plus bouncing spring-loaded gift boxes.
  * **Friendship Synergy Twist:** Every helper you befriend in the arena turns toward Santa and **cheers for you** — visibly boosting Santa's Joy Meter and lowering his ornament-shield so your **Party Popper** hits for bonus laughter!
* **Phase 3 — "The Ultimate Laugh-Off" (`Joy 66% → 100%`):**
  * Santa ascends onto his hovering **Blazing Golden Sleigh-Platform** circling the workshop rafters (pure fast On-Foot FPS dodging below!), raining dazzling HDR fairy-light star bursts and spiral candy cascades.
  * Unleash your **Whipped Cream Launcher** & **Party Popper** finale until Santa is joyfully frosted head-to-toe in shimmering HDR whipped cream, erupting into a deep, booming **`40 Hz` Hi-Fi *"HO-HO-HO!! YOU REALLY ARE THE NICEST GINGERBREAD MAN!"***
* **Grand Finale:** Santa crowns you **Honorary Friend of the North Pole**; your Giant Pterodactyl swoops joyfully past the Aurora glass dome while every befriended creature celebrates in HDR fireworks!

---

## 5. Final Audited Whole-Game Byte Budget (Hard Cap: ≤ 1,024 KB)

Summing every locked subsystem across **M0 through M4**:

| Subsystem | Spec Reference | Projected Size |
| :--- | :--- | ---: |
| Engine Core, Math, Fixed 60 Hz Dual Physics (FPS + 6DoF), Config Options | [design_and_tech_spec.md](./design_and_tech_spec.md) | `~80 KB` |
| Thin Native OS Shims (`PlatformHAL`, `NetHAL`, `AudioHAL`) | [design_and_tech_spec.md](./design_and_tech_spec.md) | `~60 KB` |
| Vulkan + HDR10 + Adaptive Hybrid RT (`RayQuery` + SDF) + Slang SPIR-V Shaders | [m1_graphics_spec.md](./m1_graphics_spec.md) | `~150 KB` |
| Procedural 8-Material PBR Graphs + SDF/CSG Worlds + Toy-Story Cast & Weapons | [m1_graphics_spec.md](./m1_graphics_spec.md) | `~210 KB` |
| 16-Player UDP Netcode + Lag Comp + Deathmatch Modes + Built-In Net-Sim | [m2_netcode_spec.md](./m2_netcode_spec.md) | `~52 KB` |
| 3D Spherical Hi-Fi Audio (Atmos + Open-HRTF + Mastering + Synths + 8 Songs) | [m3_audio_spec.md](./m3_audio_spec.md) | `~78 KB` |
| 8-Level Campaign Seeds, Ally/Enemy AI, 3-Phase Santa Boss, Vector HUD & Menus | `m4_campaign_spec.md` *(this doc)* | `~135 KB` |
| **Grand Total Uncompressed Projection** | **All Milestones M0–M4** | **`~765 KB`** |
| **Hardcore Demoscene Ceiling** | **≤ 1 MB Cap** | **`1,024 KB`** *(**~259 KB safety margin!**)* |

---

## 6. M4 Exit Criteria (Ship-Ready Definition of Done)
1. **Complete Playthrough:** Player can play start-to-finish from **L1 Border of the North Pole** → **L2 Befriend Giant Pterodactyl** → **L3/L5/L7 Pure 6DoF Map-Piece Flights** → **L6 Clockwork Toy Madness** → **L8 Santa 3-Phase Final Boss** → Ending Celebration with zero soft-locks.
2. **Strict Mode Separation Verified:** Zero mixed FPS/6DoF levels anywhere in Campaign or Deathmatch.
3. **Final GitHub Actions CI Audit:** Automated Windows x64 + Linux x64 builds pass all headless physics/netcode/audio tests with final executable strictly **≤ 1,024 KB**!

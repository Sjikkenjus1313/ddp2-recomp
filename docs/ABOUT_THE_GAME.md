# About *DoDonPachi II: Bee Storm* (怒首領蜂II / 蜂暴)

![DoDonPachi II: Bee Storm Tactical Banner](images/bee_storm_banner.jpg)

> **A quick, easy-to-read guide** to the fascinating history behind *DoDonPachi II: Bee Storm*, how its 3 arcade ROM revisions and 6 regional editions differ, how its unique gameplay mechanics work, and how the IGS PGM arcade hardware powers it.

---

## 1. Development History — The Game That Saved CAVE

*DoDonPachi II: Bee Storm* (2001) holds one of the most unusual and important stories in shoot-'em-up history:

- **The Only *DonPachi* Not Developed by CAVE**: Rather than being developed in-house by Tokyo's CAVE, *Bee Storm* was created in Taiwan by **IGS (International Games System)** under an official license from CAVE to showcase IGS's custom **PolyGame Master (PGM)** arcade motherboard.
- **How It Kept CAVE in the Arcades**: In 2001, CAVE was struggling to find publishers and was seriously considering leaving the arcade business altogether after *Progear*. When *DoDonPachi II: Bee Storm* debuted across Asia and then Japan (published by **Capcom**), it became an immediate arcade hit—reaching **#8 on *Game Machine*'s Japanese arcade earnings chart** in August 2001. Its success convinced CAVE to stay in the arcade market **and** adopt IGS's PGM hardware for their legendary next-generation classics: *DoDonPachi DaiOuJou*, *Ketsui*, and *Espgaluda*!
- **Key IGS Development Team (2001)**:
  - **Director**: WHY
  - **Producer**: Vee
  - **Programmers**: Laisam, Hawk Chen
  - **Game Designer**: Yan `[Bastard]`
  - **Art Team**: MULDER, Swallow, Yang, GUN, Pipy, Kai, C.S.Y, Debby, JOB

---

## 2. Ships & Combat Styles

![Starfighter Blueprint — Type-A, Type-B, and Type-C](images/bee_storm_ships.jpg)

Before launching into Stage 1, you choose **one of 3 starfighters** and **one of 2 weapon styles**:

### The Three Starfighters
| Ship | Spread Coverage | Movement Speed | Difficulty Rating | Playstyle |
|---|---|---|---|---|
| **Type-A** *(Red)* | **270° Wide Fan** | Slow | Easy | Sweeps entire waves effortlessly; forgiving positioning for beginners. |
| **Type-B** *(Blue)* | **90° Narrow Beam** | Fast | Hard | High concentrated forward damage + blazing speed for dodging dense bosses. |
| **Type-C** *(Green)* | **180° Dual Pods** | Medium | Normal | Balanced speed and angled coverage; versatile across all 7 stages. |

### Bomb Style vs. Energy Style
| Style | How It Works | Best For |
|---|---|---|
| **Bomb Style** *(Classic)* | Starts with **5 stock Spread Bombs** (replenished by Bomb item pickups). Pressing **B** cancels every enemy bullet onscreen into point items, deals massive area damage, and grants invulnerability. | Survival runs & learning the stages for a 1-Credit Clear (1CC). |
| **Energy Style** *(Graze / Scoring)* | Replaces stock bombs with a rechargeable **Energy Gauge**. **Grazing** enemy bullets fills the bar (even the same bullet can be grazed repeatedly!). When full, pressing **B** unleashes a devastating **Hyper Laser** that cancels bullets and skyrockets your Hit Chain. *(Pro Tip: you can keep grazing **during** an Energy Bomb to walk out with another full bar immediately! Bomb pickups award +50,000 bonus points.)* | High-score chasing & reaching the **400,000,000 pt** Stage 7 TLB threshold! |

### Arcade Controls
- **Button A (Tap)**: Standard Spread Shot.
- **Button A (Hold)**: Focused Laser + close-range damage Aura around your ship (slows ship speed for micro-dodging).
- **Button B**: Spread Bomb *(Bomb Style)* or Energy Hyper Laser *(Energy Style)*.
- **Button C**: Built-in Rapid-Fire for Spread Shot.
- **Button D / Start *(ver. 102 only)***: Cycles your ship's **Option Formation** (`Type-A → Type-B → Type-C`) mid-flight!

---

## 3. Scoring, Chaining & Secret Stage 7 (Hibachi TLB)

*Bee Storm* puts its own energetic spin on classic *DoDonPachi* scoring:

- **Decaying Hit Chain**: In CAVE's original *DoDonPachi*, letting the chain timer run out drops your combo instantly to zero. In *Bee Storm*, the chain **rapidly counts down** instead—giving you a tense split-second window to destroy another enemy and rescue your combo!
- **Bee Medals**: Hidden inside destructible ground structures across every stage. Unlike later games, Bee Medals award a clean flat **20,000 points** each.
- **Three Game Modes**:
  - **Combat Mode**: The full arcade experience (6 stages + secret Stage 7).
  - **Practice Mode**: Shortened 4-stage beginner course.
  - **Internet Rank Mode**: Full 6-stage (+ Stage 7) scoring run that generated a leaderboard password code for IGS's official 2001 online rankings.
- **No Second Loop — Secret Stage 7 (*The Truth — Hibachi*)**:
  - Instead of a 2nd loop, scoring **400,000,000 points** in Combat or Internet Rank mode unlocks the secret 7th stage and its iconic true final boss, **Hibachi**!

### The 7 Stages
1. **Stage 1**: *Waking of Insects*
2. **Stage 2**: *Attack*
3. **Stage 3**: *Soar*
4. **Stage 4**: *Invasion*
5. **Stage 5**: *Imprisonment*
6. **Stage 6**: *The End*
7. **Stage 7 *(Secret — 400M pts)***: *The Truth* *(Hibachi TLB)*

---

## 4. How the ROM Versions (`ver. 100` / `101` / `102`) & 6 Regions Differ

*DoDonPachi II: Bee Storm* was shipped in **3 program revisions × 6 regions = 18 official arcade sets**—all 18 are supported natively in `ddp2-recomp`!

### Program Revisions (68000 ROM)
| Revision | Release Date | 68000 ROM (`CRC32`) | Key Gameplay & Technical Differences |
|---|---|---|---|
| **ver. 102** *(Recommended)* | Sep 10, 2001 | `v102.u8` (`5a9ea040`) | **Major gameplay upgrade**: Adds a **4th Action Button** (mapped to both **Button D** and **Start**) that lets you **cycle through all three ships' Option Formations (`Type-A → Type-B → Type-C`) mid-stage!** Also includes recolored sprites, adjusted enemy spawns, and visual refinements. |
| **ver. 101** | Jul 10, 2001 | `v101_16m.u8` (`5e5786fd`) | Intermediate summer 2001 revision with early balance adjustments; retains the original 3-button layout. |
| **ver. 100** | May 21, 2001 | `v100_u8.u8` (`0c8aa8ea`) | Original launch revision with the initial 3-button layout, original sprite palettes, and early enemy wave scripting. |

### The 6 Regional Editions (Controlled by the IGS027A ARM7 Chip)
Unlike many arcade boards that use DIP switches for region, *Bee Storm* stores its region identity inside the cartridge's custom **IGS027A (ARM7TDMI) protection MCU** (`16 KB` internal ROM). Changing the region ROM automatically changes:
- **On-screen language** (English, Japanese, Traditional/Simplified Chinese, or Korean)
- **Title screen branding** (*DoDonPachi II: Bee Storm*, *怒首領蜂II*, *蜂暴*, etc.)
- **Stage titles, boss names, and attract-mode text**

| Region | Archive (`ver. 102`) | Language | IGS027A Internal ROM |
|---|---|---|---|
| **World** | `ddp2.zip` | English | `ddp2_igs027a_world.bin` |
| **Japan** | `ddp2j.zip` | Japanese | `ddp2_igs027a_japan.bin` |
| **Hong Kong** | `ddp2hk.zip` | Chinese / English | `ddp2_igs027a_hongkong.bin` |
| **Korea** | `ddp2k.zip` | Korean | `ddp2_igs027a_korea.bin` |
| **Taiwan** | `ddp2t.zip` | Traditional Chinese | `ddp2_igs027a_taiwan.bin` |
| **China** | `ddp2c.zip` | Simplified Chinese | `ddp2_igs027a_china.bin` |

---

## 5. Inside the IGS PGM Arcade Hardware & Static Recompilation

```mermaid
flowchart LR
    M68K["Motorola 68000 (20 MHz)\nStatic Recompiler -> Native C++20"]
    ARM7["IGS027A ARM7TDMI (20 MHz)\nRegion & Protection MCU (+ --arm7 Pass)"]
    VDP["IGS023 2D VDP (448x224 @ 59.19Hz)\n32x32 BG + Zoom Sprites + 8x8 TX"]
    SND["Z80 (8.47 MHz) + ICS2115\n32-Voice WaveFront PCM Synth"]
    HOST["ddp2-recomp Tactical Shell\nxBR/Scale2x/CRT + M2 Gadgets + Replays"]

    M68K <--> ARM7
    M68K --> VDP
    M68K --> SND
    VDP --> HOST
    SND --> HOST
```

- **Main CPU**: 20 MHz Motorola 68000 running the game engine, bullet patterns, and scoring. `ddp2_recomp` statically lifts all ~67,500+ game instructions into native C++20 shards verified at **100.000% parity** against the Musashi reference core.
- **Protection MCU**: Custom **IGS027A** (20 MHz ARM7TDMI executing both 32-bit ARM and 16-bit Thumb code), now also supporting an optional `--arm7` static recompilation pass.
- **Video Chip (IGS023)**: Native `448×224` framebuffer rotated 270° CCW (`224×448` displayed at classic `3:4` arcade CRT aspect), featuring 32×32 scrolling backgrounds with rowscroll, hardware sprite scaling/zooming, and crisp 8×8 text overlays.
- **Audio Subsystem**: Z80 sound CPU driving an **ICS2115 WaveFront** 32-voice hardware wavetable synthesizer (the same family of chip made famous by the Gravis UltraSound!).

---

## 6. Using Practice Mode & Replays

### Stage & Boss Practice Bookmarks (3 Easy Steps)
Because `ddp2-recomp` does not ship copyrighted savestates, the 10 **Stage & Boss Practice Bookmarks** (`ST1` through `Stage 7: Hibachi`) start **`EMPTY`**:
1. **Bookmark a Spot (`EMPTY` → `SAVED`)**: Play normally until you reach a tough stage section or boss. Open **Pause (`Esc`) → `PRACTICE`**, highlight a row (e.g., `ST2B Stage 2 Boss Drill`), and press **`S`** (keyboard) or **`X`** (controller).
2. **Warp & Pin (`SAVED` → `PINNED`)**: Select any **`SAVED`** bookmark and press **`Enter`** / **`A`** — you immediately warp to that exact moment and pin it as your active drill!
3. **1-Button Instant Retry (`[R]` / `[LB]`)**: Press **`R`** (keyboard) or **`LB`** (controller) **anytime during gameplay** to restart your **`PINNED`** drill in 1 frame without even opening a menu!

The right side of the **`PRACTICE`** tab also gives you 1-click **Training Tools** (**MAX Shot Power LV 4**, **Refill 5 Bombs & Full Energy**, **5 Lives**, **Invincible Drill Mode**, **Slow-Mo 50%/25%**) and **Deterministic Replay Recording & Playback (`.ddp2rep`)**.

---

## 7. Hidden Secrets, Unlockables & Official Soundtrack (*SCDC-00126*)

### Hidden Arcade Secrets
- **Stage 4 Hidden 1UP (The Only Extend in the Arcade ROM)**: *Bee Storm* does not award score-based 1UP extends by default in the arcade ROM! In **Stage 4**, destroy **every fence post** in the first series of fences (only the posts are required—destroying the connecting walls is optional), then destroy the hidden spider enemy tucked behind the wall to make the game's sole **1UP** icon appear! *(In `ddp2-recomp` v1.2, you can also optionally enable Score-Based Bonus Extends — `10M`, `20M`, `50M`, `100M`, or `Every 50M` — directly in Settings or Pause → Gameplay!)*
- **Hidden Golden Bee Medals**: Sweep your focused **Laser** over hidden destructible ground structures across every stage to uncover Golden Bees for bonus points and end-of-stage rewards.
- **Japan vs. World/Korea Region Secret (Stages 4 & 5)**: On Japanese ROMs (`ddp2j`), the hexagonal turrets in Stages 4 and 5 spawn **Orange** (dropping no power items, making them ideal for prolonged Energy grazing); on World/Korea/Asia revisions they turn **Green**.
- **Stage 7 — *The Truth* (Hibachi TLB)**: Normally requires **400,000,000 points** by the end of Stage 6. In `ddp2-recomp` v1.2, you can also toggle **Stage 7 Hibachi TLB Unlock** directly in **Settings / Pause → Gameplay** to practice or fight Hibachi anytime!

### Official 20-Track Soundtrack — *BEE STORM / DODONPACHI SOUND TRAX (SCDC-00126)*
Displayed live in the Right M2 Sidebar (**NOW PLAYING**) and browsable inside **Pause → `GAMEPLAY` → Soundtrack Jukebox**:

| # | Official English Title | Japanese Title | Scene | Duration |
|---:|---|---|---|---|
| 01 | **Opening Demo** | オープニング デモ | Attract / Intro | 0:39 |
| 02 | **Mode Select** | モードセレクト | Combat / Internet Rank | 0:22 |
| 03 | **Airship Select** | 自機セレクト | Type-A / B / C Select | 0:53 |
| 04 | **Awakening ~ NIGHTMARE** | 覚醒 (ステージ1) ~ 夢魔 | Stage 1 / BOSS BEE | 1:12 |
| 05 | **Move Out** | 出撃 (ステージ2) | Stage 2: Attack | 2:06 |
| 06 | **DEEP FEAR** | 戦慄 (DEEP-FEAR) | Stage 2 Boss: PATROL BEE | 2:40 |
| 07 | **Flight** | 飛翔 (ステージ3) | Stage 3: Soar | 2:10 |
| 08 | **DRAGNET** | 天羅 (DRAGNET) | Stage 3 Boss: HEX COMB | 1:34 |
| 09 | **Invasion** | 侵襲 (ステージ4) | Stage 4: Invasion | 2:30 |
| 10 | **SNARE** | 地網 (SNARE) | Stage 4 Boss: CRAZY BEE | 2:26 |
| 11 | **Imprisonment** | 禁錮 (ステージ5) | Stage 5: Imprisonment | 2:41 |
| 12 | **PANIC** | 驚愕 (PANIC) | Stage 5 Boss: ARMED BEE | 3:41 |
| 13 | **End** | 終結 (ステージ6) | Stage 6: The End | 2:35 |
| 14 | **DEEP BLUE** | 深藍 (DEEP-BLUE) | Stage 6 Boss: MATRIX BEE | 1:54 |
| 15 | **Conspiracy (Fake Ending)** | 陰謀 (偽エンディング) | Stage 6 Normal Clear | 0:14 |
| 16 | **Truth (Stage 7)** | 真相 (ステージ7) | Stage 7: The Truth | 0:37 |
| 17 | **UNKNOWN (Secret Bee)** | 陰霾 (UNKNOWN) | Stage 7 TLB: SECRET BEE | 2:10 |
| 18 | **Truth (True Ending)** | 真相 (真エンディング) | True Ending (TLB Clear) | 0:23 |
| 19 | **Staff Roll** | スタッフロール | Credits | 1:19 |
| 20 | **Name Entry** | ネームエントリー | High Score Entry | 0:38 |

---

## 8. Difficulty Modes: Arcade Operator vs. Recomp Overdrive

All difficulty settings in `ddp2-recomp` keep the IGS PGM clock **strictly locked at `59.1856 Hz`** so gameplay timing and music remain 100% authentic and stutter-free. In **Settings** or **Pause → `GAMEPLAY`**, you choose both a **Difficulty Level** (`Easy` / `Normal` / `Hard` / `Very Hard`) and a **Difficulty Mode**:

### 1. `ARCADE (IGS Operator ROM)` *(Default — Genuine 2001 Arcade Behavior)*
Directly writes the verified IGS PGM hardware Operator Menu SRAM byte (**`0x803807`**) without altering enemy HP or player perks:
- **EASY (`0x00`)**: Original IGS Easy — gentler bullet speeds, lower firing rates, and softer rank progression.
- **NORMAL (`0x01`)**: Official arcade default — 100% pure untouched arcade cabinet behavior.
- **HARD (`0x02`)**: Original IGS Hard — faster enemy bullets, denser patterns, and steeper rank.
- **VERY HARD (`0x03`, Arcade "Hardest")**: Maximum native IGS bullet speed, firing frequency, and rank.

### 2. `RECOMP (Overdrive Rules)` *(Custom `ddp2-recomp` Balance Mode)*
Keeps the ROM's base patterns on **Normal (`0x01`)** and applies clean, balanced combat modifiers:
- **EASY *(Novice)***: Enemy & Boss HP **`-25%`**, fresh runs start at **Shot Power LV 2**, and the Energy gauge charges **`+25%` faster** when grazing.
- **NORMAL *(Arcade Pure)***: Zero modifications — identical to pure Arcade Normal.
- **HARD *(Veteran)***: Enemy & Boss HP **`+25%`**, Energy gauge charges **`-15%` slower**.
- **VERY HARD *(Maniac)***: Enemy & Boss HP **`+50%`**, Energy gauge charges **`-30%` slower**, and Bomb Style runs start with **2 stock bombs** instead of 3.

### 3. `COMBINED (Operator + Recomp)`
Stacks **both** engines together — genuine IGS Operator bullet patterns/rank (`0x803807`) **plus** Recomp Overdrive HP, Energy, and Bomb rules!

*(Note: **Starting Lives (`1–5`)**, **Score-Based Bonus Extends (`10M`–`Every 50M`)**, and **Stage 7 Hibachi TLB Unlock** work cleanly across all three Difficulty Modes.)*

> **Tip:** You can also browse an interactive **8-page illustrated version** of this guide directly inside the Launcher and Pause Menu under **ABOUT THIS GAME**!

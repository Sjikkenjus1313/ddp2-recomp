# ddp2-recomp — DoDonPachi II: Bee Storm Native PC Static Recompilation (v1.3.0)

![DoDonPachi II: Bee Storm Tactical Banner](docs/images/bee_storm_banner.jpg)

A clean-room **Native PC Static Recompiler & IGS PGM Runtime** for **DoDonPachi II: Bee Storm** (IGS PGM arcade hardware, 2001) — built to honor the game and its developers — featuring **Arrange Mode**, **Black Label**, and **Death Label** modes with an **Audio-Decoupled CAVE Dynamic Slowdown Engine**, a **4K High-DPI Armored Steel + CRT Radar Tactical UI** in **5 Languages** (English / 日本語 / 한국어 / 繁體中文 / 简体中文), **M2 ShotTriggers–inspired** widescreen gadgets verified across **all 18 sets (V1.00 / V1.01 / V1.02 × 6 regions)**, **Full Dual-Direction TATE (`270° CCW` / `90° CW`)**, **Instant Stage 7 Hibachi TLB Unlock**, **In-Menu Difficulty / Starting Lives / Score Extends**, **Stage/Boss Practice Lab**, **Deterministic Replays (`.ddp2rep`)**, and an **illustrated 10-page 5-language "About This Game" encyclopedia**.

> ### 🧪 Community Testing & Feedback Welcome!
> **v1.3.0** is a major milestone release and we would love for shmup fans to test it! There may still be minor edge-case bugs (for example, occasional Energy bar variance on the side gadget), so **all bug reports, compatibility notes, and feature suggestions are warmly welcome** on [GitHub Issues](https://github.com/Sjikkenjus1313/ddp2-recomp/issues).

> ### 📖 [Read "About This Game" (History, Ships, Mechanics, ROM Versions, Secrets & Official OST)](docs/ABOUT_THE_GAME.md)
> *(Also available directly inside the Launcher and Pause Menu under **ABOUT THIS GAME** — 10 illustrated pages in 5 languages!)*

> ### Legal Notice — Own Legal ROMs Required
> **This repository and its GitHub Releases contain ZERO copyrighted ROM files, BIOS files, graphics, audio, or pre-recompiled game code.**
> To play, you must supply your own **legally obtained** MAME-format arcade ROM dumps (`ddp2.zip` and `pgm.zip`, plus any optional version/region clones). Never distribute copyrighted ROMs or locally compiled `ddp2_native.exe` binaries.

---

## Highlights (v1.3.0 — Arrange / Black Label / Death Label Edition)

- **4 Complete Game Modes (`Arcade`, `Arrange`, `Black Label`, `Death Label`) — Across All 18 ROM Versions & 6 Regions**:
  - **`ARCADE`**: Authentic 2001 arcade gameplay with selectable **Arcade Operator** (`0x803807` SRAM), **Recomp Overdrive**, or **Combined** difficulty rules (`Easy` / `Normal` / `Hard` / `Very Hard`).
  - **`ARRANGE MODE`**: Start every run at **MAX Shot Power (LV 4)**, respawn at **LV 3**, **2.0× Hyper Energy charge**, **+2 Bombs per stage clear**, **+40% Boss HP**, built-in **20M / 60M / 120M / 200M extends**, and optional drop-in custom **WAV Arrange Soundtrack** (`<rom_dir>/music/arrange/track_01.wav .. 20`, auto-resampled to 44.1 kHz stereo while keeping authentic arcade SFX/voices!).
  - **`BLACK LABEL`**: CAVE-inspired maniac remix with boosted native rank, **+2% to +12% audio-decoupled pace**, **+20% to +70% enemy/boss HP**, **1.25× Energy graze charge**, **Stage 7 Hibachi TLB unlocked**, and **dense CAVE dynamic slowdown**.
  - **`DEATH LABEL`**: Ultra-hell challenge locking native **ROM Hardest (3)**, **+8% to +20% audio-decoupled turbo**, **+50% to +130% enemy/boss HP**, **1-Bomb start on Hard/Very Hard**, **0.85× Energy charge**, **Stage 7 Hibachi TLB unlocked**, and **extreme bullet-curtain CAVE slowdown**.
- **Audio-Decoupled CAVE Dynamic Slowdown & Wall-Clock Audio Sync**:
  - Emulates classic CAVE sprite-density slowdown (`Auto` / `Light` / `Heavy` / `Off`) while **wall-clock measuring Z80 (8.4672 MHz) and ICS2115 (44.1 kHz)** every frame — keeping music and SFX 100% pitch-perfect and stutter-free across Death Label turbo, heavy slowdown, and stage transitions.
- **4K High-DPI Armored Steel + CRT Radar Tactical UI & Fullscreen Launcher**:
  - Launches cleanly in **Fullscreen Desktop** with crisp HiDPI TrueType rendering across **1080p and 4K displays**, custom 3D Bee & Fighter emblems, and full Keyboard / GameController / USB Arcade Stick navigation across every menu.
  - Full **5-Language Localization** (**English**, **日本語**, **한국어**, **繁體中文**, **简体中文**, plus **Auto** region match) including the complete **10-page illustrated "About This Game" encyclopedia**.
- **Hardware-Verified V1.00 / V1.01 / V1.02 Support & Exact Game-Screen M2 Gadgets**:
  - Built-in hardware-verified 68000 RAM maps for **all 3 arcade revisions** (`v1.02`, `v1.01`, `v1.00`) plus **direct IGS023 TX HUD VRAM synchronization** so **Reserve Lives**, **Bombs**, and **Style (Bomb vs. Energy)** match the game screen **1-to-1** on every version and region.
  - **Left Sidebar**: Total Score, Hi-Score, **Per-Mode & Per-Difficulty Stage Personal Bests (`S1–S7`)**, exact **Lives (`xN` / `LAST SHIP`)**, **4-Level Shot Power Meter**, exact **Bombs / Energy Gauge**, Active Savestate Slot (`0–9`), and QoL status.
  - **Right Sidebar**: **Boss & Midboss Vitality Meter** (separate Core HP + Destructible Sub-Parts HP bar + multi-phase tracking), **7-Stage Progress Ladder**, Live 8-Way Arcade Stick & Button Monitor, and **Live "NOW PLAYING" Official 20-Track OST Ticker** (*BEE STORM / DODONPACHI SOUND TRAX — SCDC-00126*).
- **Dual-Direction TATE (`270° CCW` / `90° CW`), Zoom (`75%–150%`), Multithreaded HD Filters & Practice Lab**:
  - Aspect-locked Cave Xbox 360–style Zoom, **Sharp Bilinear**, multithreaded **Scale2x / xBR-Lite HD / CRT Phosphor**, **10 Named Stage & Boss Practice Presets** (`R` / `LB` instant retry), **Invincible Drill**, **Slow-Mo (50%/25%)**, **CRC32-verified Replays (`.ddp2rep`)**, **Top-10 Local Scoreboard (`RECORDS`)**, and **In-Menu Controls Remapper**.
- **MC68000 & Optional ARM7TDMI → C++20 Static Recompiler (`ddp2_recomp`)**:
  - Statically lifts your legally owned 68000 program ROMs (`v102.u8` / `v101_16m.u8` / `v100_u8.u8`) + PGM BIOS into native C++20 (`100.000%` Musashi parity), plus optional `--arm7` static lifting for the **IGS027A ARM7TDMI** MCU!

---

## Option 1 — Quick Start Using the Prebuilt GitHub Release (Windows x64 / Linux x64)

1. Download **`ddp2-recomp-v1.3.0-windows-x64.zip`** (or `linux-x64.tar.gz`) from the [Releases](https://github.com/Sjikkenjus1313/ddp2-recomp/releases) page and extract it anywhere (e.g. `C:\Games\ddp2-recomp\`).
2. Copy your own **legally obtained** ROM ZIP files into the extracted folder (or into its `roms/` subfolder):
   - **`pgm.zip`** (IGS PGM System BIOS — required)
   - **`ddp2.zip`** (DoDonPachi II: Bee Storm World ver. 102 — parent set, required)
   - *(Optional)* Any of the other 17 regional/version clone ZIPs (`ddp2j.zip`, `ddp2101.zip`, `ddp2100.zip`, etc. — see table below).
3. Double-click **`ddp2_shell.exe`**!
   - The **Bee Storm Tactical Launcher** opens automatically in Fullscreen, verifies your ROMs via CRC32, and highlights every ready set.
   - Select your version/region, pick your mode (`Arcade` / `Arrange` / `Black Label` / `Death Label`), and press **Enter / A / Start** to play!

> **Note:** The prebuilt release contains only clean-room executables (`ddp2_shell.exe`, `ddp2_recomp.exe`, `ddp2_viewer.exe`) and open-source SDL2/MinGW runtime DLLs — zero copyrighted game code. To compile your own 100% statically recompiled `ddp2_native.exe` from your legal ROMs, follow **Option 2** below.

---

## Option 2 — Build Native Statically-Recompiled `ddp2_native.exe` Locally (Windows MSYS2 UCRT64)

Prerequisites in **MSYS2 UCRT64**:
```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-SDL2 git
```

Clone, statically recompile all detected ROM versions (`v102` / `v101` / `v100`) into native C++20, verify 240-frame parity, and package a portable Windows folder:
```bash
git clone https://github.com/Sjikkenjus1313/ddp2-recomp.git
cd ddp2-recomp
./build_recomp_windows.sh "C:/Path/To/Your/ROMs"
./package_windows.sh "C:/Path/To/Your/ROMs"
```
You can then double-click **`ddp2_native.exe`** directly in Windows Explorer inside your ROM folder!

### Building on Linux (Ubuntu / Debian)
```bash
sudo apt-get install build-essential cmake ninja-build libsdl2-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/ddp2_shell /path/to/your/roms
```

---

## Supported ROM Sets (All 18 Versions & Regions)

All archives are standard MAME merged/split `.zip` format (or loose files in the same folder) verified automatically by IEEE 802.3 CRC32:

### Required System BIOS (`pgm.zip`)
| File | Region | Size | CRC32 | Notes |
|---|---|---|---|---|
| `pgm_p02s.u20` *(or `pgm_p01s.u20` / `pgm_p01s.rom`)* | `maincpu` | 128 KB | `78c15fa2` *(V2)* / `e42b166e` *(V1)* | PGM BIOS V2 default |
| `pgm_t01s.rom` | `igs023:tile` | 2 MB | `1a7123a0` | Shared BIOS tiles |
| `pgm_m01s.rom` | `ics2115` | 2 MB | `45ae7159` | Shared BIOS audio |

### Shared Game Media (`ddp2.zip`)
| File | Region | Size | CRC32 |
|---|---|---|---|
| `v100_210.u23` | `igs027a:ext` | 128 KB | `06c3dd29` |
| `pgm_t1300.u21` | `igs023:tile` | 8 MB | `e748f0cb` |
| `pgm_a1300.u1` | `igs023:sprcol` | 8 MB | `fc87a405` |
| `pgm_a1301.u2` | `igs023:sprcol` | 8 MB | `0c8520da` |
| `pgm_b1300.u7` | `igs023:sprmask` | 8 MB | `ef646604` |
| `pgm_m1300.u5` | `ics2115` | 4 MB | `82d4015d` |

### Version Program ROMs (68000) & 6-Region Protection ROMs (IGS027A)
| Version | 68000 Program ROM (2 MB) | CRC32 | World | Japan | Hong Kong | Korea | Taiwan | China |
|---|---|---|---|---|---|---|---|---|
| **ver. 102** | `v102.u8` | `5a9ea040` | `ddp2.zip` | `ddp2j.zip` | `ddp2hk.zip` | `ddp2k.zip` | `ddp2t.zip` | `ddp2c.zip` |
| **ver. 101** | `v101_16m.u8` | `5e5786fd` | `ddp2101.zip` | `ddp2101j.zip` | `ddp2101hk.zip` | `ddp2101k.zip` | `ddp2101t.zip` | `ddp2101c.zip` |
| **ver. 100** | `v100_u8.u8` | `0c8aa8ea` | `ddp2100.zip` | `ddp2100j.zip` | `ddp2100hk.zip` | `ddp2100k.zip` | `ddp2100t.zip` | `ddp2100c.zip` |

You only need `pgm.zip` + `ddp2.zip` to play **World ver. 102** — adding any additional clone ZIPs automatically unlocks them in the Launcher!

---

## Controls & Hotkeys

| Keyboard | Controller / Arcade Stick | Action |
|---|---|---|
| `Arrows` / `WASD` | D-Pad / Left Stick / Hat | P1 8-Way Movement & Menu Navigation |
| `Z` / `J` / `Space` | `A` / Button 0 | **Button A** — Shot (tap) / Laser (hold) |
| `V` / `LShift` | `X` / `RT` / Button 3 | **Rapid-Fire Shot A** (frame-accurate Autofire) |
| `X` / `K` | `B` / Button 1 | **Button B** — Bomb |
| `C` / `L` | `Y` / `RB` / Button 2 | **Button C** — Energy / Hyper |
| `5` / `Tab` | `Back` / `Select` | Insert Coin (Free Play ON by default) |
| `1` / `Enter` | `Start` | Player 1 Start |
| `Esc` / `P` / `F5` | `Guide` or `Back + Start` | **Pause Menu** (10-Slot Savestates, Screen Size Zoom, Aspect Ratio, QoL) |
| `F2` | *(via Pause Menu)* | **Arcade Operator Menu** (Hardware DIPs + Raw PGM Test Menu) |
| `F1` / `F9` | `L3` / `R3` | **Quick-Save** / **Quick-Load** Active Slot (`0–9`) |
| `[` / `]` | — | Cycle Active Savestate Slot (`0–9`) |
| `Alt+Enter` | — | Toggle **Fullscreen Desktop** |
| `M` | — | Toggle **M2 ShotTriggers Side-Panel Gadgets** |
| `F10` / `F11` | — | Practice Slow-Mo (`100%`/`50%`/`25%`) / Cycle Autofire Rate |
| `H` / `G` / `I` | — | Hitbox Overlay / CRT Scanlines / Integer Scaling |
| `-` / `=` / `F6` | — | Master Volume Down / Up / Mute |
| `F3` / `F4` / `F12` | — | Soft Reset / Toggle TATE-Landscape / Save BMP Screenshot |

---

## CLI Utilities

```bash
# Verify ROM sets & CRC32s without opening a window
./ddp2_viewer "path/to/roms" --verify-only

# Inspect IGS023 tile/sprite ROM sheets interactively
./ddp2_viewer "path/to/roms"

# Lift your legally owned ROMs to sharded C++20 for local native compilation
./ddp2_recomp "path/to/roms" --out ./generated --all-versions --shards 32
```

---

## License

Released under the [MIT License](LICENSE). See `LICENSE` for third-party library attributions and legal notices.

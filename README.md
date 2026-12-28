# ddp2-recomp — DoDonPachi II: Bee Storm Native PC Static Recompilation (v1.4.1)

![DoDonPachi II: Bee Storm Tactical Banner](docs/images/bee_storm_banner.jpg)

A clean-room **Native PC Static Recompiler & IGS PGM Runtime** for **DoDonPachi II: Bee Storm** (IGS PGM arcade hardware, 2001) — built to honor the game and its developers — featuring **Overhauled Arrange Mode (with 20%–100% Boss Magnet Tracking)**, **Black Label (200–300% Cadence)**, and **Death Label (300–400% Cadence + Predictive Lead Aim)** powered by a **Zero-FPS-Change IGS027A ARM7 Dynamic Bullet Engine**, **Ship-Aware Firepower Balance**, an **Audio-Decoupled CAVE Dynamic Slowdown Engine**, a **4K High-DPI Armored Steel + CRT Radar Tactical UI** with **2× HiDPI Bold Noto Sans CJK** fonts in **5 Languages** (English / 日本語 / 한국어 / 繁體中文 / 简体中文), **3D Metallic M2 ShotTriggers–inspired** widescreen gadgets verified across **all 18 sets (V1.00 / V1.01 / V1.02 × 6 regions)**, **Full Dual-Direction TATE**, **XInput LT/RT & DirectInput Arcade Stick Support**, **Instant Stage 7 Hibachi TLB Unlock**, **Stage/Boss Practice Lab**, **Deterministic Replays (`.ddp2rep`)**, and an **illustrated 11-page 5-language "About This Game" encyclopedia** (including a creator tribute letter).

> ### 🧪 Community Testing & Feedback Welcome!
> **v1.4.1** delivers a huge gameplay, visual, and controller upgrade based on community feedback (fixing GitHub Issues **#1** and **#2**!). As always, **all bug reports, compatibility notes, and feature suggestions are warmly welcome** on [GitHub Issues](https://github.com/Sjikkenjus1313/ddp2-recomp/issues).

> ### 📖 [Read "About This Game" (History, Ships, Mechanics, ROM Versions, Secrets & Official OST)](docs/ABOUT_THE_GAME.md)
> *(Also available directly inside the Launcher and Pause Menu under **ABOUT THIS GAME** — 11 illustrated pages in 5 languages!)*

> ### Legal Notice — Own Legal ROMs Required
> **This repository and its GitHub Releases contain ZERO copyrighted ROM files, BIOS files, graphics, audio, or pre-recompiled game code.**
> To play, you must supply your own **legally obtained** MAME-format arcade ROM dumps (`ddp2.zip` and `pgm.zip`, plus any optional version/region clones). Never distribute copyrighted ROMs or locally compiled `ddp2_native.exe` binaries.

---

## Highlights (v1.4.1 — Dynamic Bullet Hell, Arrange Boss Magnet & HiDPI CJK Edition)

- **Zero-FPS-Change IGS027A ARM7 Dynamic Bullet Engine**:
  - Directly enhances the IGS027A ARM7 bullet pool while keeping hardware timing locked at a smooth **59.1856 Hz** (zero music pitch shift or audio stutter!):
  - **`BLACK LABEL`**: Dynamic pattern drift, **+1 to +2 spread splits**, **40–60% curving player-aimed snipers**, **200% / 225% / 250% / 300% enemy firing cadence**, **Ship-Aware Firepower (+15–30%)**, and **Stage 7 Hibachi TLB unlocked**.
  - **`DEATH LABEL`**: Ultra-hell challenge locking native **ROM Hardest (3)**, **3-way splits**, **300% / 325% / 350% / 400% firing cadence** (up to 4× shot frequency!), **60–80% predictive lead-intercept snipers** that anticipate your ship's movement vector, **1-Bomb start on Hard/Very Hard**, and **Stage 7 Hibachi TLB unlocked**.
- **Overhauled `ARRANGE MODE` (Boss Magnet Tracking + Authentic Waves + Lethal Risk-Reward)**:
  - **Arrange-Exclusive Boss Magnet Tracking (`20% / 45% / 70% / 100%`)**: End-level boss projectiles (standard shots, special orbs, wing turrets, and delayed blooms) lock onto and curve aggressively toward your ship — reaching **100% full magnet tracking on Very Hard**! *(All other modes — Arcade, Recomp Overdrive, Black Label, and Death Label — play without boss magnet tracking.)*
  - **Permanent True MAX Shot Power (`LV 5 MAX`)**: Hardware-verified 5-level shot power system (`LV 1..5 MAX`) stays locked at full **LV 5 MAX** from start through every death/respawn.
  - **Full 5/5 Bombs & Full 100% Energy on Start & Every Death**: Bomb Style starts with **5/5 live bombs** and restores **full 5/5** on every death; Energy Style starts at **100% Energy** and refills on every death.
  - **Authentic Stage-Script Flying-Enemy Multiplier (`+50% / +45% / +40% / +35%`)**: Replays the original creators' exact 22-byte stage script records for flying formations (zero synthetic enemies, zero overlapping ground turrets!) + **+20% to +100% denser enemy fire**.
  - **Top-Screen Bullet Graze Risk-Reward**: In Energy Style, flying higher toward the top of the playfield multiplies bullet-graze Energy recovery up to **3×** (`TOP GRAZE!`).
  - **Fever / Hyper Break & Minimal Honeycomb Cancels**: Point-Blank combat (+25% firepower) builds **FEVER** to trigger **HYPER BREAK (+50% firepower)**. Cancelled bullets transform 100% into real collectible **Golden Honeycombs**, kept to a minimal **30% → 10%** local ring (Midbosses, Boss Sub-Parts, Hyper Break — no auto-bomb shield!) so dodging remains genuinely tense and lethal.
  - **Optional Custom WAV Arrange Soundtrack**: Drop `track_01.wav .. 20` into `<rom_dir>/music/arrange/` (auto-resampled to 44.1 kHz stereo while preserving authentic arcade SFX/voices).
- **Ship-Aware Firepower Balance (`Auto / Arcade / Enhanced / Overdrive`)**:
  - Dynamically balances Type-A (wide), Type-B (narrow beam), and Type-C (balanced) damage against armored targets and dense Black/Death Label curtains without breaking native 68000 kill-blow logic.
- **Community Fixes (GitHub Issues #1 & #2) & Stability**:
  - **Fixed TATE vs. Landscape Semantics (#2)**: `Landscape` now properly means standard horizontal widescreen monitor with upright playfield + M2 side gadgets; `TATE` rotates for vertical monitors (`270° CCW` / `90° CW`), with seamless automatic config migration from v1.3!
  - **Fixed XInput LT/RT Triggers & DirectInput Arcade Sticks (#1)**: Full remapping support for XInput analog triggers (`PAD LT` / `PAD RT`) and raw DirectInput joystick axes/hats (`AX0+..`, `HAT-U/D/L/R`) on modern Xbox, PlayStation, and Mayflash/Fightstick controllers.
  - **Fixed Stage 1 Boss Freeze & Stuck Bonus Bees**: Proactive ARM7 free-slot reservation + boss-safe Honeycomb capping completely eliminates Stage 1 Boss freezes and stuck bees across all 18 versions and playstyles.
- **4K High-DPI 2× Bold CJK Fonts & 3D Metallic M2 Gadgets**:
  - Upgraded all non-English menus (**日本語**, **한국어**, **繁體中文**, **简体中文**) from 1-bit pixel glyphs to **2× HiDPI 4-bit anti-aliased Noto Sans CJK Bold** matching the crisp English typography on 1080p and 4K displays.
  - Upgraded the M2 sidebars with **3D metallic starfighter lives, bombs, and boss emblems**, exact **5-level Shot Power (`LV 1–5 MAX`)**, exact **TX HUD + RAM live synchronization** across all 18 sets (`v1.00 / v1.01 / v1.02`), and a **11-page 5-language "About This Game" encyclopedia** (featuring a heartfelt Thank-You Letter to the original IGS/CAVE creators).
- **Audio-Decoupled CAVE Dynamic Slowdown, Practice Lab & MC68000/ARM7 Static Recompiler**:
  - Wall-clock synced **Z80 (8.4672 MHz) + ICS2115 (44.1 kHz)** audio, **Zoom (`75%–150%`)**, multithreaded **Scale2x / xBR-Lite HD / CRT Phosphor**, **10 Named Stage & Boss Practice Presets**, **Deterministic Replays (`.ddp2rep`)**, **Top-10 Local Scoreboard**, and **`ddp2_recomp`** (`100.000%` Musashi parity + optional `--arm7` lifting).

---

## Option 1 — Quick Start Using the Prebuilt GitHub Release (Windows x64 / Linux x64)

1. Download **`ddp2-recomp-v1.4.1-windows-x64.zip`** (or `linux-x64.tar.gz`) from the [Releases](https://github.com/Sjikkenjus1313/ddp2-recomp/releases) page and extract it anywhere (e.g. `C:\Games\ddp2-recomp\`).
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

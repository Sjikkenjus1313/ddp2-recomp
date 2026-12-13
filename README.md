# ddp2-recomp — DoDonPachi II: Bee Storm Native PC Static Recompilation (v1.2.0)

![DoDonPachi II: Bee Storm Tactical Banner](docs/images/bee_storm_banner.jpg)

A clean-room **Native PC Static Recompiler & IGS PGM Runtime** for **DoDonPachi II: Bee Storm** (IGS PGM arcade hardware, 2001), featuring a **Multi-Language Bee Storm Tactical UI** (English / 日本語 / 한국어 / 繁體中文 / 简体中文), **M2 ShotTriggers–inspired** widescreen gadgets with **Live Soundtrack "Now Playing"** & **Lives Left**, **In-Menu Dual Difficulty Modes / Starting Lives / Score-Based Bonus Extends / Stage 7 Hibachi TLB Unlock**, **Local Top-10 Scoreboard & Per-Difficulty Stage Personal Bests**, **Multithreaded HD Pixel Filters** (including ultra-lightweight **Sharp Bilinear**), **Stage/Boss Practice Presets**, **Deterministic Replays (`.ddp2rep`)**, an **In-Menu Controls Remapper**, an **illustrated 8-page "About This Game" encyclopedia**, and full **18-set** (3 versions × 6 regions) support.

> ### 📖 [Read "About This Game" (History, Ships, Mechanics, ROM Versions, Secrets & Official OST)](docs/ABOUT_THE_GAME.md)
> *(Also available directly inside the Launcher and Pause Menu under **ABOUT THIS GAME**!)*

> ### Legal Notice — Own Legal ROMs Required
> **This repository and its GitHub Releases contain ZERO copyrighted ROM files, BIOS files, graphics, audio, or pre-recompiled game code.**
> To play, you must supply your own **legally obtained** MAME-format arcade ROM dumps (`ddp2.zip` and `pgm.zip`, plus any optional version/region clones). Never distribute copyrighted ROMs or locally compiled `ddp2_native.exe` binaries.

---

## Highlights (v1.2.0 — Complete Edition)

- **Dual Difficulty Engine (`Arcade Operator` vs. `Recomp Overdrive` vs. `Combined`), Starting Lives, Extends & Stage 7 TLB Unlock**:
  - Choose between **4 Difficulty Levels** (`EASY` / `NORMAL` / `HARD` / `VERY HARD`) and **3 Difficulty Modes** right inside **Settings** or **Pause → `GAMEPLAY`** (all locked to native `59.19 FPS`):
    - **`ARCADE (IGS Operator ROM)`**: Directly writes the verified IGS hardware SRAM byte (`0x803807`) for authentic 2001 arcade bullet speed, density, and rank!
    - **`RECOMP (Overdrive Rules)`**: Custom `ddp2-recomp` balance mode (enemy/boss HP scaling, Energy charge tuning, Novice LV2 start / Maniac 2-bomb start).
    - **`COMBINED (Operator + Recomp)`**: Stacks both engines together!
  - Plus **Starting Lives (`1–5`)**, **Score-Based Bonus Life Extends** (`OFF`, `10M`, `20M`, `50M`, `100M`, `Every 50M`), and **Stage 7 Hibachi TLB Unlock** — all working cleanly across every mode.
- **Multi-Language Menus for All 6 Supported Regions (Zero External Fonts)**:
  - Native crisp embedded **12×12 bitmap glyph atlas** supporting **English**, **Japanese (`日本語`)**, **Korean (`한국어`)**, **Traditional Chinese (`繁體中文`)**, and **Simplified Chinese (`简体中文`)**, with **`Auto`** mode automatically matching your selected ROM region (`World` / `Japan` / `Korea` / `Taiwan` / `Hong Kong` / `China`).
- **Fixed M2 ShotTriggers Sidebars + Lives Left + Live "Now Playing" Soundtrack**:
  - **Left Sidebar**: Total Score, Hi-Score, **Fixed Stage Score vs. Per-Difficulty Personal Best (`S1–S7` stage transitions tracked natively)**, prominent **LIVES LEFT (`xN` miniature fighter ship icons)**, active Difficulty Mode badge, **4-Level Shot Power Meter**, Bombs/Energy (calibrated for both Bomb Style & Energy Style), Hit Chain, Energy Gauge, Active Savestate Slot.
  - **Right Sidebar**: **Live Boss & Midboss HP Meter (`0–100%`, with multi-phase & Energy Blast stability)**, **Per-Difficulty 7-Stage Personal Best Progress Ladder (`S1–S7`)**, Live 8-Way Arcade Stick & Button Monitor, and **Live "NOW PLAYING" Official Soundtrack Strip** (*BEE STORM / DODONPACHI SOUND TRAX — SCDC-00126*, all 20 tracks + built-in **Soundtrack Jukebox** in Pause → `GAMEPLAY`).
- **Persistent Top-10 Local Scoreboard, 1CC Clear History & Per-Difficulty Stage PB Reset (`RECORDS` Tab)**:
  - Automatically logs every completed run per ROM set (`<set>_scoreboard.ini`) with **Score**, **Stage Reached**, **Difficulty**, **`1CC` / `TLB!` badges**, **Max Chain**, and **Date**, plus separate **Stage 1–7 Personal Bests per Difficulty Mode & Level** with a safe 2-press **Reset Stage Bests** button (in both Launcher → `RECORDS` and Pause → `GAMEPLAY`).
- **Smoother Multithreaded HD Visual Filters & Dual TATE Rotation (`270° CCW` / `90° CW`)**:
  - Adds ultra-lightweight **`Sharp Bilinear (Fast HD)`** for silky-smooth 60 FPS on any PC, plus **multithreaded parallel processing** for `Scale2x`, `xBR-Lite HD`, and `CRT Phosphor + Bloom` — paired with Cave Xbox 360–style `75%–150%` aspect-locked Zoom and both **270° CCW** and **90° CW** vertical TATE rotation directions!
- **Stage/Boss Practice Lab, Deterministic Replays (`.ddp2rep`) & Controls Remapper**:
  - **10 Named Stage & Boss Practice Presets** with 1-button `R` / `LB` instant retry, live Training Modifiers (**MAX Power LV 4**, **Refill Bombs/Energy**, **5 Lives**, **Invincible Drill Mode**, **Slow-Mo 50%/25%**), CRC32-verified `.ddp2rep` Replays, and full Keyboard / GameController / USB Arcade Stick remapping.
- **MC68000 & Optional ARM7TDMI → C++20 Static Recompiler (`ddp2_recomp`)**:
  - Statically lifts your legally owned 68000 program ROMs (`v102.u8` / `v101_16m.u8` / `v100_u8.u8`) + PGM BIOS into native C++20 (`100.000%` Musashi parity), plus optional `--arm7` static lifting for the **IGS027A ARM7TDMI** MCU!
- **Illustrated 8-Page "About This Game" Encyclopedia**:
  - Covers CAVE/IGS history, Type-A/B/C ships & Bomb/Energy styles, scoring/chaining, `v100`/`v101`/`v102` differences, IGS PGM hardware, Practice Mode & Replays guide, **Page 7: Hidden Secrets & Official 20-Track OST**, and **Page 8: Arcade Operator vs. Recomp Overdrive Difficulty Modes**.

---

## Option 1 — Quick Start Using the Prebuilt GitHub Release (Windows x64 / Linux x64)

1. Download **`ddp2-recomp-v1.2.0-windows-x64.zip`** (or `linux-x64.tar.gz`) from the [Releases](https://github.com/Sjikkenjus1313/ddp2-recomp/releases) page and extract it anywhere (e.g. `C:\Games\ddp2-recomp\`).
2. Copy your own **legally obtained** ROM ZIP files into the extracted folder (or into its `roms/` subfolder):
   - **`pgm.zip`** (IGS PGM System BIOS — required)
   - **`ddp2.zip`** (DoDonPachi II: Bee Storm World ver. 102 — parent set, required)
   - *(Optional)* Any of the other 17 regional/version clone ZIPs (`ddp2j.zip`, `ddp2101.zip`, `ddp2100.zip`, etc. — see table below).
3. Double-click **`ddp2_shell.exe`**!
   - The **Bee Storm Tactical Launcher** opens automatically, verifies your ROMs via CRC32, and highlights every ready set.
   - Select your version/region and press **Enter / A / Start** to play!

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

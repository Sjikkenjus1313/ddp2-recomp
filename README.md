# ddp2-recomp — DoDonPachi II: Bee Storm Native PC Static Recompilation (v1.0.0)

A clean-room **Native PC Static Recompiler & IGS PGM Runtime** for **DoDonPachi II: Bee Storm** (IGS PGM arcade hardware, 2001), featuring an **M2 ShotTriggers–inspired** widescreen UI, **Cave Xbox 360–style** aspect-locked TATE zoom, **10-slot visual savestate browser**, **live calibrated gameplay gadgets**, and full **18-set** (3 versions × 6 regions) support.

> ### Legal Notice — Own Legal ROMs Required
> **This repository and its GitHub Releases contain ZERO copyrighted ROM files, BIOS files, graphics, audio, or pre-recompiled game code.**
> To play, you must supply your own **legally obtained** MAME-format arcade ROM dumps (`ddp2.zip` and `pgm.zip`, plus any optional version/region clones). Never distribute copyrighted ROMs or locally compiled `ddp2_native.exe` binaries.

---

## Highlights (v1.0.0)

- **All 18 Official Arcade Versions & Regions Supported**:
  - Versions **ver. 102**, **ver. 101**, and **ver. 100** × **6 Regions** (**World**, **Japan**, **Hong Kong**, **Korea**, **Taiwan**, **China**), plus **PGM BIOS V2 / V1** selection.
- **MC68000 → C++20 Static Recompiler (`ddp2_recomp`)**:
  - Statically lifts your legally owned 68000 program ROMs (`v102.u8` / `v101_16m.u8` / `v100_u8.u8`) + PGM BIOS into sharded C++20 native code compiled into `ddp2_native.exe` (`100.000%` native parity verified against Musashi).
- **Clean-Room Instant-Play PGM Runtime (`ddp2_shell`)**:
  - Full IGS023 video (32×32 BG + rowscroll, reverse-priority Sprite DMA + zoom, 8×8 TX, xRGB555 palette, IRQ4/IRQ6), IGS027A ARM7TDMI (ARM + Thumb) protection MCU, Z80 + 32-voice ICS2115 WaveFront audio synth, V3021 RTC, and persistent battery-backed NVRAM (`.nv`).
- **M2 ShotTriggers–Style Widescreen Side-Panel Gadgets** (Pre-Calibrated!):
  - **Left Sidebar**: Live Total Score, All-Time Hi-Score, **Per-Stage Score vs Stage Personal Best** (persisted to `<set>_records.ini`), Stage 7 TLB (400M) unlock bar, **4-Level Shot Power Meter (`LV 1/4` → `MAX` + exact `+N` power-ups to MAX)**, Bomb Stock, Lives, Hit Chain, Energy Gauge, and Active Savestate Slot status.
  - **Right Sidebar**: **Live Stage Boss & Midboss Vitality Meter (`0–100%` + destructible parts count + low-HP warning)**, 7-Stage Progress Ladder & Best Scores, Live 8-way Arcade Stick & Button Input Monitor, and 32-Voice ICS2115 Audio Polyphony Meter.
- **Cave Xbox 360–Style Display Controls**:
  - Authentic **`3:4` Arcade CRT** (default) or **`1:2` Raw Pixel** aspect ratio, **`75%–150%` Screen Size Zoom** (1% steps, aspect ratio always strictly locked), Fullscreen Desktop (`Alt+Enter`), TATE / Landscape (`F4`), CRT Scanlines (`OFF` / `25%` / `50%`), and Integer Scaling.
- **Practice & Shmup QoL Suite**:
  - **10-Slot Visual Savestate Browser** (`Esc` / `P` / `Guide` / `Back+Start`) with CRC32-verified full hardware states, frame counts, timestamps, and instant Quick-Save (`F1` / `L3`) & Quick-Load (`F9` / `R3`).
  - **Standalone Arcade Operator Menu (`F2`)** for live hardware DIP switches (Free Play, BGM, Voice, Stop) and 1-click access to the PGM ROM Test Menu (Difficulty, Starting Lives, Extend).
  - **Practice Slow-Motion** (`100%` / `50%` / `25%`) + Frame-Step (`F7`), **Live Hitbox / Sprite Overlay** (`H`), and **Frame-Accurate Autofire** (`OFF` / `30Hz` / `20Hz` / `15Hz` / `10Hz`) with dedicated Rapid-Fire button.
- **Full Controller & Arcade Stick Support**:
  - Hot-plug **Xbox / PlayStation / Switch / 8BitDo GameControllers**, **USB Arcade Sticks**, Keyboard, and Mouse — including full analog stick & D-Pad navigation in the Launcher, Pause Menu, and Operator Menu.

---

## Option 1 — Quick Start Using the Prebuilt GitHub Release (Windows x64 / Linux x64)

1. Download **`ddp2-recomp-v1.0.0-windows-x64.zip`** (or `linux-x64.tar.gz`) from the [Releases](https://github.com/Sjikkenjus1313/ddp2-recomp/releases) page and extract it anywhere (e.g. `C:\Games\ddp2-recomp\`).
2. Copy your own **legally obtained** ROM ZIP files into the extracted folder (or into its `roms/` subfolder):
   - **`pgm.zip`** (IGS PGM System BIOS — required)
   - **`ddp2.zip`** (DoDonPachi II: Bee Storm World ver. 102 — parent set, required)
   - *(Optional)* Any of the other 17 regional/version clone ZIPs (`ddp2j.zip`, `ddp2101.zip`, `ddp2100.zip`, etc. — see table below).
3. Double-click **`ddp2_shell.exe`**!
   - The **Multi-Version & 6-Region Launcher** opens automatically, verifies your ROMs via CRC32, and highlights every ready set.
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

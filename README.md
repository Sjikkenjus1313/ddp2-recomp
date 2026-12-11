# ddp2-recomp — DoDonPachi II: Bee Storm Native PC Static Recompilation

Native PC static recompilation of **DoDonPachi II: Bee Storm** (IGS PGM hardware, 2001).

> **Note:** This repository contains zero copyrighted ROM data. You must supply your own legally owned MAME ROM sets (`ddp2.zip`, optional regional/version clones `ddp2j.zip` / `ddp2101.zip` / `ddp2100.zip`, and `pgm.zip`).

---

## Roadmap (All 5 Milestones Complete!)

1. **Milestone 1 (Complete)** — Multi-version (100/101/102) & 6-region (World/JP/HK/KR/TW/CN) ROM loader, IEEE 802.3 CRC32 verifier, self-contained ZIP/DEFLATE reader, and SDL2 IGS023 Tile/Sprite Viewer (`ddp2_viewer`).
2. **Milestone 2 (Complete)** — Native IGS PGM hardware shell (`ddp2_shell`): full 68000 bus, live IGS023 renderer (BG 32×32 + rowscroll + reverse-priority Sprite DMA + zoomed sprites + TX 8×8 + xRGB555 palette RAM + IRQ4/IRQ6), IGS027A ARM7TDMI (ARM + Thumb) protection CPU + `pgm_ddp2_decrypt`, Z80 + ICS2115 WaveFront audio, V3021 RTC, NVRAM, and SDL2 GameController/Joystick support.
3. **Milestone 3 (Complete)** — Complete MC68000 → C++20 static recompiler (`ddp2_recomp`), O(1) native runtime dispatcher (`RecompCpu`), sharded parallel compilation (`build_recomp_windows.sh` → `ddp2_native`), and Musashi parity verifier (`--verify-parity`, 100.000% native execution on `v102.u8`).
4. **Milestone 4 (Complete)** — Interactive Multi-Version (100 / 101 / 102) & 6-Region (World / JP / HK / KR / TW / CN) Launcher UI (`ddp2_native` default + `ddp2_shell --launcher`), unified multi-version compiled module registry (`--all-versions`), persistent `ddp2_config.ini`, and full Keyboard / GameController / Mouse navigation.
5. **Milestone 5 (Complete)** — Shmup Quality-of-Life Suite: full hardware savestates (10 CRC32-verified slots `0–9` with instant Quick-Save/Quick-Load), Practice Slow-Motion (100%/50%/25%) & Frame-Step, Live Hitbox/Sprite Overlay, frame-accurate Autofire (`30Hz`/`20Hz`/`15Hz`/`10Hz`) with dedicated rapid-fire button, live 8-way Input Display, CRT Scanlines (`25%`/`50%`), Integer Pixel-Perfect Scaling, Fullscreen, and Master Audio Volume mixer.

---

## Quick Start (Windows MSYS2 UCRT64)

Run the one-command multi-version static recompilation + native build + 240-frame parity check:
```bash
git pull
./build_recomp_windows.sh "R:/DDP2recomp"
```
This automatically:
1. Builds `ddp2_recomp.exe` and runs all **5/5** automated unit test suites (Milestones 1–5).
2. Statically lifts **all detected versions** (`v102`, `v101`, `v100`) + PGM BIOS into sharded C++20 files under `generated/` (gitignored) with a unified multi-version registry.
3. Compiles all C++20 shards in parallel with Ninja + GCC into `build/ddp2_native.exe`.
4. Runs a 240-frame parity check comparing **Native Recompiled C++** against the **Musashi** reference oracle.

Launch the **Multi-Version & 6-Region Launcher UI** (press `Esc` in-game to return to the launcher):
```bash
./build/ddp2_native.exe "R:/DDP2recomp"
```
Or boot directly into a specific set:
```bash
./build/ddp2_native.exe "R:/DDP2recomp" --direct --version 102 --region world
```

---

## Controls & Shmup QoL Hotkeys (`ddp2_native` & `ddp2_shell`)
Supports **Keyboard**, **SDL2 GameControllers** (Xbox / PlayStation / Switch / 8BitDo), and **Generic USB Arcade Sticks** (hot-plug supported):

| Keyboard | Controller / Arcade Stick | Action |
|---|---|---|
| `Arrows` / `WASD` | D-Pad / Left Stick / Hat | P1 Joystick (8-way) |
| `Z` / `J` / `Space` | `A` / Button 0 | Button A — Manual Shot / Hold for Laser |
| `V` / `LShift` | `X` / `RT` / Button 3 | **Rapid-Fire Shot A** (frame-accurate Autofire; acts as Shot when Autofire=OFF) |
| `X` / `K` | `B` / Button 1 | Button B — Bomb |
| `C` / `L` | `Y` / `RB` / Button 2 | Button C — Energy / Hyper |
| `5` / `Tab` | `Back` / `Select` | Coin 1 (Free Play ON by default; toggle in Launcher or `--no-freeplay`) |
| `1` / `Enter` | `Start` | Player 1 Start |
| `Esc` / `P` / `F5` | `Guide` or `Back + Start` | **In-Game Pause & Savestate Browser Menu** (pick slots `0–9`, Save/Load, Fullscreen, QoL settings, Return to Launcher) |
| `F1` | `L3` (Left Stick Click) | **Quick-Save State** to active slot (`<ROM_DIR>/states/<set>_slot#.ddp2state`) |
| `F9` | `R3` (Right Stick Click) | **Quick-Load State** from active slot |
| `[` / `]` | — | Switch Active Savestate Slot (`0` – `9`) |
| `Alt+Enter` | — | Toggle **Fullscreen Desktop** (or set `Display Mode: Fullscreen` in Launcher) |
| `M` | — | Toggle **M2 ShotTriggers-Style Widescreen Side-Panel Gadgets** (Boss HP, Power LV 1–4, Stage PBs, Input & Audio Monitor) |
| `F10` | — | **Practice Slow-Motion** (`100%` → `50%` → `25%`) |
| `F11` | — | Cycle **Autofire Rate** (`OFF` / `30Hz` / `20Hz` / `15Hz` / `10Hz`) |
| `H` | — | Toggle **Live Hitbox / Sprite Overlay** (bullet cores + ship crosshairs) |
| `G` | — | Cycle **CRT Scanlines** (`OFF` / `25% Subtle` / `50% Arcade CRT`) |
| `I` | — | Toggle **Integer Pixel-Perfect Scaling** (`Exact Integer` / `Aspect Fit`) |
| `-` / `=` | — | **Master Audio Volume** Down / Up (10% steps) |
| `F4` | — | Toggle **TATE (270° CCW)** / Native Landscape (448×224) |
| `F7` | — | Single-Frame Step (while paused) |
| `F6` | — | Mute / Unmute Audio |
| `F8` | — | Toggle Compact Telemetry HUD |
| `F2` / `F3` | — | Arcade Test Mode / Soft Reset |
| `F12` | — | Save BMP Screenshot (`ddp2_shot_###.bmp`) |

---

## Standalone Tools
```bash
./build_windows.sh
./build/ddp2_shell.exe "R:/DDP2recomp" --launcher
./build/ddp2_viewer.exe "R:/DDP2recomp" --verify-only
```

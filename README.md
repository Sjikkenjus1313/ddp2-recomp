# ddp2-recomp — DoDonPachi II: Bee Storm Native PC Static Recompilation

Incremental native PC static recompilation of **DoDonPachi II: Bee Storm** (IGS PGM hardware, 2001).

> **Note:** This repository contains zero copyrighted ROM data. You must supply your own legally owned MAME ROM sets (`ddp2.zip` and `pgm.zip`).

---

## Roadmap

1. **Milestone 1 (Complete)** — Multi-version (100/101/102) & 6-region (World/JP/HK/KR/TW/CN) ROM loader, IEEE 802.3 CRC32 verifier, self-contained ZIP/DEFLATE reader, and SDL2 IGS023 Tile/Sprite Viewer (`ddp2_viewer`).
2. **Milestone 2 (Complete)** — Native IGS PGM hardware shell (`ddp2_shell`): full 68000 bus, live IGS023 renderer (BG 32×32 + rowscroll + reverse-priority Sprite DMA + zoomed sprites + TX 8×8 + xRGB555 palette RAM + IRQ4/IRQ6), IGS027A ARM7TDMI (ARM + Thumb) protection CPU + `pgm_ddp2_decrypt`, Z80 + ICS2115 WaveFront audio, V3021 RTC, NVRAM, and SDL2 GameController/Joystick support.
3. **Milestone 3 (Current)** — Complete MC68000 → C++20 static recompiler (`ddp2_recomp`), O(1) native runtime dispatcher (`RecompCpu`), sharded parallel compilation (`build_recomp_windows.sh` → `ddp2_native`), and Musashi parity verifier (`--verify-parity`).
4. **Milestone 4** — Multi-version (100 / 101 / 102) & 6-region launcher.
5. **Milestone 5** — Shmup QoL features (practice mode, savestates, hitbox/rank/chain overlays, configurable autofire & low-latency controls, TATE / integer scaling / audio mixer).

---

## Milestone 3 UAT: 68000 → C++20 Static Recompilation (Windows MSYS2 UCRT64)

Run the one-command static recompilation + native build + 240-frame parity check:
```bash
git pull
./build_recomp_windows.sh "R:/DDP2recomp"
```
This automatically:
1. Builds `ddp2_recomp.exe` and runs all Milestone 1–3 unit tests.
2. Statically lifts your local `v102.u8` + `pgm_p02s.u20` into sharded C++20 files under `generated/` (gitignored).
3. Compiles all C++20 shards in parallel with Ninja + GCC into `build/ddp2_native.exe`.
4. Runs a 240-frame parity check comparing **Native Recompiled C++** against the **Musashi** reference oracle.

Then launch the statically recompiled native PC executable:
```bash
./build/ddp2_native.exe "R:/DDP2recomp"
```
Optional: record any dynamically reached fallback PCs during a play session and re-lift to 100% native:
```bash
./build/ddp2_native.exe "R:/DDP2recomp" --miss-trace-out misses.txt
./build_recomp_windows.sh "R:/DDP2recomp" --trace misses.txt
```

---

## Controls (`ddp2_native` & `ddp2_shell`)
Supports **Keyboard**, **SDL2 GameControllers** (Xbox / PlayStation / Switch / 8BitDo), and **Generic USB Arcade Sticks** (hot-plug supported):

| Keyboard | Controller / Arcade Stick | Action |
|---|---|---|
| `Arrows` / `WASD` | D-Pad / Left Stick / Hat | P1 Joystick (8-way) |
| `Z` / `J` / `Space` | `A` / `X` / Button 0 | Button A (Shot / Laser) |
| `X` / `K` | `B` / `Y` / Button 1 | Button B (Bomb) |
| `C` / `L` | `RB` / Button 2 | Button C (Energy / Auto) |
| `5` / `Tab` | `Back` / `Select` | Coin 1 (Free Play ON by default; `--no-freeplay` to use coins) |
| `1` / `Enter` | `Start` | Player 1 Start |
| `F2` | — | Arcade Test / Service Mode |
| `F3` | — | Soft Reset |
| `F4` | — | Toggle TATE (270° CCW) / Native Landscape (448×224) |
| `F5` / `F7` | — | Pause / Single-Frame Step |
| `F6` | — | Mute / Unmute Audio |
| `F8` | — | Toggle Telemetry HUD (FPS, Native %, 68K/ARM7 PC, Sprites) |
| `F12` | — | Save BMP Screenshot (`ddp2_shot_###.bmp`) |
| `Esc` | — | Quit (auto-saves NVRAM to `R:/DDP2recomp/ddp2.nv`) |

---

## Milestone 1 & 2 Tools
```bash
./build_windows.sh
./build/ddp2_shell.exe "R:/DDP2recomp"
./build/ddp2_viewer.exe "R:/DDP2recomp" --verify-only
```

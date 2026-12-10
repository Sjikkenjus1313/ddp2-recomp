# ddp2-recomp — DoDonPachi II: Bee Storm Native PC Static Recompilation

Incremental native PC static recompilation of **DoDonPachi II: Bee Storm** (IGS PGM hardware, 2001).

> **Note:** This repository contains zero copyrighted ROM data. You must supply your own legally owned MAME ROM sets (`ddp2.zip` and `pgm.zip`).

---

## Roadmap

1. **Milestone 1 (Complete)** — Multi-version (100/101/102) & 6-region (World/JP/HK/KR/TW/CN) ROM loader, IEEE 802.3 CRC32 verifier, self-contained ZIP/DEFLATE reader, and SDL2 IGS023 Tile/Sprite Viewer (`ddp2_viewer`).
2. **Milestone 2 (Current)** — Native IGS PGM hardware shell (`ddp2_shell`): full 68000 bus, live IGS023 renderer (BG 32×32 + rowscroll + Sprite DMA + zoomed sprites + TX 8×8 + xRGB555 palette RAM + IRQ4/IRQ6), IGS027A ARM7 protection CPU + `pgm_ddp2_decrypt`, Z80 + ICS2115 WaveFront audio, V3021 RTC, NVRAM, reference Musashi 68000 boot verifier, and 68000 PC execution tracer for Milestone 3.
3. **Milestone 3** — 68000 → C static recompiler pipeline & native execution of DDP2 ver. 102 (lockstep verified against Milestone 2).
4. **Milestone 4** — Multi-version (100 / 101 / 102) & 6-region launcher.
5. **Milestone 5** — Shmup QoL features (practice mode, savestates, hitbox/rank/chain overlays, configurable autofire & low-latency controls, TATE / integer scaling / audio mixer).

---

## Building on Windows (MSYS2 UCRT64)

Open the **MSYS2 UCRT64** shell:
```bash
git pull
./build_windows.sh
```

---

## Milestone 2 UAT: Native PGM Shell & Boot Verification

1. **Fast Headless Boot Check (240 frames, prints 68K / ARM7 / Z80 / IRQ telemetry):**
   ```bash
   ./build/ddp2_shell.exe "R:/DDP2recomp" --headless-frames 240
   ```
2. **Launch DoDonPachi II: Bee Storm in the Native PGM Shell (TATE 270° CCW + live audio):**
   ```bash
   ./build/ddp2_shell.exe "R:/DDP2recomp"
   ```
3. **Optional: Capture a 68000 execution PC trace while playing (feeds Milestone 3 static recompiler):**
   ```bash
   ./build/ddp2_shell.exe "R:/DDP2recomp" --trace-out ddp2_trace.txt
   ```

### Native PGM Shell Controls (`ddp2_shell`)
| Key | Action |
|---|---|
| `Arrows` / `WASD` | P1 Joystick (8-way) |
| `Z` / `J` / `Space` | Button A (Shot / Laser) |
| `X` / `K` | Button B (Bomb) |
| `C` / `L` | Button C (Energy / Auto) |
| `5` / `Tab` | Coin 1 (Free Play enabled by default; pass `--no-freeplay` to use coins) |
| `1` / `Enter` | Player 1 Start |
| `F2` | Arcade Test / Service Mode |
| `F3` | Soft Reset |
| `F4` | Toggle TATE (270° CCW) / Native Landscape (448×224) |
| `F5` / `F7` | Pause / Single-Frame Step |
| `F6` | Mute / Unmute Audio |
| `F8` | Toggle Telemetry HUD (FPS, 68K PC, ARM7 PC, Sprite count) |
| `F12` | Save BMP Screenshot (`ddp2_m2_shot_###.bmp`) |
| `Esc` | Quit (auto-saves NVRAM to `R:/DDP2recomp/ddp2.nv`) |

---

## Milestone 1 Tool (`ddp2_viewer`)
```bash
./build/ddp2_viewer.exe "R:/DDP2recomp" --verify-only
./build/ddp2_viewer.exe "R:/DDP2recomp"
```

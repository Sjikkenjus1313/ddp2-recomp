# ddp2-recomp — DoDonPachi II: Bee Storm Native PC Static Recompilation

Incremental native PC static recompilation of **DoDonPachi II: Bee Storm** (IGS PGM hardware, 2001).

> **Note:** This repository contains zero copyrighted ROM data. You must supply your own legally owned MAME ROM sets (`ddp2.zip` and `pgm.zip`).

---

## Roadmap

1. **Milestone 1 (Current)** — Multi-version (100/101/102) & 6-region (World/JP/HK/KR/TW/CN) ROM loader, IEEE 802.3 CRC32 verifier, self-contained ZIP/DEFLATE reader, and SDL2 IGS023 Tile/Sprite Viewer + Windows MSYS2 UCRT64 build script.
2. **Milestone 2** — Native IGS PGM hardware shell (memory bus, IGS023 live framebuffer/tilemaps/sprites, V3021 RTC, SRAM/NVRAM, ICS2115 audio, IGS027A ARM7 protection HLE/LLE) & boot verification.
3. **Milestone 3** — 68000 → C static recompiler pipeline & native execution of DDP2 ver. 102.
4. **Milestone 4** — Multi-version (100 / 101 / 102) & 6-region launcher.
5. **Milestone 5** — Shmup QoL features (practice mode, savestates, hitbox/rank/chain overlays, configurable autofire & low-latency controls, TATE / integer scaling / audio mixer).

---

## Milestone 1: Building & UAT on Windows (MSYS2 UCRT64)

### Prerequisites
Open the **MSYS2 UCRT64** shell (with `gcc`, `cmake`, `ninja`, `SDL2`, `git` installed):
```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc \
                   mingw-w64-ucrt-x86_64-cmake \
                   mingw-w64-ucrt-x86_64-ninja \
                   mingw-w64-ucrt-x86_64-SDL2 git
```

### Build & Run Unit Tests
```bash
git clone https://github.com/Sjikkenjus1313/ddp2-recomp.git
cd ddp2-recomp
./build_windows.sh
```

### Run UAT Against Your ROM Folder (`R:\DDP2recomp`)
1. **CLI CRC32 Verification Report:**
   ```bash
   ./build/ddp2_viewer.exe "R:/DDP2recomp" --verify-only
   ```
   Or one-step via the build script:
   ```bash
   ./build_windows.sh --verify "R:/DDP2recomp"
   ```

2. **Launch the Interactive SDL2 IGS023 Tile & Sprite Viewer:**
   ```bash
   ./build/ddp2_viewer.exe "R:/DDP2recomp"
   ```
   Optional flags:
   - `--mode tx|bg|sprites|dashboard` — choose starting view
   - `--tate` — start rotated 270° CCW (vertical shmup orientation)
   - `--version 100|101|102` — select a specific program revision
   - `--region world|japan|hk|korea|taiwan|china` — select a specific region
   - `--bios v1|v2` — select PGM BIOS V1 (`pgm_p01s.u20`/`pgm_p01s.rom`) or V2 (`pgm_p02s.u20`)
   - `--list-sets` — list all 18 supported MAME sets

### Viewer Controls
| Key | Action |
|---|---|
| `1` / `2` / `3` / `4` or `Tab` | Switch mode: **TX 8×8 (4bpp)** / **BG 32×32 (5bpp)** / **Sprites (A+B ROM)** / **ROM Dashboard** |
| `Arrows` / Mouse Wheel / `PgUp` / `PgDn` | Navigate tiles or sprites |
| `Home` / `G` | Jump to BIOS start / Cart ROM start (`0xC000` TX, `0x099A` BG) |
| `N` / `B` | Jump to next / previous non-empty tile |
| `[` / `]` or `W` / `S` | Sprite mode: adjust width (16px chunks) |
| `A` / `D` (`Shift` for ±1px) | Sprite mode: adjust height |
| `M` | Sprite mode: toggle Auto-Scanned Index vs. Manual B-ROM word offset |
| `P` / `,` / `.` | Toggle Built-in vs. 68K ROM scanned palettes & step through palettes |
| `R` | Toggle **TATE** (270° CCW) vs. native landscape orientation |
| `+` / `-` | Zoom in / out |
| `F12` | Save BMP screenshot (`ddp2_m1_shot_###.bmp`) |
| `Esc` | Quit |

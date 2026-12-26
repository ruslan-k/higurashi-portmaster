# Higurashi When They Cry — Native ARM64 PortMaster Port (`higu-native`)

Standalone native **C++20 / SDL2 / OpenGL ES 2.0 / FreeType2** PortMaster runtime for **Higurashi When They Cry Hou** (Chapters 1–8, Rei, and Hou+) targeting **R36S (RK3326 / Arch-R)** and other ARM64 Linux handhelds (ROCKNIX, ArkOS, muOS, Knulli) — with **zero Box64, zero Wine, and zero Unity**.

> **No game files included.** You must own legitimate PC copies (GOG or Steam) of the chapters you wish to play. No copyrighted scripts, sprites, CGs, audio, or Unity executables are hosted in this repository or its release archives.

## Why a Native Runtime?

- Chapters 1–8 (GOG/Steam) were built on Unity 5.2–5.6, which never shipped an ARM64 Android runtime (`portmaster-unity` cannot run them natively), and Box64 + Unity exceeds the R36S's 1 GB RAM budget.
- Every chapter stores 100% of its Buriko scripts (`StreamingAssets/Scripts/*.txt`), CGs & sprites (`CG/`, `CGAlt/`), music (`BGM/*.ogg`), sound effects (`SE/*.ogg`), and mod overrides (`Update/`) as plain files.
- `higu-native.aarch64` compiles to a **645 KB** stripped ARM64 binary linking only **`libSDL2-2.0.so.0`**, **`libfreetype.so.6`**, and **`libGLESv2.so.2`** (zero desktop `libGL.so.1`, zero XWayland).

## Verified Testing & Telemetry

Verified end-to-end inside our real **Arch-R 3.3.1 (R36S)** QEMU VirGL test bench (`4× Cortex-A35`, `768 MiB` UMA RAM + ZRAM, `640×480` Wayland/Sway, throttled exFAT `EASYROMS`) and Arch-R Sway simulator:

| Metric | Verified Result |
|---|---|
| Script Parser Coverage | **482 / 482** Buriko `.txt` scripts across all 10 chapters (**0 parse errors**) |
| Binary Size & Dependencies | `645 KB` stripped `aarch64` ELF (`libSDL2`, `libfreetype`, `libGLESv2`, glibc ≥ 2.38) |
| Target Display | Native `640×480` (4:3 on R36S) & dynamic scaling (`16:9` widescreen / `1920×1080` on RG Vita PRO) |
| RAM Headroom (768 MiB VM) | `~410 MiB` free RAM during gameplay (`0` OOM kills, `0–1 MiB` ZRAM) |
| Audio | Native PipeWire / ALSA `44100 Hz` stereo Ogg Vorbis (`stb_vorbis`), verified live PCM (`-35 dBFS`) |
| GLES Shader Validation | `12 / 12` guest GLES2 shaders validated with **0 errors** |
| Teardown & Persistence | Clean `Select + Start` exit (`0` orphan processes), saves persist on exFAT (`saves/epXX/`) |

## Supported Chapters (Individual PortMaster Launchers)

Each chapter has its own top-level `.sh` launcher sharing the single `higurashi/` runtime folder:

| # | Launcher Script | Expected Folder in `higurashi/gamedata/` | Scripts |
|---|---|---|---|
| 1 | `Higurashi Ch.1 - Onikakushi.sh` | `HigurashiEp01_Data` | 42 |
| 2 | `Higurashi Ch.2 - Watanagashi.sh` | `HigurashiEp02_Data` | 45 |
| 3 | `Higurashi Ch.3 - Tatarigoroshi.sh` | `HigurashiEp03_Data` | 53 |
| 4 | `Higurashi Ch.4 - Himatsubushi.sh` | `HigurashiEp04_Data` | 26 |
| 5 | `Higurashi Ch.5 - Meakashi.sh` | `HigurashiEp05_Data` | 64 |
| 6 | `Higurashi Ch.6 - Tsumihoroboshi.sh` | `HigurashiEp06_Data` | 58 |
| 7 | `Higurashi Ch.7 - Minagoroshi.sh` | `HigurashiEp07_Data` | 73 |
| 8 | `Higurashi Ch.8 - Matsuribayashi.sh` | `HigurashiEp08_Data` | 77 |
| 9 | `Higurashi Ch.9 - Rei.sh` | `HigurashiEp09_Data` | 19 |
| 10 | `Higurashi Ch.10 - Hou+.sh` | `HigurashiEp10_Data` | 25 |

## Quick Installation (Prebuilt Release)

1. Download **`Higurashi-PortMaster-v0.1.0.zip`** from [GitHub Releases](https://github.com/ruslan-k/higurashi-portmaster/releases).
2. Extract it into your device's ports directory (e.g. `/storage/roms/ports/` on Arch-R / ROCKNIX):
   ```text
   ports/
   ├── Higurashi Ch.1 - Onikakushi.sh
   ├── Higurashi Ch.2 - Watanagashi.sh
   ├── ... (keep only the chapters you installed, or all 10)
   └── higurashi/
       ├── bin/higu-native.aarch64
       ├── chapters/ep01.json ... ep10.json
       ├── gamedata/
       ├── saves/
       ├── launch_chapter.sh
       └── port.json
   ```
3. Copy the `HigurashiEpXX_Data` folder(s) from your GOG or Steam installation into `ports/higurashi/gamedata/` (for example, `ports/higurashi/gamedata/HigurashiEp01_Data/`).
   - **07th-Mod / fan translation ready:** if `StreamingAssets/Update/` is present inside `HigurashiEpXX_Data`, `higu-native` automatically prioritizes `Update/` scripts, sprites, CGs, and `Voice/` files.
4. Refresh your Ports list and launch any installed chapter.

## Controls

`higu-native` supports **direct gamepad**, **virtual analog-stick mouse**, and **real mouse / touchscreen** simultaneously:

| Input | Action |
|---|---|
| **D-Pad** | Navigate menus, dialogue choices, Save/Load, Config |
| **Left / Right Stick** | Smooth virtual mouse cursor |
| **A** (South) / **Left Click** | Advance text / Confirm / Click hovered UI element |
| **B** (East) / **Right Click** | Back / Close overlay / Open Game Menu |
| **X** (West) | Open Backlog (text history) |
| **Y** (North) | Toggle Auto-Read |
| **R1** | Hold / Toggle Skip mode |
| **L1** | Hide / Show text window |
| **L2** / **R2** | Quick Save / Quick Load |
| **Select** | Toggle virtual mouse cursor |
| **Start** | Open In-Game Menu (Save/Load, Config, Art Style, Language) |
| **Select + Start** | Exit cleanly back to launcher |

### Features
- **Authentic GLES2 Renderer:** Dual-scene FBO crossfades, mask wipe transitions (`DrawSceneWithMask`, `DrawBustshotWithFiltering`, `FadeBustshotWithFiltering`), 64 priority-sorted sprite layers with z-scaling, screen shake, `EnlargeScreen`, and `FilmEffector` post-processing (ColorMix, DrainColor/Sepia, Negative, Horizontal & Gaussian Blur).
- **Live Toggles:** Switch on the fly between **Modern (Steam/GOG `CGAlt`)** and **Original (Ryukishi07 `CG`)** sprites, and live **English / Japanese** language switching (with full UTF-8 Latin / Cyrillic / CJK font support).
- **Audio Engine:** Multi-channel Ogg Vorbis streaming (`6` BGM, `8` Voice, `8` SE, `2` System channels) with smooth fade-ins/outs and stereo panning.
- **Saves:** 30 manual slots (5 pages) + 3 Quick Save slots per chapter stored cleanly on exFAT in `ports/higurashi/saves/epXX/`.

## Building from Source

Requires CMake ≥ 3.16, a C++20 compiler, `SDL2`, `FreeType2`, and `OpenGL ES 2.0` development headers (`aarch64` native or inside an Arch Linux ARM / Debian `arm64` container):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
strip build/higu-native
cp build/higu-native portmaster/higurashi/bin/higu-native.aarch64
```

To run the Buriko script parser regression test against your local GOG/Steam data:

```bash
./build/higu-parsetest /path/to/HigurashiEp01_Data/StreamingAssets/Scripts
```

## License

Source code, PortMaster launchers, and configs in this repository are licensed under the [MIT License](LICENSE). See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for bundled and linked library licenses.

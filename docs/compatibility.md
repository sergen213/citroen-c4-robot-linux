# Compatibility

This page lists where the native port has actually been run, what it needs, and what is still untested.
"Tested" below means a recorded run in the linked evidence. Anything else is untested, not "unsupported".

## Summary

| Area | Status |
|---|---|
| CPU architecture | Linux **x86-64** only. ARM64 is not supported ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-14) |
| Wine | **Not used** at runtime or for import |
| Renderers | OpenGL and Vulkan |
| Tested GPU (hardware) | AMD Radeon RX 7900 XTX, RADV driver |
| Tested GPU (software) | Mesa llvmpipe (OpenGL) under Xvfb |
| NVIDIA, Intel GPUs | **Untested** ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-09) |
| Gamepad | Virtual Xbox 360 pad (uinput) only; **no real controller tested** |
| Monitor | Hardware 1920×1080 only; exclusive fullscreen tested against Xwayland's emulated modes |
| Vulkan-only features | TAA, render scale, motion blur, ray tracing (OpenGL has no motion vectors or ray queries) |
| Sessions | Wayland (desktop and private KWin), X11 (Xvfb and forced X11) |
| Clean-machine release | **Not reached yet** ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-14) |

## Wine is not required

- The game, launcher and updater are native Linux x86-64 ELF programs ([README.md](../README.md), "Native runtime and explicit inspection").
- Importing from the Windows installer uses a native `innoextract`, not Wine or the installer itself. Importing from an existing game folder needs no extractor ([README.md](../README.md), "Prerequisites").
- Wine is allowed only in an isolated reference-analysis environment, never in the shipped runtime ([ENGINE_ARCHITECTURE.md](ENGINE_ARCHITECTURE.md#scope-and-evidence-policy)).
- The original `.exe`/`.dll` files are kept in the game folder but the port never loads them ([file-formats.md](file-formats.md#shipped-files-at-a-glance)).

## Tested environments

### Developer workstation (hardware)

- Tool versions recorded: CMake 4.4.4, GCC 16.2.1, SDL 3.4.18, Qt 6.12.0, Vulkan loader 1.4.363, RADV device API 1.4.354 ([README.md](../README.md), "Prerequisites"; [GRAPHICS_ROADMAP.md](GRAPHICS_ROADMAP.md#evidence-baseline)).
- GPU: AMD RX 7900 XTX, RADV/Mesa 26.2.4 ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-07). CPU: AMD Ryzen 9 9950X3D (`work/verification/perf-001/step2-profile-and-fix.md`).
- Performance at 3840×2160 on this machine (0.1.5): Original 691 FPS on OpenGL, 938 on Vulkan; Enhanced 271 on OpenGL, 233 on Vulkan; Ultra 13 ([README.md](../README.md#performance-015)).
- Session: real Wayland desktop. OpenGL and Vulkan game runs completed 320 source ticks at 30 and 165 FPS caps, with 0 Vulkan validation errors ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-01, I-07).
- Display: hardware 1920×1080 was tested. 2560×1377 was compositor-limited. Ultrawide 3440×1440 was tested only in software Xvfb ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-10).

The docs record tool versions, not a distribution name. Packaging records refer to CachyOS-built packages ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-14).

### Private test sessions

- **Private KWin (Wayland):** signed 0.1.1 native game on a task-owned KWin with private HOME/XDG and D-Bus; composited 1920×1080 output was captured ([KNOWN_ISSUES.md](KNOWN_ISSUES.md), "signed012 private Wayland").
- **Private Xvfb + llvmpipe (X11, software OpenGL):** real-pointer UI flow on the 0.1.4 release binary ([PROGRESS.md](PROGRESS.md), "Real-pointer UI flow on the release binary"). The `native-x11-window` CTest also runs under `xvfb-run` when available ([CMakeLists.txt](../CMakeLists.txt)).
- **Private Xvfb, 0.1.5 checks:** the in-game Settings menu with real mouse and keyboard (`work/verification/settings-agent/`), Turkish text screens (`work/verification/turkish-text/`) and the Enhanced UI pack at 3840×2160 on OpenGL. Vulkan does not run on Xvfb here (no DRI3).
- **Private KWin, hardware Vulkan (0.1.5):** frame interpolation was measured there at 320×240 with a 240 fps cap (RenderInterpolation report). Starting fullscreen also worked there: borderless gave 2560×1440, exclusive gave 1920×1080 (InGameSettings report).
- **Private KWin with Xwayland, window modes and virtual gamepad (0.1.5):** windowed, borderless and exclusive Apply → Keep, timeout and revert: 18/18 checks. Virtual Xbox 360 pad driving, menus, Settings and rumble: 21/21 checks (`work/agent-pad/wm2/`, `work/agent-pad/flow3/`).
- **No display at all (0.1.5):** `--headless` and `--self-test` need no window, GPU or audio device. `c4_self_test` passed in the 45-test CTest run ([log](../work/verification/integration-ctest-005.log)).

### Clean container fixture

Installer and folder import, launcher Home and Play were exercised in a network-less OCI container:
Arch base, x86-64-v3, glibc 2.44, Mesa 26.2.4, LLVM 23.1.1, private D-Bus and Xvfb, no host GPU/audio mounts ([PROGRESS.md](PROGRESS.md#current-signed013-documentation-fixture)).

This is **not** bare-metal, **not** Ubuntu 24.04 and **not** universal portability proof ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-14).

### CI build

[.github/workflows/native.yml](../.github/workflows/native.yml) builds and tests on `ubuntu-24.04` and runs the packaging checks in an `archlinux:latest` container.
`scripts/install-deps.sh` (apt, dnf or pacman) and `scripts/build.sh` do the same on a developer machine ([BUILDING.md](../BUILDING.md)).

| Clean local container (0.1.5) | Result |
|---|---|
| Ubuntu 24.04, exact CI `build` job | exit 0; 19 tests passed, 1 skipped (no game files) |
| Arch, exact CI `packaging` job | exit 0; all six packaging checks pass |
| Arch, `install-deps.sh` + `build.sh` (system FFmpeg and SDL) | exit 0; 19 passed, 1 skipped |
| Fedora 45, `install-deps.sh` + `build.sh` | exit 0; 19 passed, 1 skipped |

Source: CiWorkflow report. A real GitHub Actions run of this workflow was not observed when this was written ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-14).

## Runtime requirements

End users need operating-system services, not compilers ([README.md](../README.md), "Native packaging and release checks"):

- A glibc, ELF loader and CPU that meet the floor of the build. The docs do not state a number.
- GPU drivers: OpenGL, and optionally a Vulkan driver (ICD).
- A display server (Wayland or X11), fonts and fontconfig.
- CA certificates, only for HTTPS update checks.
- An audio service or device. SDL3 opens the default playback device ([src/audio/Audio.cpp:173–182](../src/audio/Audio.cpp)).

Notes:

- Vulkan is optional at run time: the game and launcher have no hard `DT_NEEDED` dependency on `libvulkan` ([README.md](../README.md)). Vulkan shaders target Vulkan 1.3.
- The AppImage runs without FUSE using `--appimage-extract-and-run` or `--appimage-extract` ([README.md](../README.md), "Native packaging and release checks").
- A gamepad that fails to open while hot-plugging no longer ends the game (fixed in 0.1.4, [PROGRESS.md](PROGRESS.md), "Gamepad hot-plug fix").
- Gamepad driving, menu navigation and rumble (0.1.5) passed with a virtual Xbox 360 pad but were **never tried with a real controller**. Layout: RT accelerate, LT brake, stick or d-pad steer, A jump, B hand brake, X camera, Y car/robot, Start pause/resume, Back help ([README.md](../README.md#gamepad-015)).
- Choosing fullscreen from inside the Settings menu works in a private KWin session. On Xvfb (no window manager) Apply refuses it and keeps the old window.

## Turkish text and encoding

The original game is Turkish. The installer is the `Win_TR` build ([README.md](../README.md), "Import user-owned original assets") and the help file is `C4 Robot Yardım.htm`.

**In-game bitmap text.**
The original strings are **Windows-1254** bytes, not UTF-8: 66 Turkish string literals in the original scripts are all invalid as UTF-8 (TurkishText report).
The font sheets (`Time_beyaz_font0..3`, `C4.wdl:180-183`) have 256 cells, one per byte value. `Painter::bitmap_text` uses the byte as the cell number ([src/game/ui/UiResources.cpp:246–247](../src/game/ui/UiResources.cpp)).
Native strings are UTF-8. Each character is decoded and mapped to its Windows-1254 byte by `windows1254` (`UiResources.cpp:30–50`):

- `Ğ ğ İ ı Ş ş` map to `0xD0 0xF0 0xDD 0xFD 0xDE 0xFE`.
- The Windows-1254 characters in 0x80–0x9F (`€ ‚ „ … – — • ™ ’` and the rest) map to their real cells. Before 0.1.5 most of them were drawn as `?`.
- `Ð ð Ý ý Þ þ` become `?`. Windows-1254 has no cell for them; before 0.1.5 they were drawn as `Ğ ğ İ ı Ş ş`.
- Other characters from U+00A0 to U+00FF keep their code. Everything else, including control codes U+0080–U+009F and invalid UTF-8, becomes `?`.

All 12 Turkish letters (ç ğ ı İ ö ş ü and capitals) render correctly in all 4 resolution tiers. Each has its own glyph, different from its ASCII lookalike. Test: `c4_turkish_text_source_boundary`. Crops: `work/verification/turkish-text/`.
"MENEÜYE" in the pause question is the original game's own typo.

Example: native UI strings such as "ÖZEL TEŞEKKÜR" are stored as UTF-8 in the source ([src/game/ui/MenuPanel.cpp:59](../src/game/ui/MenuPanel.cpp)).

**Launcher.** The Qt launcher offers English and Turkish ([launcher/src/main.cpp:1121](../launcher/src/main.cpp)). It states that the original Turkish help is confirmed and that original English game content is **not verified** (`main.cpp:1134`).

**In-game Settings menu (0.1.5).** Its own labels are in Turkish and English; switch on the Interface tab. Screenshots of all 7 tabs in both languages are in `work/verification/settings-agent/`.

**Player name for ghost records.** The original ghost codec stores only bytes 36–125 ([src/game/Ghost.cpp:99–102](../src/game/Ghost.cpp)).
The native game uses your login name only if every byte is in that range and it is at most 128 bytes. Otherwise it uses `uid-<number>` ([src/game/GameState.cpp:98](../src/game/GameState.cpp); [KNOWN_ISSUES.md](KNOWN_ISSUES.md), identity policy).
A login name with Turkish letters therefore appears as `uid-<number>`. Names are never truncated or transliterated.

## Known limits

Ranked by impact. Each links to its register entry.

1. **Gameplay parity with the original is not validated** — I-01.
2. **Display timing is only partly measured**: 4K FPS is measured on one AMD machine; high refresh, real VRR and input latency are not — I-10.
3. **No clean-machine release yet**; ARM64 untested; workflow not proven by a run — I-14.
4. **NVIDIA, Intel and multi-GPU behaviour untested** — I-09.
5. **Audible audio output is not proven**; tests use SDL's dummy driver ([README.md](../README.md), "Expanded scene/animation/audio interfaces"; [PROGRESS.md](PROGRESS.md)).
6. **Gamepad support is untested with a real controller** (0.1.5; a virtual pad passed) — [KNOWN_ISSUES.md](KNOWN_ISSUES.md), "0.1.5".
7. **OpenGL lacks TAA, render scale and motion blur**, because it has no motion vectors (0.1.5).

Full list: [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

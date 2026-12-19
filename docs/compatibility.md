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
- GPU: AMD RX 7900 XTX, RADV/Mesa 26.2.4 ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-07).
- Session: real Wayland desktop. OpenGL and Vulkan game runs completed 320 source ticks at 30 and 165 FPS caps, with 0 Vulkan validation errors ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-01, I-07).
- Display: hardware 1920×1080 was tested. 2560×1377 was compositor-limited. Ultrawide 3440×1440 was tested only in software Xvfb ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-10).

The docs record tool versions, not a distribution name. Packaging records refer to CachyOS-built packages ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-14).

### Private test sessions

- **Private KWin (Wayland):** signed 0.1.1 native game on a task-owned KWin with private HOME/XDG and D-Bus; composited 1920×1080 output was captured ([KNOWN_ISSUES.md](KNOWN_ISSUES.md), "signed012 private Wayland").
- **Private Xvfb + llvmpipe (X11, software OpenGL):** real-pointer UI flow on the 0.1.4 release binary ([PROGRESS.md](PROGRESS.md), "Real-pointer UI flow on the release binary"). The `native-x11-window` CTest also runs under `xvfb-run` when available ([CMakeLists.txt](../CMakeLists.txt)).

### Clean container fixture

Installer and folder import, launcher Home and Play were exercised in a network-less OCI container:
Arch base, x86-64-v3, glibc 2.44, Mesa 26.2.4, LLVM 23.1.1, private D-Bus and Xvfb, no host GPU/audio mounts ([PROGRESS.md](PROGRESS.md#current-signed013-documentation-fixture)).

This is **not** bare-metal, **not** Ubuntu 24.04 and **not** universal portability proof ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-14).

### CI build

[.github/workflows/native.yml](../.github/workflows/native.yml) builds and tests on `ubuntu-24.04`.
The workflow file alone is not proof of a successful CI or release run ([KNOWN_ISSUES.md](KNOWN_ISSUES.md) I-14).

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

## Turkish text and encoding

The original game is Turkish. The installer is the `Win_TR` build ([README.md](../README.md), "Import user-owned original assets") and the help file is `C4 Robot Yardım.htm`.

**In-game bitmap text.**
The original bitmap font sheets index cells by the character byte ([src/game/ui/UiResources.cpp:180–191](../src/game/ui/UiResources.cpp)). The native code maps text to **Windows-1254** bytes for this lookup.
Native strings are UTF-8. Each character is decoded and mapped to Windows-1254 by `windows1254` (`UiResources.cpp:27–35`):

- `Ğ ğ İ ı Ş ş` map to `0xD0 0xF0 0xDD 0xFD 0xDE 0xFE`.
- `€` maps to `0x80`, `’` to `0x92`.
- Other characters up to U+00FF keep their code. Everything else, and invalid UTF-8, becomes `?` (`UiResources.cpp:10–25`, `:33`).

Example: native UI strings such as "ÖZEL TEŞEKKÜR" are stored as UTF-8 in the source ([src/game/ui/MenuPanel.cpp:59](../src/game/ui/MenuPanel.cpp)).

**Launcher.** The Qt launcher offers English and Turkish ([launcher/src/main.cpp:172](../launcher/src/main.cpp), `:883`). It states that the original Turkish help is confirmed and that original English game content is **not verified** (`main.cpp:890`).

**Player name for ghost records.** The original ghost codec stores only bytes 36–125 ([src/game/Ghost.cpp:99–102](../src/game/Ghost.cpp)).
The native game uses your login name only if every byte is in that range and it is at most 128 bytes. Otherwise it uses `uid-<number>` ([src/game/GameState.cpp:94](../src/game/GameState.cpp); [KNOWN_ISSUES.md](KNOWN_ISSUES.md), identity policy).
A login name with Turkish letters therefore appears as `uid-<number>`. Names are never truncated or transliterated.

## Known limits

Ranked by impact. Each links to its register entry.

1. **Gameplay parity with the original is not validated** — I-01.
2. **Display timing and performance are unmeasured**: attained FPS, high refresh, VRR, input latency — I-10.
3. **No clean-machine release yet**; ARM64 untested; workflow not proven by a run — I-14.
4. **NVIDIA, Intel and multi-GPU behaviour untested** — I-09.
5. **Audible audio output is not proven**; tests use SDL's dummy driver ([README.md](../README.md), "Expanded scene/animation/audio interfaces"; [PROGRESS.md](PROGRESS.md)).

Full list: [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

# Changelog

All notable changes to the native Linux port are listed here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Versions follow [Semantic Versioning](https://semver.org/).

Versions before 0.1.4 were built and tested locally only; they were never published.
Their entries are reconstructed from [docs/PROGRESS.md](docs/PROGRESS.md), [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md), [README.md](README.md) and the git history. Their dates were not recorded.
Only `v0.1.4` exists as a git tag.

## [Unreleased]

Planned as 0.1.5. Checkpoint: git commit `5f810c5`, full CTest 38/38 passed in 181.66 s ([work/verification/integration-ctest-001.log](work/verification/integration-ctest-001.log)).
Details: [PROGRESS.md](docs/PROGRESS.md), "0.1.5 (unreleased)".

### Added

- `--headless`: runs the native game with no window, GPU or audio device. A 320-tick run gives the same game state as a windowed OpenGL run and takes about 2 s instead of 14.7 s.
- `--self-test FILE.json`: 22 scripted gameplay checks on your real game files, from asset loading to a full two-lap race, ghost playback and frame-rate independence. Each check writes measured numbers. Exit code 0 only when all pass. All 22 passed in 170 s.
- `--record FILE` and `--replay FILE`: record live input per 32 Hz tick, with the final game state stored in `FILE.state.json`. Replay exits 0 on a match, 1 on a mismatch (it names the first differing value) and 2 when the state file is missing.
- Asset tools that print JSON: `--list-assets`, `--validate-assets`, `--inspect-asset`, `--dump-scene`, `--dump-materials`, `--dump-skeleton`, `--dump-animations`. `--validate-assets` also checks all 73 original files against the SHA-256 manifest.
- In-game Settings menu with 7 tabs (Display, Graphics, Effects, Audio, Controls, Interface, Status), in Turkish and English. It opens from the original settings screen and the pause screen.
- Separate music and effects volume, rebindable keys for the 8 original actions, a WASD layout, gamepad options (on/off, dead zone, vibration) and a 15-second "keep these display settings?" prompt.
- `--frame-interpolation auto|off|on` and a "Motion smoothing" row in Settings. It blends presented frames between 32 Hz ticks. It never changes game state. `auto` is off for the Original preset.
- `--enhanced-water`, `--atmosphere` and `--hdr-sky` (on by default in Enhanced and Ultra, "Water & Sky" rows in Settings): Fresnel sky reflection, ripples from the original wave texture and sun glint on the Bosphorus; slight distance haze toward the original sky's horizon colour; bright cloud highlights in internal HDR. OpenGL and Vulkan; about 0.007 ms at 4K.
- Optional Enhanced UI pack, selected with `C4_UI_PACK=<folder>` or `ui_pack` in `runtime.conf`. You build it yourself from your own game files; the project does not ship it.
- Enhanced and Ultra now use the game's own high-resolution textures (original ATQ 2 and MTQ 2 tiers: car and robot paint, roads, buildings up to 4× sharper). Original stays at tier 0, and a value you set yourself always wins. As in the original, MTQ 2 also doubles the particle budget (effect randomness changes, driving does not).
- Optional Enhanced world texture pack (`--world-texture-pack DIR`, `world_texture_pack` in `runtime.conf`, "Enhanced world textures" in Settings): AI-restored signs, tyres, trees and surfaces that stay low-resolution even at tier 2. You build it yourself with `tools/world_pack/`; the project does not ship it. `auto` is off for the Original preset.
- Launcher: Validate assets button, per-launch game logs and a Logs tab, extra launch arguments, detection of an existing installation, a first-time setup guide and resolution presets.
- Offline local leaderboard: every finished race is saved with its time, date, checkpoint splits, player name, car colour and ghost choice. The ghosts of your 20 newest races and your best are kept. The original online rankings are gone and are not recreated.
- Launcher "Ghosts and records" tab: see the leaderboard, export a ghost in the original `bhlt.rc4` format, import a ghost file (it is checked first and never replaces your active ghost), and choose which kept ghost "BİLGİSAYARIMDAKİ 1." races next. You confirm the change, and the previous file is kept as `bhlt.rc4.bak`.
- Optional historical server #1 ghost: the launcher can add the ghost of `n.a.n.o` (03:37.597) that ships inside your own `C4.wrs`. It is the online server's best ghost when the game was released, converted without loss. It is an offline copy, not a current ranking, and you race it only if you pick it.
- `C4.wrs::bos.wmb` (the original menu level) is now validated read-only as a block level.
- Developer tools: `c4-world-audit` (collision audit along the race route), a presentation timing tracer and handling-reference scripts.
- `--validate-physics`, `--validate-animation`, `--validate-renderer` and `--benchmark`: measured JSON reports on stdout, exit code 0 only on a pass. `--soak FILE.json`: restart/menu soak with per-cycle memory and object counts.
- `tests/sanitizers/lsan.supp`: documented LeakSanitizer suppressions for two Mesa driver leaks (radeonsi and RADV), for ASan+UBSan builds.
- New docs: [BUILDING.md](BUILDING.md), this changelog, [docs/file-formats.md](docs/file-formats.md), [docs/physics.md](docs/physics.md), [docs/animation.md](docs/animation.md), [docs/compatibility.md](docs/compatibility.md).
- `--rt-resolution-scale 100|75|50` and `--rt-ray-budget 1..8`, plus Effects-tab rows under "Ray tracing". They trace Vulkan ray effects at reduced resolution (jittered, edge-aware upsampled into the denoiser) or with fewer rays per pixel. Ultra's 100 % / 8-ray defaults are unchanged. At 4K Ultra: 13 FPS at 100 %, 19 at 75 %, 28 at 50 %.

### Changed

- `runtime.conf` is now version 2. Version 1 files still load and are upgraded on the next save. New keys are written only when they differ from the default.
- The launcher accepts `runtime.conf` version 2.
- From 0.1.5 on, a `runtime.conf` written by a newer release still loads: keys this release does not know are ignored and written back unchanged. Bad values and duplicate keys are still errors.
- Rolling back to 0.1.4 no longer stops the game with a `runtime.conf` error. `c4-updater` keeps your 0.1.5 settings in `runtime.conf.v2.bak` and gives 0.1.4 its own version 1 settings back (or its defaults). Updating to 0.1.5 again brings the 0.1.5 settings back. The launcher says what moved and asks you to restart it for 0.1.4.

### Fixed

- Text drawn with the original bitmap fonts: punctuation in the 0x80–0x9F range (… „ “ ” – — • ™ and others) was drawn as `?`. The letters Ð ð Ý ý Þ þ were drawn as Ğ ğ İ ı Ş ş. Both now follow Windows-1254. The 12 Turkish letters were already correct.
- An unreadable `bhlt.rc4` was overwritten by the next finished race. It is now reported and left unchanged.
- Original screens now match captures of the original game: the pause and restart screens dim the race only lightly, as the original does, instead of turning it almost black. The credits have their blank lines between sections. Centred texts (credits, pause questions) sit where the original puts them. Mirrored panels (TV frame, car, right-hand menu side, time and speed panels) are no longer 1 pixel off. The score list shows the original "HATA 45: Sunucuya bağlanılamadı!" message.
- Every Pause → Menu → Play added one more looping street sound that never stopped. After 20 round trips 21 copies played at once, and after about 26 the 32-voice limit was reached and new sounds stayed silent. The original game has the same bug (the handle in `tekrarLevel_yukle` is a local variable). The port now keeps the handle and stops it on menu return. This is an intentional difference from the original.

### Known issues

- Gamepad support has not been tried with a real controller.
- Choosing fullscreen from inside the Settings menu has not been tested on a desktop with a window manager.
- The Enhanced UI pack has not been run on Vulkan.
- Long Vulkan validation, performance measurement and the sanitizer sweep are still in progress ([KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md), "0.1.5 (unreleased)").

## [0.1.4] - 2026-11-08

First public release (git commit "Initial public release: Citroën C4 Robot native Linux 0.1.4", tag `v0.1.4`).
Details: [PROGRESS.md](docs/PROGRESS.md), "Current native UI and shadow repair — 0.1.4".

### Changed

- The game picks the largest original UI resolution tier that fits both the window width and height: 640×480, 800×600, 1024×768 or 1280×1024. Fonts, cursor and positions come from that tier.
- Authored shadow maps (`sh_*.rc4` DDS, sampled through the model's second UV set) are now the main shadow source. Extra raster shadows are an explicit option, not a default replacement.
- HUD speed, gear and RPM displays follow the recovered source values.
- Packaging refreshed its licence and source pins after host library updates (curl, freetype2, libarchive, python, qt6-base, zstd).

### Fixed

- World shadow-map materials were replaced by a generic model material on first Play. The original material is now applied to the 17 shadow-map actions and the terrain actions.
- Models now produce their second UV set (UV1) the way the original engine does (`acknex.dll 0x1004f280`). A GPU probe confirmed that authored shadow maps change the picture.
- The car's blob shadow (`arac_golge`) was drawn but added no pixels. Its UVs are now scaled to the padded skin size and transparent objects are drawn farthest-first, as in the original.
- A gamepad that failed to open during hot-plug ended the game with exit code 1. The game now keeps running.

### Known issues

- Gameplay parity with the original is not validated ([KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) I-01).
- Display timing and performance are not measured ([KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) I-10).
- Not yet a clean-machine release ([KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) I-14).

## [0.1.3] - date not recorded

Local renderer repair. Signed with a test key only.
Details: [PROGRESS.md](docs/PROGRESS.md), "Historical 0.1.3 native renderer repair".

### Changed

- Enhanced and Ultra presets use the CGM3 setting when no explicit choice is saved. Explicit choices still win.
- OpenGL got dedicated depth/alpha shadow passes.
- Vulkan raster and ray-tracing paths use the authored environment lighting (IBL) again.

### Fixed

- OpenGL world rendering was slow with Ultra settings. In one recorded 2560×1377 case, median world time fell from 57.2 ms to 17.7 ms. This includes driver waits; it is not an FPS figure.
- Sun lighting no longer applies the surface colour twice in the PBR path.

## [0.1.2] - date not recorded

Local candidate package of the rendering fixes (`candidate001`). Signed with a test key only.
Details: [PROGRESS.md](docs/PROGRESS.md), "Historical 0.1.2 candidate001".

### Added

- Vulkan ray-traced reflections were exercised in a moving game run with validation enabled and 0 errors.

## [0.1.1] - date not recorded

Local version used to test signed updates. Not published.

### Added

- Signed package update and rollback: install 0.1.0, update to 0.1.1, roll back, reinstall. Original game data stays separate ([KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) I-14).

## [0.1.0] - date not recorded

Local version used with 0.1.1 to test signed packages ([KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) I-14). Not published.
The docs do not tie features to this number. The earliest milestone in [PROGRESS.md](docs/PROGRESS.md) ("Milestone record: initial recovery and native boundaries") lists the starting point below.

### Added

- Native C++20 SDL3/OpenGL inspection program.
- Readers for the original WRS3 archives, MDL7 model geometry, DDS DXT1 textures and the WMB7 world signature ([docs/file-formats.md](docs/file-formats.md)).
- Asset import from the original installer with native `innoextract`, or from an installed game folder. No Wine.
- Qt 6 launcher, signed versioned updater and packaging scripts as separate parts.

0.1.0 is also the default version for non-tag CI builds ([.github/workflows/native.yml](.github/workflows/native.yml)).

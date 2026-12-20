# Changelog

All notable changes to the native Linux port are listed here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Versions follow [Semantic Versioning](https://semver.org/).

Versions before 0.1.4 were built and tested locally only; they were never published.
Their entries are reconstructed from [docs/PROGRESS.md](docs/PROGRESS.md), [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md), [README.md](README.md) and the git history. Their dates were not recorded.
Git tags start at `v0.1.4`.

## [0.1.6] - 2026-12-20

The AI-restored Enhanced packs now come with the game.
Full CTest: 45 tests, 0 failed, 2 skipped (the two virtual-gamepad tests skip unless `C4_UINPUT_TESTS=1`) ([log](work/pack-bundling/ctest-full-locked.log)).
The Original preset still draws byte-identical frames: 0.1.5 and 0.1.6 with both packs installed gave the same menu and race captures ([report](work/pack-bundling/report.md)).

### Added

- **Bundled Enhanced UI pack:** AI-restored menu and HUD art, 171 images at 4× (GPT Image 2).
- **Bundled Enhanced world texture pack:** 34 AI-restored car, robot, road, building and sign textures.
- Both packs are built from the original images. They replace an image only when the SHA-256 of your own original file matches, so sizes, layout and hit boxes stay original. Your original game files are never shipped or changed.
- Launcher, Graphics page: "Enhanced UI" and "Enhanced world textures" switches (Auto / Off / On). Each shows which pack it uses, or is greyed out with the reason when the pack files are missing.
- Launcher, Updates page: "Verify and repair Enhanced packs".
- `--ui-pack DIR` and `--ui-pack-mode auto|off|on` game options.
- The game reads PNG images (libpng, already part of the release runtime). The packs ship as PNG: 173 MB instead of 475 MB of TGA, with every pixel checked identical when the release is built.

### Changed

- **Enhanced UI follows the preset**, like the world textures: Auto is on for Enhanced, Ultra and Custom and off for Original. The in-game Interface row cycles Auto / Off / On.
- An empty pack folder now means "the pack bundled with this release". A folder you choose on the launcher's Game page, or `C4_UI_PACK` / `C4_WORLD_TEXTURE_PACK`, still replaces it.
- `runtime.conf` is written as version 3 with the new `ui_pack_mode` key. Older files keep their meaning:
  - `ui_pack_enabled off` still means off.
  - A pack folder you set in 0.1.5 stays on in every preset, as before.
- 0.1.5 reads version 3 files and keeps `ui_pack_mode` unchanged.

### Updates and packaging

- New release file `enhanced-packs-linux.tar`. Its size and hashes are in the signed `manifest.json`. The in-app update package itself still contains no pack files, so the 0.1.5 updater can install 0.1.6.
- After a 0.1.5 → 0.1.6 update, the 0.1.6 launcher downloads and checks the packs by itself on its first start, in the background: Play stays available and the game keeps the original art until the packs are in place. A stalled download fails after 120 s without data; a slow but moving one may run as long as it needs (up to about 10 minutes plus 1 minute per 1.9 MB). Updates from 0.1.6 on fetch them before activation. Unchanged pack files are reused from the previous version, so they are not downloaded again.
- Pack location:
  - AppImage: `usr/share/citroen-c4-robot/enhanced/{ui,world}`.
  - Updater-managed installs: `<install root>/enhanced/<version>/`.
- Size: the AppImage grows from 66.0 MB (0.1.5) to 238.5 MB; the pack file is 172.8 MB.
- New `c4-updater` action `--install-enhanced`. `--install` and `--verify-current` report the packs too.
- New `package_native.py` options `--enhanced-ui DIR --enhanced-world DIR`.

### Verified

- The genuine 0.1.5 updater installed the test-signed 0.1.6 offline. The 0.1.6 launcher then installed the packs, and both updaters verified the installation.
- 4K hardware runs on OpenGL and Vulkan (RX 7900 XTX, private KWin): both packs load, the restored menu and race HUD show, and Vulkan validation reported 0 errors.

## [0.1.5] - 2026-12-19

Second public release. Git commits `5f810c5` to `f61ea6a`, plus the final Enhanced work committed with the release.
Full CTest at `f61ea6a`: 45 tests, 0 failed, 2 skipped (the two virtual-gamepad tests skip unless `C4_UINPUT_TESTS=1`) ([log](work/verification/integration-ctest-005.log)).
The Original preset still draws byte-identical frames. Each Enhanced and performance change was checked with before/after 4K captures on OpenGL and Vulkan.
Details: [PROGRESS.md](docs/PROGRESS.md), "0.1.5". Open items: [KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md), "0.1.5".

### Added

**Testing and developer tools**

- `--headless`: runs the game with no window, GPU or audio device. 320 ticks take about 2 s instead of 14.7 s, with the same game state as a windowed OpenGL run.
- `--self-test FILE.json`: 22 measured gameplay checks on your own game files, from loading to a full two-lap race, ghost playback and frame-rate independence. Exit code 0 only when all pass. The reference run reaches Results at tick 20615 in 10:29.344 ([report](work/build-agent-handling/self-test.json)).
- `--record FILE` and `--replay FILE`: record input per 32 Hz tick plus the final state in `FILE.state.json`. Replay exits 0 on a match, 1 on a mismatch (it names the first differing value) and 2 when the state file is missing.
- `--validate-physics`, `--validate-animation`, `--validate-renderer` and `--benchmark`: each prints one JSON report and exits 0 only on a measured pass. `--soak FILE.json` repeats restarts and Menu→Play round trips and fails on memory, file, thread or voice growth.
- JSON asset tools: `--list-assets`, `--validate-assets`, `--inspect-asset`, `--dump-scene`, `--dump-materials`, `--dump-skeleton`, `--dump-animations`. On the reference install: 1988 assets, 1947 loaded, 41 without a decoder, 0 malformed, 73 of 73 files match the SHA-256 manifest ([evidence](work/verification/asset-validate-015/validate-assets.json)).
- `tests/sanitizers/lsan.supp`: LeakSanitizer suppressions for two Mesa driver leaks (radeonsi and RADV). Our own code had no ASan or UBSan reports.
- Developer scripts: `c4-world-audit` (collision audit of the race route), `tools/handling_reference/` (original-vs-native handling runs), `tools/ui_diff/` (screen comparisons), `tools/gamepad_uinput/` (virtual-pad and window-mode flows), and extended `tools/benchmark_native.py` with frame-time percentiles and lows.
- New CTests: `native-headless`, `native-replay`, `c4_self_test`, `native_asset_tools`, `c4_validate_physics`, `c4_validate_animation`, `c4_transform_matrix_source_boundary`, `c4_turkish_text_source_boundary`, `c4_ui_pack_contract`, `c4_audio_event_source_boundary`, `c4_local_leaderboard_boundary`, `frame-interpolation`, `effect-interpolation`, `native-gamepad-uinput`, `native-window-modes-kwin`.

**Settings and controls**

- In-game Settings menu with 7 tabs (Display, Graphics, Effects, Audio, Controls, Interface, Status), in Turkish and English. It opens from the original settings screen and the pause screen. Long tabs scroll and the Effects tab has group titles.
- Separate music and effects volume. Rebindable keys for the 8 original actions, a WASD layout and "restore original keys".
- Gamepad driving and menu control, with on/off, dead zone and vibration (rumble follows the original crash camera shake).
- A 15-second "keep these display settings?" prompt after a display change.
- `--frame-interpolation auto|off|on` ("Motion smoothing"): blends presented frames between 32 Hz ticks. It never changes game state. `auto` is off for Original.

**Enhanced graphics options.** Each one is its own setting and Settings row. Original never uses them. Costs are at 3840×2160 on an RX 7900 XTX; the full table is in [README.md](README.md#enhanced-graphics-options-015).

- `--sharpen 0..100`, `--dof on|off` and `--hud-layout auto|centered|edges` (wide-screen HUD). The frame limiter now keeps an even cadence, which suits variable-refresh displays.
- Vulkan only: `--taa`, `--render-scale 50..100` and `--motion-blur`. Every object writes motion vectors, which also feed the ray-tracing denoiser. With TAA, Enhanced needed about 3.2 ms of GPU time per frame instead of 4.0 ms with MSAA+FXAA ([evidence](work/agent-postdisplay/perf/)).
- `--soft-particles`, `--particle-glow`, `--particle-smoothing`. They change only how particles are drawn, not the particle logic.
- `--vehicle-shadows` and `--soft-shadows`: the car, robot and ghost cast a real sun shadow; edges widen with distance ([evidence](work/agent-enhancedlighting/)).
- `--enhanced-water`, `--atmosphere`, `--hdr-sky`: Bosphorus Fresnel reflection, ripples and sun glint; slight distance haze toward the original sky colour; bright clouds as HDR highlights ([evidence](work/agent-watersky/)).
- `--fresnel-reflections` and `--specular-aa`: car paint, glass and mirrors keep the original reflection head-on and reflect more at grazing angles. Sun highlights no longer sparkle ([evidence](work/agent-enh/)).
- `--environment-reflections`: shiny surfaces without their own reflection map add a soft sky reflection at their own roughness. OpenGL had no sky reflections before and now has them too. Frame cost was too small to measure; the sky maps use about 9.5 MB of video memory and add 0.63–0.73 s to loading ([evidence](work/agent-enh/)).
- `--rt-resolution-scale 100|75|50` and `--rt-ray-budget 1..8` for Vulkan ray tracing. At 4K Ultra: 13 FPS at 100 %, 19 at 75 %, 28 at 50 % ([evidence](work/verification/perf-002/PerfVK/r3/report.md)).

**Textures and UI**

- Enhanced and Ultra use the game's own high-resolution texture tiers (ATQ 2 and MTQ 2): car paint, roads and buildings up to 4× sharper. A value you set yourself always wins. As in the original, MTQ 2 doubles the particle budget, so effect randomness changes; driving does not.
- Optional Enhanced world texture pack (`--world-texture-pack DIR`): AI-restored signs, tyres, trees and surfaces. You build it from your own files with `tools/world_pack/`; the project does not ship it.
- Optional Enhanced UI pack (`C4_UI_PACK=DIR` or `ui_pack`): 4× restored menu and HUD art. You build it from your own files with `tools/ui_pack/`; the project does not ship it.
- Both packs replace a texture only when the SHA-256 of your original matches their manifest.

**Ghosts and records**

- Offline local leaderboard: every finished race is saved with time, date, checkpoint splits, player name, car colour and ghost choice. The ghosts of your 20 newest races and your best are kept. The original online rankings are gone and are not recreated.
- Launcher "Ghosts and records" tab: view the leaderboard, export a ghost in the original `bhlt.rc4` format, import a checked ghost file, and pick which kept ghost races next. The previous file is kept as `bhlt.rc4.bak`.
- Optional historical server #1 ghost: `n.a.n.o`, 03:37.597, converted without loss from the `twhlt.rc4` inside your own `C4.wrs`. It is an offline copy, not a current ranking, and you race it only if you pick it.

**Launcher**

- Validate assets button, per-launch game logs with a Logs tab, extra launch arguments, detection of an existing installation, a first-time setup guide and resolution presets.
- Game tab: window mode, refresh rate, motion smoothing, language, HUD layout, gamepad, dead zone, vibration, key layout, UI pack and world texture pack. It reads and writes `runtime.conf` with the game's own code.

**Formats and docs**

- `C4.wrs::bos.wmb` (the original menu level) is now validated read-only as a block level.
- New docs: [BUILDING.md](BUILDING.md), this changelog, [docs/file-formats.md](docs/file-formats.md), [docs/physics.md](docs/physics.md), [docs/animation.md](docs/animation.md), [docs/compatibility.md](docs/compatibility.md).

### Changed

- **Faster rendering.** Average FPS at 3840×2160, Original preset: OpenGL 196 → 691 ([evidence](work/verification/perf-002/PerfGL/report.md)), Vulkan 226 → 938 ([evidence](work/verification/perf-002/PerfVK/report.md)). Vulkan Enhanced 122 → 233 ([evidence](work/verification/perf-002/PerfVK/r2/report.md)). Before/after captures and game state are byte-identical.
- **Faster game tick.** One 32 Hz tick went from about 2.4 ms to about 1.1 ms (headless two-lap route), with identical game state ([evidence](work/verification/perf-002/PerfGL/tick/report.md)).
- Enhanced sky reflection maps are sharper and smoother: the sharpest level is 128 px or more (was 32 px), blur levels use 256 samples per pixel, and they are stored as 16-bit float, so dark sky no longer bands. On OpenGL, car paint, glass and the bridge cables now use these blurred maps with Fresnel, like Vulkan.
- Enhanced and Ultra default to the new `neutral` tone map. It keeps the original sepia colours and only softens very bright highlights. On Vulkan they use TAA instead of MSAA+FXAA unless you set `--msaa` or `--post-aa`.
- `runtime.conf` is now version 2. Version 1 files still load and are upgraded on the next save. New keys are written only when they differ from the default.
- A `runtime.conf` written by a newer release now loads. Unknown keys from the newer version are kept and written back unchanged. Bad values and duplicate keys are still errors.
- Rolling back to 0.1.4 no longer stops the game with a `runtime.conf` error. `c4-updater` keeps your 0.1.5 settings in `runtime.conf.v2.bak` and gives 0.1.4 its own version 1 settings back (or its defaults). Updating to 0.1.5 again brings the 0.1.5 settings back. The launcher says what moved and asks you to restart it.
- `playing()` for sounds now follows game ticks in windowed and headless runs alike, so a windowed recording replays exactly. What you hear is unchanged.
- Scripted `Play`, `Restart`, `Menu`, `Quit` and `Resume` commands now press the real menu button, so recordings replay like live input.
- Vulkan validation is honest: if you request it, the Khronos layer must be active or the game stops. When it is off, the error and warning counts are `null`, not `0`.
- In-app update from 0.1.4 works: the five Vulkan shaders new in 0.1.5 are built into the game instead of installed as files, and the installed package keeps only the docs 0.1.4 knows (`BUILDING.md`, `CHANGELOG.md` and the four new `docs/` pages stay in the repository and the release's source archive). `c4-updater` now accepts new `.spv` shaders and `.md` docs by a strict file-name pattern, so later releases can add them without breaking updates.
- CI: GitHub Actions on Node 24, a new Arch packaging job, and `scripts/install-deps.sh` / `scripts/build.sh` for apt, dnf and pacman. Tests that need the original game files register only when the files are present.

### Fixed

- **Race start order.** The car got the start boost one tick early. The original publishes GO and the boost after the car's tick, so the first Up tick has no boost. First-tick speed is now +1.53 (original +1.44 to +1.46; before +16.45) ([evidence](work/verification/handling-001/startboost/)). The two-lap test route was re-derived with the same follower ([why](work/verification/handling-001/startboost/route-rederive.md)).
- **Brightness ramp.** The ramp now uses the top byte of each original 16-bit gamma entry. Bright levels were one step too dark on OpenGL and Vulkan.
- **Model normals.** MDL normals are now flipped at load, so they point outward. CONFIRMED for MDL4 (the engine's terrain code negates the same table). HYPOTHESIS for MDL7, backed by measurements: the brightness gap to the original on the car roof and rails shrank to about one level ([evidence](work/agent-sky/)).
- **Back faces.** Entity models now cull back faces like the original. The green sides of the bridge toll signs are gone.
- **Leaves and sky.** Semi-transparent sprites such as leaves go to the far-to-near transparent list after the sky. The sky no longer covers them.
- **Original High shader settings** (SHQ 1/2, full High) now load and race on OpenGL and Vulkan. An unassigned material skin samples black, as in Direct3D 9. Vulkan validation: 0 errors ([evidence](work/agent-high-runs/)).
- **Original screens.** The pause and restart screens dim the race lightly, as in the original. Credits have their blank lines. Centred texts sit where the original puts them. Mirrored panels are no longer 1 pixel off. The score list shows the original "HATA 45: Sunucuya bağlanılamadı!" ([evidence](work/verification/ui-diff-001/final/report.json)).
- **Bitmap text.** Windows-1254 punctuation (… „ “ ” – — • ™) was drawn as `?`. Ð ð Ý ý Þ þ were drawn as Ğ ğ İ ı Ş ş. The 12 Turkish letters were already correct.
- **Sound loops.** The scrape and robot-slide loops kept playing while paused and after a menu return. They now stop like the original.
- **Street sound leak.** Every Pause → Menu → Play added one looping street sound. After about 26 round trips the 32-voice limit was full. The original has the same bug; the port now stops the sound on menu return. This is an intentional difference.
- **Ghost files.** An unreadable `bhlt.rc4` was overwritten by the next finished race; it is now reported and left alone. Ghost export and activation now copy files byte for byte, because re-encoding lost one raw unit on some values.
- **Enhanced materials.** Car paint and robot panels were too dark on Vulkan and chrome-like on OpenGL. Roads at the High shader setting turned silvery white. In Ultra the rear window was an opaque pale rectangle. Only near-white highlights count as metal now, and sharpness converts to roughness with the standard formula.
- **OpenGL Enhanced distant hills** showed dark stripes. SSAO rebuilt normals from the depth buffer; it now uses real normals ([evidence](work/verification/perf-002/PerfGL/hill/report.md)).
- **Gamepad.** Start did not resume from pause. A on "DEVAM ET" also made the car jump. Quick presses were lost while the window was rebuilt after Apply. The dead-zone setting was capped at 50 % while `runtime.conf` allows 90 %.

### Known issues

- Gamepad and exclusive fullscreen were tested with a virtual pad and a virtual display only, not with a real controller or monitor.
- Only AMD (RX 7900 XTX, RADV) hardware was tested. NVIDIA and Intel are untested.
- OpenGL has no motion vectors, so TAA, render scale and motion blur are Vulkan only.
- The expressway tunnel and the water were not compared with the original game.
- The AI world texture pack covers 14 of 34 target textures. The other 20 wait for the image service quota to reset (after 2026-12-22 00:32 UTC).
- The Enhanced UI pack has not been run on Vulkan.
- MTQ 2 changes particle randomness. The original does the same.
- Full list: [KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md), "0.1.5".

## [0.1.4] - 2026-11-08

First public release (git commit "Initial public release: Citroën C4 Robot native Linux 0.1.4", tag `v0.1.4`).
Details: [PROGRESS.md](docs/PROGRESS.md), "Native UI and shadow repair — 0.1.4".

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

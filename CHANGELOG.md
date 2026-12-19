# Changelog

All notable changes to the native Linux port are listed here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Versions follow [Semantic Versioning](https://semver.org/).

Versions before 0.1.4 were built and tested locally only; they were never published.
Their entries are reconstructed from [docs/PROGRESS.md](docs/PROGRESS.md), [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md), [README.md](README.md) and the git history. Their dates were not recorded.
Only `v0.1.4` exists as a git tag.

## [Unreleased]

### Added

- Command-line validation tools (in progress).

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

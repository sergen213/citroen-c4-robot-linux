# Building Citroën C4 Robot (native Linux)

This guide builds the native game, the Qt launcher and the updater from source, then runs the tests.
You need Linux on x86-64. Game assets are **not** included: you import your own copy (see [Original assets for tests](#original-assets-for-tests)).

## Quick start

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

If configure fails, a dependency below is missing.

Or use the two helper scripts, which do the same thing:

```bash
scripts/install-deps.sh   # install build and test dependencies (apt, dnf or pacman)
scripts/build.sh          # configure, build and run ctest
```

`scripts/build.sh` options:

| Option | Meaning |
|---|---|
| `--no-vulkan` | OpenGL only (`-DC4_ENABLE_VULKAN=OFF`); no `glslc` needed |
| `--asset-root DIR` | Imported original game folder for the asset-backed tests (`-DC4_ORIGINAL_ASSET_ROOT`) |
| `--ffmpeg-prefix DIR` | Use the pinned FFmpeg build (default: `$C4_FFMPEG_PREFIX` if set, else the system FFmpeg) |
| `--build-dir DIR`, `--build-type TYPE`, `--jobs N` | Build directory (default `build`), `CMAKE_BUILD_TYPE` (default `Release`), parallel jobs |
| `--no-test` | Skip ctest |
| `-- ARGS` | Pass extra arguments to the CMake configure step |

Run either script with `--help` for the full list.

## Dependencies

All are found by CMake. Source: the `find_package` / `pkg_check_modules` calls in the listed files.

| Dependency | Minimum | Needed by | Where required |
|---|---|---|---|
| CMake | 3.24 | build | [CMakeLists.txt](CMakeLists.txt) |
| C++20 compiler (GCC or Clang) | C++20 | all | [CMakeLists.txt](CMakeLists.txt) |
| pkg-config | — | build | [CMakeLists.txt](CMakeLists.txt) |
| SDL3 | 3.2.0 | game | [CMakeLists.txt](CMakeLists.txt) |
| OpenGL development files | — | game | [CMakeLists.txt](CMakeLists.txt) |
| Python 3 | 3.11 for tools ([README.md](README.md#prerequisites)) | tests, packaging | [CMakeLists.txt](CMakeLists.txt) |
| libsndfile | 1.0.28 | audio | [src/audio/CMakeLists.txt](src/audio/CMakeLists.txt) |
| FFmpeg `libavformat`, `libavcodec`, `libswscale`, `libavutil` | — | intro video | [src/game/ui/CMakeLists.txt](src/game/ui/CMakeLists.txt) |
| Vulkan development files and `glslc` | — | Vulkan renderer (default on) | [src/rendering/vulkan/CMakeLists.txt](src/rendering/vulkan/CMakeLists.txt) |
| Qt 6 Widgets, OpenGL, Concurrent | 6.4 | launcher | [launcher/CMakeLists.txt](launcher/CMakeLists.txt) |
| Qt 6 Core, Network | — | updater | [updater/CMakeLists.txt](updater/CMakeLists.txt) |
| OpenSSL (Crypto) | — | updater | [updater/CMakeLists.txt](updater/CMakeLists.txt) |
| libarchive | — | updater | [updater/CMakeLists.txt](updater/CMakeLists.txt) |
| Ninja | — | only for `-G Ninja` | — |

Optional: `Xvfb` and `xvfb-run`. When found, CMake adds window and material tests that run on a private X server ([CMakeLists.txt](CMakeLists.txt), [src/rendering/CMakeLists.txt](src/rendering/CMakeLists.txt)).

### Installing dependencies

[scripts/install-deps.sh](scripts/install-deps.sh) detects the distribution and installs the packages with sudo:

| Distribution | Package manager | Tested in a clean container |
|---|---|---|
| Ubuntu 24.04 or newer, Debian 12 or newer | apt | Ubuntu 24.04 |
| Fedora 41 or newer | dnf | Fedora 45 |
| Arch Linux and derivatives | pacman | Arch (rolling) |

What it does:

- Installs the compiler, CMake, Ninja, SDL3, Qt 6, Vulkan headers and `glslc`, libsndfile, OpenSSL, libarchive, the system FFmpeg development files, and Xvfb (for the window and material tests). The exact package names per distribution are in the script.
- If the distribution has no SDL3 3.2.0 or newer (Ubuntu 24.04 does not), it builds SDL 3.4.18 from the official tarball, checks its SHA-256, and installs it to `work/deps/sdl3`. `scripts/build.sh` finds it there.

Options:

| Option | Meaning |
|---|---|
| `--no-system-ffmpeg` | Skip the distribution FFmpeg; use the pinned build (next section). CI uses this |
| `--packaging` | Also install AppImage and release tools (patchelf, nasm, gpg, desktop-file-utils, …) |
| `--sdl-prefix DIR` | Where to build SDL3 if needed (default `work/deps/sdl3`) |
| `--no-xvfb` | Skip Xvfb; the window and material tests are then not registered |
| `--dry-run` | Print the package manager commands only |

Fedora's `ffmpeg-free-devel` has no WMV3 decoder, so the intro video does not play with it. Use the pinned FFmpeg build or RPM Fusion's `ffmpeg-devel`.

CI runs `scripts/install-deps.sh --sdl-prefix "$RUNNER_TEMP/c4-prefix" --no-system-ffmpeg --packaging` on Ubuntu 24.04 ([.github/workflows/native.yml](.github/workflows/native.yml)).

### FFmpeg: system copy or pinned LGPL build

- **Plain configure** uses whatever FFmpeg `pkg-config` finds. On a desktop distribution this is usually the system FFmpeg.
- **Release builds** use a minimal, LGPL-only WMV3/ASF decoder build of FFmpeg 8.1.3 with pinned hashes ([packaging/build_ffmpeg.py](packaging/build_ffmpeg.py), [packaging/ffmpeg.lock.json](packaging/ffmpeg.lock.json)).

To build and use the pinned FFmpeg ([README.md](README.md#build-and-inspect)):

```bash
python3 packaging/build_ffmpeg.py --prefix work/tools/ffmpeg-prefix --tools-dir work/tools
export C4_FFMPEG_PREFIX="$PWD/work/tools/ffmpeg-prefix"
export PKG_CONFIG_PATH="$C4_FFMPEG_PREFIX/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
```

You can also pass `-DCMAKE_PREFIX_PATH=$PWD/work/tools/ffmpeg-prefix` instead of `PKG_CONFIG_PATH`.

## Configure options

| Option | Default | Meaning |
|---|---|---|
| `CMAKE_BUILD_TYPE` | (none) | Use `Release` for play, `Debug` for debugging |
| `C4_ENABLE_VULKAN` | `ON` | Build the Vulkan renderer. `OFF` builds OpenGL only and skips the project's only `glslc` lookup ([src/rendering/vulkan/CMakeLists.txt](src/rendering/vulkan/CMakeLists.txt)). [README.md](README.md#prerequisites) still lists Vulkan and `glslc` as configure dependencies; a host without them is untested |
| `C4_VERSION` | `0.1.4` | Version baked into the binaries. Must be `MAJOR.MINOR.PATCH[-pre]`, no leading `v` |
| `BUILD_TESTING` | `ON` | Build and register the CTest suite |
| `C4_ORIGINAL_ASSET_ROOT` | `work/original/app` | Imported original game folder used by asset-backed tests |

Sources: [CMakeLists.txt](CMakeLists.txt), [src/game/CMakeLists.txt](src/game/CMakeLists.txt).

## Build

```bash
cmake --build build --parallel
```

Outputs:

- `build/citroen-c4-robot` — the game.
- `build/launcher/c4-launcher` — the Qt launcher.
- `build/src/assets/asset_inspector`, `build/src/assets/world_inspector`, `build/src/physics/c4-physics-query` — inspection tools ([README.md](README.md)).

Check the build:

```bash
./build/citroen-c4-robot --help
./build/citroen-c4-robot --diagnostics
```

## Tests

```bash
ctest --test-dir build --output-on-failure
```

The suite has asset-free tests (settings, importer safety, physics, audio, …) and asset-backed tests.
To run one test by name:

```bash
ctest --test-dir build -R runtime-settings --output-on-failure
```

### Original assets for tests

Asset-backed tests (for example `c4_vehicle_source_boundary`, `c4_robot_phase_source_boundary`, `c4_game_runtime_source_boundary`) read the original game from `C4_ORIGINAL_ASSET_ROOT` ([src/game/CMakeLists.txt:62–70](src/game/CMakeLists.txt)).

1. Import your own copy once. From the installer:

   ```bash
   python3 tools/import_assets.py \
     --installer Citroen-C4-Robot_Win_TR_Installer.exe \
     --output work/original \
     --innoextract /path/to/innoextract
   ```

   Or from an installed game folder: `--directory /path/to/game` instead of `--installer` ([tools/import_assets.py](tools/import_assets.py)).
2. If the game folder is elsewhere, point the tests at it:

   ```bash
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
     -DC4_ORIGINAL_ASSET_ROOT=/absolute/path/to/app
   ```

Tests only read this folder. Never commit original files: the repository and releases contain no copyrighted game assets ([ENGINE_ARCHITECTURE.md](docs/ENGINE_ARCHITECTURE.md#scope-and-evidence-policy)).
Full import details: [README.md](README.md#import-user-owned-original-assets).

## Packaging (AppImage)

The release packager is [packaging/package_native.py](packaging/package_native.py). It builds a signed tarball and AppImage from an existing build directory.

```bash
export C4_FFMPEG_PREFIX="$PWD/work/tools/ffmpeg-prefix"
export C4_RUNTIME_LIBRARY_PATH="$C4_FFMPEG_PREFIX/lib"
SOURCE_DATE_EPOCH=0 python3 packaging/package_native.py \
  --build-dir build --output dist --version 0.1.4 \
  --signing-key /absolute/private-ed25519.pem --tools-dir work/tools
```

Rules ([README.md](README.md#native-packaging-and-release-checks)):

- `--version` must equal the build's `C4_VERSION`.
- `--output` must not exist yet.
- The signing key is an unencrypted Ed25519 PEM kept outside the source tree. A locally generated key tests packaging only; it is not a publisher identity.
- Build with the pinned FFmpeg prefix, not the system FFmpeg.

The CI release job runs the same script ([.github/workflows/native.yml](.github/workflows/native.yml)).

## Continuous integration

[.github/workflows/native.yml](.github/workflows/native.yml) runs on every push and pull request:

| Job | Runs on | What it does |
|---|---|---|
| `build` | Ubuntu 24.04 | `scripts/install-deps.sh`, pinned FFmpeg, `scripts/build.sh`, Python unit tests, `ctest`. On `v*` tags it also builds, signs and checks the tarball and AppImage twice to prove the output is reproducible |
| `packaging` | `archlinux:latest` container | Packaging checks under `packaging/tests` and `packaging/appimage`. They need Arch's pacman metadata and the `licenses` package |
| `release` | Ubuntu 24.04, `v*` tags only | Publishes the signed artifacts after `build` and `packaging` pass |

CI has no original game assets, so the asset-backed tests are not registered there. Branch builds cache the SDL3 and pinned FFmpeg prefixes. Tag builds always rebuild them. If a test fails, the logs are uploaded as the `test-logs` artifact.

## Troubleshooting

| Configure error mentions | Cause | Fix |
|---|---|---|
| `sdl3>=3.2.0` | SDL3 ≥ 3.2.0 missing | Install SDL3 dev files, or build SDL 3.4.18 into a prefix and add it to `CMAKE_PREFIX_PATH` |
| `C4_GLSLC_EXECUTABLE` | `glslc` missing | Install `glslc` (shaderc). `-DC4_ENABLE_VULKAN=OFF` skips this lookup |
| `libavformat`, `libavcodec`, `libswscale` or `libavutil` | FFmpeg dev files missing | Install FFmpeg dev files, or build the pinned prefix above |
| `Qt6` | Qt 6 dev files missing | Install Qt 6 Base (Widgets, OpenGL, Concurrent, Network) |
| `C4_VERSION must be a semantic version` | Bad `-DC4_VERSION` | Use e.g. `0.1.4`, without `v` |

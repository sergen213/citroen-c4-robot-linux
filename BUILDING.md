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

### Ubuntu 24.04 packages

The CI workflow installs these ([.github/workflows/native.yml](.github/workflows/native.yml), step "Install native dependencies"):

```bash
sudo apt-get install -y build-essential cmake ninja-build pkg-config curl patchelf file \
  desktop-file-utils nasm qt6-base-dev qt6-wayland libqt6opengl6-dev libvulkan-dev \
  libgl1-mesa-dev glslc libssl-dev libarchive-dev libsndfile1-dev libglm-dev openssl \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev \
  libwayland-dev libxkbcommon-dev libxkbcommon-x11-0 libasound2-dev libpulse-dev \
  libudev-dev libxcb-cursor0
```

Ubuntu 24.04 may not ship SDL3 ≥ 3.2.0. The workflow then builds SDL 3.4.18 from its official release tarball into a private prefix.
The workflow does not install FFmpeg from apt. It builds its own (next section).

On other distributions, install the same libraries with your package manager. Package names differ.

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

## Troubleshooting

| Configure error mentions | Cause | Fix |
|---|---|---|
| `sdl3>=3.2.0` | SDL3 ≥ 3.2.0 missing | Install SDL3 dev files, or build SDL 3.4.18 into a prefix and add it to `CMAKE_PREFIX_PATH` |
| `C4_GLSLC_EXECUTABLE` | `glslc` missing | Install `glslc` (shaderc). `-DC4_ENABLE_VULKAN=OFF` skips this lookup |
| `libavformat`, `libavcodec`, `libswscale` or `libavutil` | FFmpeg dev files missing | Install FFmpeg dev files, or build the pinned prefix above |
| `Qt6` | Qt 6 dev files missing | Install Qt 6 Base (Widgets, OpenGL, Concurrent, Network) |
| `C4_VERSION must be a semantic version` | Bad `-DC4_VERSION` | Use e.g. `0.1.4`, without `v` |

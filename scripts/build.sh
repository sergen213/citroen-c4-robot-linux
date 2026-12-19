#!/usr/bin/env bash
# Configure, build and test the native game, launcher and updater.
# Runs the documented commands:
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build --parallel
#   ctest --test-dir build --output-on-failure
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: scripts/build.sh [options] [-- extra cmake configure arguments]

  --build-dir DIR      Build directory (default: build)
  --build-type TYPE    CMAKE_BUILD_TYPE (default: Release)
  --jobs N             Parallel build jobs (default: the generator's choice)
  --no-vulkan          Build the OpenGL renderer only (-DC4_ENABLE_VULKAN=OFF; no glslc needed)
  --asset-root DIR     Imported original game folder (the app directory) for the
                       asset-backed tests (-DC4_ORIGINAL_ASSET_ROOT). Default: work/original/app
  --ffmpeg-prefix DIR  Pinned FFmpeg prefix from packaging/build_ffmpeg.py
                       (default: $C4_FFMPEG_PREFIX when set, else the system FFmpeg)
  --sdl-prefix DIR     SDL3 prefix from scripts/install-deps.sh (default: work/deps/sdl3 if present)
  --prefix DIR         Extra CMAKE_PREFIX_PATH entry (repeatable)
  --version X.Y.Z      Version baked into the binaries (-DC4_VERSION)
  --no-test            Configure and build only; skip ctest
  -h, --help           Show this help.
EOF
}

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir=build
build_type=Release
jobs=""
asset_root=""
ffmpeg_prefix="${C4_FFMPEG_PREFIX:-}"
sdl_prefix="$repo_root/work/deps/sdl3"
extra_prefixes=()
configure_args=()
run_tests=1

need_value() { [[ $# -ge 2 && -n "$2" ]] || { echo "$1 needs a value" >&2; exit 2; }; }
while (($#)); do
    case "$1" in
        --build-dir) need_value "$@"; build_dir="$2"; shift ;;
        --build-type) need_value "$@"; build_type="$2"; shift ;;
        --jobs) need_value "$@"; jobs="$2"; shift ;;
        --no-vulkan) configure_args+=(-DC4_ENABLE_VULKAN=OFF) ;;
        --asset-root) need_value "$@"; asset_root="$2"; shift ;;
        --ffmpeg-prefix) need_value "$@"; ffmpeg_prefix="$2"; shift ;;
        --sdl-prefix) need_value "$@"; sdl_prefix="$2"; shift ;;
        --prefix) need_value "$@"; extra_prefixes+=("$2"); shift ;;
        --version) need_value "$@"; configure_args+=("-DC4_VERSION=$2"); shift ;;
        --no-test) run_tests=0 ;;
        -h|--help) usage; exit 0 ;;
        --) shift; configure_args+=("$@"); break ;;
        *) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

cd "$repo_root"

prefixes=()
pkg_paths=()
if [[ -n "$ffmpeg_prefix" ]]; then
    [[ -d "$ffmpeg_prefix/lib/pkgconfig" ]] || { echo "No FFmpeg prefix at $ffmpeg_prefix" >&2; exit 1; }
    pkg_paths+=("$ffmpeg_prefix/lib/pkgconfig")
fi
if [[ -d "$sdl_prefix" ]]; then
    prefixes+=("$sdl_prefix")
    pkg_paths+=("$sdl_prefix/lib/pkgconfig")
fi
[[ -n "$ffmpeg_prefix" ]] && prefixes+=("$ffmpeg_prefix")
prefixes+=("${extra_prefixes[@]}")
if ((${#pkg_paths[@]})); then
    PKG_CONFIG_PATH="$(IFS=:; echo "${pkg_paths[*]}")${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
    export PKG_CONFIG_PATH
fi
if ((${#prefixes[@]})); then
    configure_args=("-DCMAKE_PREFIX_PATH=$(IFS=';'; echo "${prefixes[*]}")" "${configure_args[@]}")
fi
if [[ -n "$asset_root" ]]; then
    [[ -d "$asset_root" ]] || { echo "Asset root is not a directory: $asset_root" >&2; exit 1; }
    configure_args+=("-DC4_ORIGINAL_ASSET_ROOT=$(realpath -- "$asset_root")")
fi

set -x
cmake -S . -B "$build_dir" -G Ninja "-DCMAKE_BUILD_TYPE=$build_type" "${configure_args[@]}"
cmake --build "$build_dir" --parallel ${jobs:+"$jobs"}
if ((run_tests)); then
    ctest --test-dir "$build_dir" --output-on-failure
fi

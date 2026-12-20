#!/usr/bin/env bash
# Install the native build, test and (optionally) packaging dependencies.
# Supports apt (Ubuntu 24.04+, Debian 12+), dnf (Fedora 41+) and pacman (Arch).
# When the distribution has no SDL3 >= 3.2.0, SDL 3.4.18 is built from its
# official release tarball (hash-checked) into a private prefix.
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: scripts/install-deps.sh [options]

  --sdl-prefix DIR     Where to build SDL3 if the distribution lacks SDL3 >= 3.2.0
                       (default: <repo>/work/deps/sdl3). scripts/build.sh picks it up.
  --no-system-ffmpeg   Do not install distribution FFmpeg development files
                       (use with packaging/build_ffmpeg.py, as CI does).
  --packaging          Also install AppImage/release tools (patchelf, nasm, gpg, ...).
  --no-xvfb            Skip Xvfb/xvfb-run (they enable the X11 window and material tests).
  --dry-run            Print the package manager commands without running them.
  -h, --help           Show this help.
EOF
}

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
sdl_prefix="$repo_root/work/deps/sdl3"
system_ffmpeg=1
packaging=0
xvfb=1
dry_run=0

while (($#)); do
    case "$1" in
        --sdl-prefix) [[ $# -ge 2 ]] || { echo "--sdl-prefix needs a directory" >&2; exit 2; }
                      sdl_prefix="$2"; shift ;;
        --sdl-prefix=*) sdl_prefix="${1#*=}" ;;
        --no-system-ffmpeg) system_ffmpeg=0 ;;
        --packaging) packaging=1 ;;
        --no-xvfb) xvfb=0 ;;
        --dry-run) dry_run=1 ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

if [[ "$(uname -s)" != Linux || "$(uname -m)" != x86_64 ]]; then
    echo "Only Linux x86_64 is supported." >&2
    exit 1
fi

sudo_cmd=()
if ((EUID != 0)); then
    command -v sudo >/dev/null || { echo "Run as root or install sudo." >&2; exit 1; }
    sudo_cmd=(sudo)
fi

run() {
    printf '+ %s\n' "$*"
    ((dry_run)) || "$@"
}

[[ -r /etc/os-release ]] || { echo "/etc/os-release is missing; cannot detect the distribution." >&2; exit 1; }
# shellcheck disable=SC1091
. /etc/os-release
family=""
for id in ${ID:-} ${ID_LIKE:-}; do
    case "$id" in
        debian|ubuntu) family=apt; break ;;
        fedora|rhel) family=dnf; break ;;
        arch) family=pacman; break ;;
    esac
done
[[ -n "$family" ]] || {
    echo "Unsupported distribution '${ID:-unknown}'. Install the packages listed in BUILDING.md manually." >&2
    exit 1
}
echo "Detected ${PRETTY_NAME:-$ID} -> $family"

# Packages needed to configure, build and run the asset-free test suite.
case "$family" in
apt)
    packages=(build-essential cmake ninja-build pkg-config python3 curl
        qt6-base-dev libqt6opengl6-dev libvulkan-dev libgl1-mesa-dev glslc
        libssl-dev libarchive-dev libsndfile1-dev libglm-dev libpng-dev openssl
        # SDL3 source build: X11, Wayland, audio and input backends.
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev
        libxfixes-dev libxss-dev libxtst-dev libwayland-dev libxkbcommon-dev
        libasound2-dev libpulse-dev libudev-dev)
    ffmpeg_packages=(libavformat-dev libavcodec-dev libswscale-dev libavutil-dev)
    xvfb_packages=(xvfb xauth)
    packaging_packages=(patchelf file desktop-file-utils nasm gpg qt6-wayland
        libxkbcommon-x11-0 libxcb-cursor0)
    ;;
dnf)
    packages=(gcc-c++ make cmake ninja-build pkgconf-pkg-config python3 curl
        SDL3-devel qt6-qtbase-devel mesa-libGL-devel vulkan-loader-devel vulkan-headers glslc
        openssl-devel libarchive-devel libsndfile-devel glm-devel libpng-devel openssl)
    # ffmpeg-free lacks patented decoders such as WMV3 (intro video); the
    # pinned LGPL build (packaging/build_ffmpeg.py) or RPM Fusion's ffmpeg-devel has it.
    ffmpeg_packages=(ffmpeg-free-devel)
    xvfb_packages=(xorg-x11-server-Xvfb xvfb-run xorg-x11-xauth)
    packaging_packages=(patchelf file desktop-file-utils nasm gnupg2 qt6-qtwayland
        binutils xz)
    ;;
pacman)
    packages=(base-devel cmake ninja pkgconf python curl sdl3 qt6-base mesa
        vulkan-headers vulkan-icd-loader shaderc openssl libarchive libsndfile glm libpng)
    ffmpeg_packages=(ffmpeg)
    xvfb_packages=(xorg-server-xvfb xorg-xauth)
    packaging_packages=(patchelf file desktop-file-utils nasm gnupg qt6-wayland)
    ;;
esac
((system_ffmpeg)) && packages+=("${ffmpeg_packages[@]}")
((xvfb)) && packages+=("${xvfb_packages[@]}")
((packaging)) && packages+=("${packaging_packages[@]}")

case "$family" in
apt)
    export DEBIAN_FRONTEND=noninteractive
    run "${sudo_cmd[@]}" apt-get update
    run "${sudo_cmd[@]}" apt-get install -y "${packages[@]}"
    candidate="$(apt-cache policy libsdl3-dev 2>/dev/null | awk '$1 == "Candidate:" { print $2 }')"
    if [[ -n "$candidate" && "$candidate" != '(none)' ]] && dpkg --compare-versions "$candidate" ge 3.2.0; then
        run "${sudo_cmd[@]}" apt-get install -y libsdl3-dev
    fi
    ;;
dnf)
    run "${sudo_cmd[@]}" dnf install -y "${packages[@]}"
    ;;
pacman)
    run "${sudo_cmd[@]}" pacman -Syu --noconfirm --needed "${packages[@]}"
    ;;
esac

((dry_run)) && exit 0

sdl_ok() {
    PKG_CONFIG_PATH="$sdl_prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}" \
        pkg-config --atleast-version=3.2.0 sdl3
}
if sdl_ok; then
    echo "SDL3 >= 3.2.0: found"
else
    sdl_version=3.4.18
    sdl_sha256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
    echo "SDL3 >= 3.2.0 not packaged; building SDL $sdl_version into $sdl_prefix"
    work="$(mktemp -d "${TMPDIR:-/tmp}/c4-sdl.XXXXXX")"
    trap 'rm -rf -- "$work"' EXIT
    tarball="$work/SDL3-$sdl_version.tar.gz"
    curl --fail --location --retry 3 --output "$tarball" \
        "https://github.com/libsdl-org/SDL/releases/download/release-$sdl_version/SDL3-$sdl_version.tar.gz"
    # Digest: https://api.github.com/repos/libsdl-org/SDL/releases/tags/release-3.4.18
    echo "$sdl_sha256  $tarball" | sha256sum --check
    tar -xzf "$tarball" -C "$work"
    cmake -S "$work/SDL3-$sdl_version" -B "$work/build" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$sdl_prefix" \
        -DCMAKE_INSTALL_LIBDIR=lib -DSDL_SHARED=ON -DSDL_STATIC=OFF \
        -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF
    cmake --build "$work/build" --parallel "$(nproc)"
    cmake --install "$work/build"
    mkdir -p "$sdl_prefix/share/licenses/SDL3"
    cp "$work/SDL3-$sdl_version/LICENSE.txt" "$sdl_prefix/share/licenses/SDL3/LICENSE.txt"
    sdl_ok
    echo "SDL3 installed; add -DCMAKE_PREFIX_PATH=$sdl_prefix (scripts/build.sh does this automatically)"
fi

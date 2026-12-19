#!/bin/sh
# Run one command inside an invisible private KWin (virtual backend), never on the
# user's desktop. Private HOME/XDG dirs live under $C4_PERF_SCRATCH (required).
# Usage: C4_PERF_SCRATCH=/abs/dir tools/perf_private_kwin.sh [--width W --height H] -- cmd args...
set -eu
width=3840
height=2160
while [ $# -gt 0 ]; do
    case "$1" in
        --width) width=$2; shift 2 ;;
        --height) height=$2; shift 2 ;;
        --) shift; break ;;
        *) echo "perf_private_kwin: unknown option $1" >&2; exit 2 ;;
    esac
done
[ $# -gt 0 ] || { echo "perf_private_kwin: missing command" >&2; exit 2; }
: "${C4_PERF_SCRATCH:?set C4_PERF_SCRATCH to an absolute scratch directory}"
scratch=$C4_PERF_SCRATCH
mkdir -p "$scratch/home" "$scratch/config" "$scratch/data" "$scratch/cache" "$scratch/kwin-config" "$scratch/kwin-data"
socket="c4perf-$$"
session="$scratch/session-$$.sh"
status="$scratch/session-$$.status"
# kwin_wayland does not forward arguments to the session program; quote them into a script.
{
    printf '#!/bin/sh\n'
    printf 'export HOME=%s XDG_CONFIG_HOME=%s XDG_DATA_HOME=%s XDG_CACHE_HOME=%s\n' \
        "'$scratch/home'" "'$scratch/config'" "'$scratch/data'" "'$scratch/cache'"
    printf 'export SDL_VIDEODRIVER=wayland SDL_AUDIODRIVER=dummy WAYLAND_DISPLAY=%s\n' "$socket"
    printf 'unset DISPLAY\n'
    printf 'cd %s\n' "'$PWD'"
    for arg in "$@"; do printf "'%s' " "$(printf '%s' "$arg" | sed "s/'/'\\\\''/g")"; done
    printf '\necho $? > %s\n' "'$status'"
} > "$session"
chmod +x "$session"
env -u DISPLAY -u WAYLAND_DISPLAY HOME="$scratch/home" XDG_CONFIG_HOME="$scratch/kwin-config" \
    XDG_DATA_HOME="$scratch/kwin-data" dbus-run-session -- kwin_wayland --virtual \
    --width "$width" --height "$height" --scale 1 --socket "$socket" --no-lockscreen \
    --no-global-shortcuts --no-kactivities --exit-with-session "$session" \
    > "$scratch/kwin-$$.log" 2>&1 || true
code=$(cat "$status" 2>/dev/null || echo 125)
rm -f "$session" "$status"
exit "$code"

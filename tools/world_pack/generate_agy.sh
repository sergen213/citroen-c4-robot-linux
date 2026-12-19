#!/usr/bin/env bash
# One Nano Banana 3 call per prepared reference through the Antigravity CLI (agy),
# for when the GPT Image 2 route (tools/ui_pack/generate.sh) is out of quota.
# Same inputs and outputs: WORK/refs/<stem>.png + .json -> WORK/gpt/<stem>.png,
# WORK/logs/<stem>.agy.log, and WORK/logs/<stem>.method = agy/nano-banana-3
# (world_pack.py pack records it in the manifest). Skips finished stems.
# Usage: tools/world_pack/generate_agy.sh WORK [JOBS] [stem...]
set -euo pipefail
work=$(realpath "$1"); jobs=${2:-2}; shift $(( $# > 1 ? 2 : 1 ))
mkdir -p "$work/gpt" "$work/logs" "$work/agy"
agy=${AGY:-$HOME/.local/bin/agy}

one() {
    local work=$1 agy=$2 stem=$3
    local ref="$work/refs/$stem.png" meta="$work/refs/$stem.json" log="$work/logs/$stem.agy.log"
    local raw="$work/agy/$stem.png"
    [[ -s "$work/gpt/$stem.png" ]] && return 0
    local aspect prompt
    aspect=$(jq -r .aspect "$meta"); prompt=$(jq -r .prompt "$meta")
    (cd "$work/agy" && timeout 600 "$agy" --print-timeout 500s --dangerously-skip-permissions \
        --add-dir "$work" -p "Use Nano Banana 3 image generation (your image generation tool) exactly \
once, with input image $ref and aspect ratio $aspect. Prompt: $prompt Save the generated image as $raw. \
Then reply with only the tool/model name used and the saved path, or the exact error text.") > "$log" 2>&1 || true
    if [[ ! -s "$raw" ]]; then echo "FAIL $stem (see $log)"; return 0; fi
    uv run --no-project --with pillow python -c "import sys; from PIL import Image; \
Image.open(sys.argv[1]).convert('RGB').save(sys.argv[2])" "$raw" "$work/gpt/$stem.png"
    echo "agy/nano-banana-3" > "$work/logs/$stem.method"
    echo "OK $stem"
}
export -f one
if (( $# )); then printf '%s\n' "$@"; else ls "$work/refs" | sed -n 's/\.json$//p'; fi |
    xargs -P "$jobs" -I{} bash -c 'one "$@"' _ "$work" "$agy" {}

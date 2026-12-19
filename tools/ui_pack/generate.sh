#!/usr/bin/env bash
# One GPT Image 2 call per prepared reference (WORK/refs/<stem>.png + .json);
# saves WORK/gpt/<stem>.png and WORK/logs/<stem>.log. Skips finished stems.
# Usage: [C4_IMAGE_MODEL=provider/model] tools/ui_pack/generate.sh WORK [JOBS] [stem...]
# Default model: openai-codex/gpt-image-2.
set -euo pipefail
work=$(realpath "$1"); jobs=${2:-3}; shift $(( $# > 1 ? 2 : 1 ))
export C4_IMAGE_MODEL=${C4_IMAGE_MODEL:-openai-codex/gpt-image-2}
mkdir -p "$work/gpt" "$work/logs"
overlay="$work/image.yml"
printf 'generate_image:\n  enabled: true\nmemory:\n  backend: none\nautolearn:\n  enabled: false\n' > "$overlay"

one() {
    local work=$1 overlay=$2 stem=$3
    local ref="$work/refs/$stem.png" meta="$work/refs/$stem.json" log="$work/logs/$stem.log"
    [[ -s "$work/gpt/$stem.png" ]] && return 0
    local aspect prompt
    aspect=$(jq -r .aspect "$meta"); prompt=$(jq -r .prompt "$meta")
    timeout 900 omp --config="$overlay" --no-session --no-skills --tools=generate_image \
        --model=openai-codex/gpt-6.3-astra -p "Use generate_image exactly once with model \
$C4_IMAGE_MODEL, aspect_ratio $aspect, input path $ref, and this exact subject/prompt: \
$prompt Return only provider, model and output path(s) or the exact error." > "$log" 2>&1 || true
    local out
    out=$(grep -oE '/tmp/omp-image-[A-Za-z0-9_-]+\.(png|webp|jpe?g)' "$log" | head -1 || true)
    if [[ -z "$out" || ! -s "$out" ]]; then echo "FAIL $stem (see $log)"; return 0; fi
    cp "$out" "$work/logs/$stem.raw.${out##*.}"
    uv run --no-project --with pillow python -c "import sys; from PIL import Image; \
Image.open(sys.argv[1]).convert('RGB').save(sys.argv[2])" "$out" "$work/gpt/$stem.png"
    echo "OK $stem"
}
export -f one
if (( $# )); then printf '%s\n' "$@"; else ls "$work/refs" | sed -n 's/\.json$//p'; fi |
    xargs -P "$jobs" -I{} bash -c 'one "$@"' _ "$work" "$overlay" {}

#!/usr/bin/env bash
# =============================================================================
# carp-wgpu-kit / build-wasm.sh
# Turnkey Carp -> C99 -> WebAssembly + Dawn WebGPU (`emdawnwebgpu`) Builder
#
# Usage:
#   ../carp-wgpu-kit/build-wasm.sh [PROJECT_DIR] [ENTRY_CARP] [OUT_JS]
# Environment overrides:
#   EXTRA_EXPORTS=",_my_custom_fn"   (appended to standard _wkit_* exports)
#   INITIAL_MEMORY=67108864          (default 64 MB, growth enabled)
#   CARP_FORK_DIR=/home/sqrew/Desktop/Carp-fork
#   EMSDK_DIR=/home/sqrew/Programs/emsdk
# =============================================================================

set -e

KIT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DESK_DIR="$(cd "$KIT_DIR/.." && pwd)"
PROJ_DIR="$(cd "${1:-$PWD}" && pwd)"
ENTRY_CARP="${2:-$PROJ_DIR/src/main.carp}"
OUT_JS="${3:-$PROJ_DIR/index.js}"

CARP_FORK_DIR="${CARP_FORK_DIR:-$DESK_DIR/Carp-fork}"
CARP_BIN="${CARP:-/home/sqrew/.local/bin/carp}"
PARENS_CHECKER="${PARENS_CHECKER:-$DESK_DIR/carp-parens-checker/out/carp-parens-checker}"
EMSDK_DIR="${EMSDK_DIR:-/home/sqrew/Programs/emsdk}"
INITIAL_MEMORY="${INITIAL_MEMORY:-67108864}"

cd "$PROJ_DIR"

if [ -x "$PARENS_CHECKER" ] && [ -d "$PROJ_DIR/src" ]; then
    echo "=== 1. Checking Carp Parentheses ==="
    "$PARENS_CHECKER" "$PROJ_DIR"/src/*.carp
fi

echo "=== 2. Generating Standalone C99 (out/main.c) from $ENTRY_CARP ==="
CARP_DIR="$CARP_FORK_DIR" "$CARP_BIN" -b --optimize --generate-only "$ENTRY_CARP"

echo "=== 3. Compiling C99 to WebAssembly + WebGPU ==="
source "$EMSDK_DIR/emsdk_env.sh"

INC_FLAGS=()
if [ -d "$PROJ_DIR/src" ]; then
    INC_FLAGS+=("-I$PROJ_DIR/src")
fi
INC_FLAGS+=("-I$PROJ_DIR")
for crate in "$DESK_DIR"/carp-*; do
    if [ -d "$crate" ]; then
        INC_FLAGS+=("-I$crate")
    fi
done
INC_FLAGS+=("-I$CARP_FORK_DIR/core/")

BASE_EXPORTS="_main,_wkit_set_param,_wkit_get_param,_wkit_set_input_state,_wkit_trigger_cmd,_wkit_resize_canvas,_wkit_shutdown_wgpu,_malloc,_free"
ALL_EXPORTS="${BASE_EXPORTS}${EXTRA_EXPORTS:-}"

emcc -O3 -c "$PROJ_DIR/out/main.c" \
  "${INC_FLAGS[@]}" \
  --use-port=emdawnwebgpu \
  -o "$PROJ_DIR/out/main.o"

em++ -O3 "$PROJ_DIR/out/main.o" \
  --use-port=emdawnwebgpu \
  -sUSE_GLFW=3 \
  -sASYNCIFY=1 \
  -sASYNCIFY_STACK_SIZE=65536 \
  -sSTACK_SIZE=4194304 \
  -sINITIAL_MEMORY="$INITIAL_MEMORY" \
  -sALLOW_MEMORY_GROWTH=1 \
  -sEXPORTED_FUNCTIONS="$ALL_EXPORTS" \
  -sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToUTF8,lengthBytesUTF8 \
  -o "$OUT_JS"

rm -rf "$PROJ_DIR/out"
echo "=== WebGPU WASM Build Succeeded: $OUT_JS ==="

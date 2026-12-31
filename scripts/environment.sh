#!/bin/bash
# Source from Bash. All tool downloads and the IDF Python environment stay under this project.
set -eo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

umask 077
export MROOT="$PWD"
export HOME="$MROOT/.local/home" TMPDIR="$MROOT/.local/tmp" GIT_TERMINAL_PROMPT=0
export PATH="$MROOT/.local/bin:$PATH"
export XDG_CACHE_HOME="$MROOT/.local/cache" PIP_CACHE_DIR="$MROOT/.local/cache/pip" IDF_TOOLS_PATH="$MROOT/.local/toolchains" CCACHE_DIR="$MROOT/.local/cache/ccache" IDF_COMPONENT_CACHE_PATH="$MROOT/.local/cache/components" UV_CACHE_DIR="$MROOT/.local/cache/uv"
export IDF_PATH="$MROOT/.local/esp-idf" MOSAICO_UTILS="$MROOT/.local/esp-mosaico-vibe/submodule/esp-mosaico-utils" MOSAICO_IRIS_VENV="$MROOT/.local/iris-venv"
export IDF_EXPORT_S31="$IDF_PATH/export.sh" MUSE_SDK_TOKEN_FRAGMENT=''

export IDF_TARGET=esp32s31 IDF_PREVIEW=1
export SDK="$MROOT/.local/muse-gadget-sdk/esp32"
export RUNNER="$MOSAICO_UTILS/mosaico-tools/skills/idf-low-noise-build/scripts/idf_low_noise_build.py"
mkdir -p "$TMPDIR" "$XDG_CACHE_HOME" "$HOME" "$MROOT/.local/logs" "$MROOT/.local/bin"
if [ "${BOOTSTRAP:-0}" != 1 ]; then
  . "$IDF_EXPORT_S31" > "$MROOT/.local/logs/export.log" 2>&1
fi

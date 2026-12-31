#!/bin/bash
# Only the secure AppKit field accepts credentials. The local file below holds
# the selected USB board ID, never a token.
set -eo pipefail
cd "$(dirname "$0")/.."
BOOTSTRAP=1
source scripts/environment.sh
ulimit -c 0
vibe="$MROOT/.local/esp-mosaico-vibe-update"
project="$vibe/projects/muse_mosaico"
export MOSAICO_UTILS="$vibe/submodule/esp-mosaico-utils"
if [[ ! -f .local/usb-device-id ]]; then
  echo "请先配置本机 Mosaico 设备 ID。"
  exit 1
fi
if [[ ! -e "$project" && ! -L "$project" ]]; then
  ln -s "$MROOT" "$project"
  trap 'if [[ -L "$project" && "$(readlink "$project")" == "$MROOT" ]]; then unlink "$project"; fi' EXIT
fi
if [[ ! -L "$project" || "$(readlink "$project")" != "$MROOT" ]]; then
  echo "当前工作区已连接其他项目，已停止。"
  exit 1
fi
if [[ "$1" != --socks5 ]] && [[ ! -x .local/bin/muse-token || scripts/TokenTransfer.swift -nt .local/bin/muse-token ||
      scripts/TokenInput.swift -nt .local/bin/muse-token || scripts/Seal.swift -nt .local/bin/muse-token ]]; then
  export CLANG_MODULE_CACHE_PATH="$MROOT/.local/cache/clang"
  mkdir -p "$CLANG_MODULE_CACHE_PATH" .local/bin
  xcrun swiftc -module-cache-path "$CLANG_MODULE_CACHE_PATH" scripts/{TokenInput,Seal,TokenTransfer}.swift -o .local/bin/muse-token
fi
"$MOSAICO_IRIS_VENV/bin/python" scripts/usb-mosaico.py "$(cat .local/usb-device-id)" "$@"

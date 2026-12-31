#!/bin/bash
source "$(dirname "$0")/environment.sh"
export CC=/usr/bin/clang CXX=/usr/bin/clang++
dest="$MROOT/.local/preview"
python3 scripts/adapter.py "$SDK/components/muse" "$dest/adapter"
cmake -S tests -B "$dest" -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build "$dest" --parallel 6 "$@"
if [ -x "$dest/preview" ]; then
  mkdir -p "$MROOT/build/preview"
  "$dest/preview" "$MROOT/build/preview"
fi

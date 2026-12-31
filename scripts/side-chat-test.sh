#!/bin/bash
source "$(dirname "$0")/environment.sh"
export CC=/usr/bin/clang CXX=/usr/bin/clang++
export CJSON_SOURCE_DIR="$MROOT/managed_components/espressif__cjson/cJSON"
export PYTHONDONTWRITEBYTECODE=1
python3 tests/side_chat.py

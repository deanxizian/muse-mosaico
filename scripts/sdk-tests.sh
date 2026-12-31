#!/bin/bash
source "$(dirname "$0")/environment.sh"
export CC=/usr/bin/clang CXX=/usr/bin/clang++
export CJSON_SOURCE_DIR="$MROOT/managed_components/espressif__cjson/cJSON"
export PYTHONDONTWRITEBYTECODE=1
cd "$SDK/tests"
python3 -m unittest test_muse_voice_note test_muse_voice_call test_pairing_fresh_press \
    test_muse_caption_wrap test_muse_caption_hint test_muse_markdown_captions \
    test_muse_watcher_controls test_muse_chat_session test_muse_side_chat

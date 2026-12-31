#!/bin/bash
# Optional. Restore only missing, pinned SDK/tool dependencies inside this project.
# --check verifies an existing setup, without fetching or changing it.
BOOTSTRAP=1
source "$(dirname "$0")/environment.sh"
mode="${1:-setup}"
if [[ "$mode" != "setup" && "$mode" != "--check" ]]; then
    echo "Usage: $0 [--check]" >&2
    exit 2
fi
if [ ! -x "$MROOT/.local/bin/python3" ] && [ "$mode" = setup ]; then
    py="$(command -v python3.12 || true)"
    if [ ! -x "$py" ]; then
        echo "Python 3.12 is required on PATH." >&2
        exit 1
    fi
    ln -s "$py" "$MROOT/.local/bin/python3"
fi
"$MROOT/.local/bin/python3" -c 'import sys; assert sys.version_info[:2] == (3,12)'

check_revision() {
    local root="$1" sha="$2"
    if [ ! -e "$root/.git" ] || [ "$(git -C "$root" rev-parse HEAD)" != "$sha" ]; then
        echo "Check SDK checkout at $root (expected $sha). No existing checkout will be replaced." >&2
        exit 1
    fi
}

checkout() {
    local name="$1" repo="$2" sha="$3" root="$MROOT/.local/$1"
    if [ ! -e "$root" ] && [ "$mode" = setup ]; then
        git init -q "$root"
        git -C "$root" remote add origin "https://github.com/$repo.git"
        git -C "$root" fetch --depth=1 --no-tags origin "$sha"
        git -C "$root" checkout --quiet --detach FETCH_HEAD
    fi
    check_revision "$root" "$sha"
    printf '%s  %s\n' "$name" "$sha"
}

checkout muse-gadget-sdk meta/muse-gadget-sdk 61fa0f101b6900e0d3a1df28435092bfd781a34c
checkout esp-idf espressif/esp-idf 7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe
checkout esp-mosaico-vibe esp-mosaico/esp-mosaico-vibe 1872fd88c01d7807556d01fd2a19864e40a307c9
if [ "$mode" = setup ]; then
    git -C "$MROOT/.local/esp-mosaico-vibe" submodule update --init --depth 1 -- submodule/esp-mosaico-utils
    git -C "$IDF_PATH" submodule update --init --recursive --depth 1 --jobs 6
fi
check_revision "$MOSAICO_UTILS" be151ae047014e79a9c7ae0092dd203844499003
if [ "$mode" = setup ]; then
    (cd "$IDF_PATH" && python3 tools/idf_tools.py install cmake ninja && bash install.sh esp32s31)
    if [ ! -x "$MOSAICO_IRIS_VENV/bin/python" ]; then python3 -m venv "$MOSAICO_IRIS_VENV"; fi
    "$MOSAICO_IRIS_VENV/bin/python" -m pip install -r "$MOSAICO_UTILS/ESP-Iris/components/esp_iris/tools/requirements.lock"
fi
"$MOSAICO_IRIS_VENV/bin/python" -m pip check
. "$IDF_EXPORT_S31" > "$MROOT/.local/logs/export.log" 2>&1
idf.py --version
cmake --version | head -n 1
ninja --version
riscv32-esp-elf-gcc -dumpfullversion
echo "Dependency check passed."

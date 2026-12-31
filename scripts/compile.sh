#!/bin/bash
source "$(dirname "$0")/environment.sh"
run_idf() {
    python3 "$RUNNER" --project "$MROOT" --idf-path "$IDF_PATH" --log-dir "$MROOT/.local/logs/build" "$@"
}
run_idf doctor
run_idf build

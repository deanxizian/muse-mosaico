#!/bin/bash
# Local build and verification only. Never probes, modifies, or flashes a device.
set -eo pipefail
cd "$(dirname "$0")/.."
./scripts/bootstrap.sh --check
./scripts/compile.sh
./scripts/test.sh
bash scripts/side-chat-test.sh
./scripts/package.sh
(cd build && shasum -a 256 -c "Muse-Mosaico-$(tr -d '[:space:]' < ../version.txt)-vibe2.irisfw.sha256")

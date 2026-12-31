#!/bin/bash
# Build an unsigned, local Vibe 0.2 System Update. Does not open a device.
source "$(dirname "$0")/environment.sh"
python="$MOSAICO_IRIS_VENV/bin/python"
iris="$MOSAICO_UTILS/ESP-Iris/components/esp_iris/tools/esp_iris.py"
version="$(tr -d '[:space:]' < version.txt)"
stage=build/system-update
package="build/Muse-Mosaico-$version-vibe2.irisfw"
python3 scripts/verify.py
"$python" "$MOSAICO_UTILS/mosaico-tools/tools/prepare_system_update.py" \
  --partition-csv partitions_mosaico_vibe2.csv --partition-table build/partition_table/partition-table.bin \
  --application build/muse-mosaico.bin --stage-dir "$stage" --release "$version"
"$python" "$iris" bundle build "$stage/manifest.json" --component-root "$stage" --output "$package.tmp"
"$python" "$iris" bundle inspect "$package.tmp" > build/inspection.txt
python3 scripts/verify.py --inspection build/inspection.txt
mv "$package.tmp" "$package"
(cd build && shasum -a 256 "$(basename "$package")" > "$(basename "$package").sha256")
printf 'Verified  %s/%s\n' "$MROOT" "$package"

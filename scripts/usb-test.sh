#!/bin/bash
source "$(dirname "$0")/environment.sh"
export CLANG_MODULE_CACHE_PATH="$MROOT/.local/cache/clang"
mkdir -p "$CLANG_MODULE_CACHE_PATH" .local/bin .local/preview
xcrun swiftc -module-cache-path "$CLANG_MODULE_CACHE_PATH" scripts/{TokenInput,Seal,TokenTransfer}.swift -o .local/bin/muse-token
xcrun swiftc -module-cache-path "$CLANG_MODULE_CACHE_PATH" scripts/{TokenInput,TokenCheck}.swift -o .local/preview/TokenCheck
.local/preview/TokenCheck --test
# ESP-IDF uses compatibility headers for accelerated MPI and ECP. On the Mac,
# use the corresponding software implementations in the same pinned library.
C="$IDF_PATH/components/mbedtls/mbedtls/tf-psa-crypto"
DEST="$MROOT/.local/preview/host-psa"
export PYTHONPATH="$C/framework/scripts"
mkdir -p "$DEST/compat/mbedtls"
printf '#include "mbedtls/private/bignum.h"\n' >"$DEST/compat/mbedtls/bignum.h"
printf '#include "mbedtls/private/ecp.h"\n' >"$DEST/compat/mbedtls/ecp.h"
{ cmake -DCMAKE_C_FLAGS="-I$DEST/compat" -DPython3_EXECUTABLE="$(command -v python3)" -G Ninja -S "$C" -B "$DEST" -DENABLE_PROGRAMS=OFF -DGEN_FILES=OFF -DENABLE_TESTING=OFF -DMBEDTLS_FATAL_WARNINGS=OFF -DCMAKE_BUILD_TYPE=Release && cmake --build "$DEST" -j 8 --target tfpsacrypto; } > "$DEST/log" 2>&1 || { tail -14 "$DEST/log" | cut -c1-180; exit 1; }
tail -2 "$DEST/log" | cut -c1-180
/usr/bin/clang -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -Isrc -I"$C/include" -I"$C/drivers/builtin/include" -I"$C/drivers/everest/include" -I"$C/drivers/p256-m" -I"$C/extras" -I"$DEST/compat" src/envelope.c tests/recipient.c "$DEST/core/libtfpsacrypto.a" -o "$DEST/recipient"
python3 - <<'PY'
import subprocess
p=subprocess.Popen([".local/preview/host-psa/recipient"],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
key=p.stdout.readline()
assert len(key.strip())==64
data=subprocess.check_output([".local/bin/muse-token","--probe"],input=key,text=True)
assert len(data.strip())==216
out,_=p.communicate(data,timeout=10)
assert p.returncode==0
print(out.strip())
PY

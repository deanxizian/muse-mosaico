#!/bin/bash
source "$(dirname "$0")/environment.sh"
mkdir -p .local/preview
/usr/bin/clang -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -Isrc src/session.c tests/test_session.c -o .local/preview/session-tests
.local/preview/session-tests
./scripts/preview.sh > .local/logs/preview.log 2>&1 || { tail -35 .local/logs/preview.log; exit 1; }
if grep -E '\[(Warn|Error)\]' .local/logs/preview.log; then exit 1; fi
grep -E 'tests passed|rendered ' .local/logs/preview.log
python3 - <<'PY'
from pathlib import Path
import os, re
font=(Path(os.environ["SDK"])/'components/muse/fonts/muse_font_cjk_noto_16.c').read_text()
glyphs={chr(int(c,16)) for c in re.findall(r'/\* U\+([\dA-Fa-f]+) ',font)}
chars=set(re.findall('[\u3000-\u9fff\uff00-\uffef]', ''.join(p.read_text() for p in [*Path('src').glob('*.c'), Path('scripts/menu_zh.py')])))
assert not chars - glyphs, 'Missing CJK characters: '+''.join(sorted(chars-glyphs))
print(f'All {len(chars)} CJK characters in the custom UI covered.')
PY

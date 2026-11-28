#!/bin/sh
# Regenerate converted bank sources from the execution logs and rebuild.
cd "$(dirname "$0")/.." || exit 1
python3 -I tools/disasm.py baserom/spo_usa.sfc src analysis/coverage.txt --banks "${BANKS:-00,01,08,0D}" &&
python3 -I tools/gen_main.py && make compare

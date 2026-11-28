#!/bin/sh
# Regenerate the recompiled C blocks from analysis/coverage.txt and build the port runner.
cd "$(dirname "$0")/.." || exit 1
python3 -I tools/recomp.py baserom/spo_usa.sfc port/gen analysis/coverage.txt --banks "${BANKS:-00,01,08,0D}" &&
make -C port

#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Run after python apaz/make-review-fixtures.py. Synthetic local data only.
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
for spec in en:1 es:2 fr:3 pt:6 ar:8; do
    code=${spec%:*}
    choice=${spec#*:}
    output="opengl-ui/build/languages/$code"
    mkdir -p "$output/cinema-fixtures"
    cp opengl-ui/build/snapshots/cinema-fixtures/poster-*.png "$output/cinema-fixtures/"
    APAZ_DESIGN_REVIEW=1 APAZ_LANGUAGE_REVIEW=1 TV_LANGUAGE_OVERRIDE=$choice \
        bash apaz/build.sh preview "$output" > "$output/render.log" 2>&1
    echo "Verified native UI in $code"
done

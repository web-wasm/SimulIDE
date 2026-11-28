#!/usr/bin/env bash
# Replace the BckGndData image (PNG or SVG) in a .sim1/.sim2 file.
#
# Usage:
#   ./scripts/replace-bckgnd.sh <path-to.sim1> [input-file]
#
# If input-file is omitted, looks for <simfile-basename>_bckgnd.svg, then
# <simfile-basename>_bckgnd.png next to the .sim file (matching the default
# output of extract-bckgnd.sh).
#
# A backup is written to <simfile>.bak before modification.

set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
    echo "Usage: $0 <path-to.sim1> [input-file]" >&2
    exit 1
fi

SIM_FILE="$1"

if [[ ! -f "$SIM_FILE" ]]; then
    echo "Error: sim file not found: $SIM_FILE" >&2
    exit 1
fi

if [[ $# -eq 2 ]]; then
    IN_IMG="$2"
else
    SIM_DIR=$(dirname -- "$SIM_FILE")
    SIM_BASE=$(basename -- "$SIM_FILE")
    SIM_STEM="${SIM_BASE%.*}"
    IN_IMG=""
    for ext in svg png; do
        cand="${SIM_DIR}/${SIM_STEM}_bckgnd.${ext}"
        if [[ -f "$cand" ]]; then IN_IMG="$cand"; break; fi
    done
    if [[ -z "$IN_IMG" ]]; then
        echo "Error: no ${SIM_STEM}_bckgnd.{svg,png} found next to $SIM_FILE" >&2
        exit 1
    fi
fi

if [[ ! -f "$IN_IMG" ]]; then
    echo "Error: image file not found: $IN_IMG" >&2
    exit 1
fi

# Accept PNG or SVG. PNG magic is authoritative; an SVG is XML text containing
# an <svg root element.
if file "$IN_IMG" | grep -q 'PNG image data'; then
    : # PNG
elif grep -qi '<svg' "$IN_IMG"; then
    : # SVG
else
    echo "Error: $IN_IMG is neither a PNG nor an SVG file" >&2
    exit 2
fi

if ! grep -q 'BckGndData="[0-9a-fA-F]\+"' "$SIM_FILE"; then
    echo "Error: no BckGndData attribute found in $SIM_FILE" >&2
    exit 3
fi

cp -- "$SIM_FILE" "${SIM_FILE}.bak"
echo "Backup written: ${SIM_FILE}.bak"

# Write the hex to a temp file rather than passing it on the command line:
# a large (e.g. SVG) image overflows the argv limit ("Argument list too long").
HEX_TMP=$(mktemp)
trap 'rm -f "$HEX_TMP"' EXIT
xxd -p -- "$IN_IMG" | tr -d '\n' > "$HEX_TMP"

python3 - "$SIM_FILE" "$HEX_TMP" <<'PY'
import re, sys
sim_path, hex_path = sys.argv[1], sys.argv[2]
with open(hex_path, 'r', encoding='utf-8') as f:
    new_hex = f.read().strip()
with open(sim_path, 'r', encoding='utf-8') as f:
    data = f.read()
new_data, n = re.subn(
    r'BckGndData="[0-9a-fA-F]+"',
    lambda m: 'BckGndData="' + new_hex + '"',  # function repl: no backref parsing
    data, count=1)
if n != 1:
    sys.exit("Failed to replace BckGndData (matched {} times)".format(n))
with open(sim_path, 'w', encoding='utf-8') as f:
    f.write(new_data)
PY

echo "Replaced BckGndData in: $SIM_FILE"
echo "  source image: $IN_IMG"

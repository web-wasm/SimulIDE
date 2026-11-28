#!/usr/bin/env bash
# Extract the BckGndData image (PNG or SVG) from a .sim1/.sim2 file.
#
# Usage:
#   ./scripts/extract-bckgnd.sh <path-to.sim1> [output-file]
#
# If output-file is omitted, the image is written next to the .sim file as
# <simfile-basename>_bckgnd.<png|svg>, with the extension chosen automatically
# from the embedded image type.

set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
    echo "Usage: $0 <path-to.sim1> [output-file]" >&2
    exit 1
fi

SIM_FILE="$1"

if [[ ! -f "$SIM_FILE" ]]; then
    echo "Error: sim file not found: $SIM_FILE" >&2
    exit 1
fi

HEX=$(grep -oP 'BckGndData="\K[0-9a-fA-F]+' "$SIM_FILE" | head -n 1 || true)

if [[ -z "$HEX" ]]; then
    echo "Error: no BckGndData hex string found in $SIM_FILE" >&2
    exit 2
fi

TMP=$(mktemp)
trap 'rm -f "$TMP"' EXIT
printf '%s' "$HEX" | xxd -r -p > "$TMP"

# Detect image type from decoded content. PNG magic is authoritative; an SVG is
# XML text containing an <svg root element.
if file "$TMP" | grep -q 'PNG image data'; then
    TYPE="png"
elif grep -qi '<svg' "$TMP"; then
    TYPE="svg"
else
    TYPE=""
fi

if [[ $# -eq 2 ]]; then
    OUT="$2"
else
    SIM_DIR=$(dirname -- "$SIM_FILE")
    SIM_BASE=$(basename -- "$SIM_FILE")
    SIM_STEM="${SIM_BASE%.*}"
    OUT="${SIM_DIR}/${SIM_STEM}_bckgnd.${TYPE:-bin}"
fi

cp -- "$TMP" "$OUT"

if [[ -z "$TYPE" ]]; then
    echo "Warning: extracted data is neither PNG nor SVG. Output: $OUT" >&2
    file "$OUT" >&2
    exit 3
fi

echo "Extracted ($TYPE): $OUT"
file "$OUT"

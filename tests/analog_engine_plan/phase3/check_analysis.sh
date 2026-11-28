#!/usr/bin/env bash
# Run any ngspice analysis against a SimulIDE-generated deck, the same way the
# app does: the deck carries no .control block, so one is spliced in ahead of
# .end. This is the offline twin of test.html's "Run analysis" button.
#
#   ./check_analysis.sh rc_lowpass.cir 'tf v(N3) VAcSource_1'
#   ./check_analysis.sh rc_lowpass.cir 'dc VAcSource_1 0 5 0.5' 'print v(N3)'
#   ./check_analysis.sh rc_lowpass.cir 'alter VAcSource_1 ac = 1' \
#                                      'noise v(N3) VAcSource_1 dec 100 1 1G' 'setplot'
#
# Each argument after the deck is one control-block line, in order — which is
# exactly how the multi-line presets in test.html are shaped.
#
# To capture a deck from the app: start the simulation, then use the SPICE
# netlist section's "Download .cir", or in the browser console
#   JSON.parse(Module.SimulIDEBridge.instance().getSpiceNetlist('')).netlist
set -euo pipefail

deck="${1:?usage: check_analysis.sh <netlist.cir> <command> [more commands...]}"
shift
[ "$#" -gt 0 ] || { echo "give at least one ngspice command" >&2; exit 1; }

command -v ngspice >/dev/null || { echo "ngspice not installed" >&2; exit 1; }

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
run="$tmp/run.cir"

grep -viE '^[[:space:]]*\.end[[:space:]]*$' "$deck" > "$run"
{
    echo ".control"
    for c in "$@"; do echo "$c"; done
    # Always close with an inventory: `setplot` names every plot (this is how you
    # see that noise made TWO, or that linearize made a second tran plot) and
    # `display` lists the current plot's vectors with their lengths. Add your own
    # `print v(...)` argument when you want the numbers — a bare `print all` on a
    # transient run dumps thousands of rows.
    echo "echo --- plots ---"
    echo "setplot"
    echo "echo --- vectors (current plot) ---"
    echo "display"
    echo ".endc"
    echo ".end"
} >> "$run"

echo "--- deck ---------------------------------------------------------------"
cat "$run"
echo "--- ngspice ------------------------------------------------------------"
# Never `| grep -q` a producer here: grep exits on the first match, ngspice dies
# of SIGPIPE, and `set -o pipefail` then reports failure *because* it matched.
ngspice -b "$run" 2>&1 | grep -viE 'compatibility mode|^Note: No "\.plot"'

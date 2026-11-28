#!/usr/bin/env bash
# Run a SimulIDE-generated SPICE deck through native ngspice and print the
# operating point, so a netlist can be cross-checked against what SimulIDE's
# own meters read.
#
#   ./check_netlist.sh mycircuit.cir            # .op, print every node
#   ./check_netlist.sh mycircuit.cir 'v(N3)'    # .op, print selected vectors
#
# To capture a deck: start the simulation in SimulIDE, then in the browser
# console
#   JSON.parse(Module.SimulIDEBridge.instance().getSpiceNetlist('')).netlist
# and save the string to a .cir file.
set -euo pipefail

deck="${1:?usage: check_netlist.sh <netlist.cir> [vectors...]}"
shift || true

command -v ngspice >/dev/null || { echo "ngspice not installed" >&2; exit 1; }

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
run="$tmp/run.cir"

# Splice a .control block in ahead of .end (the deck from the bridge has none).
grep -viE '^[[:space:]]*\.end[[:space:]]*$' "$deck" > "$run"
{
    echo ".control"
    echo "op"
    if [ "$#" -gt 0 ]; then for v in "$@"; do echo "print $v"; done
    else                    echo "print all"
    fi
    echo ".endc"
    echo ".end"
} >> "$run"

echo "=== deck ==================================================="
cat "$deck"
echo "=== ngspice ================================================"
ngspice -b "$run" 2>&1 | sed -n '/^Node\|=\|[Ee]rror\|[Ww]arning/p'

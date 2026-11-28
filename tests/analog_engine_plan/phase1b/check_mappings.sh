#!/usr/bin/env bash
# Phase 1b — do the NEW component mappings actually behave like the parts?
#
# Every deck below is hand-written to match exactly what SpiceNetlister emits, and
# checked against a value derived independently (analytically, or from Engine A's
# own constants). It is meant to be able to FAIL: a mapping that emits legal SPICE
# and the wrong physics passes a build and fails here.
#
# WHY OFFLINE
# -----------
# Two of these mappings contain real arithmetic I invented rather than copied —
# the LED's saturation current, and the regulator's input-current mirror. Getting
# either wrong produces a deck that runs happily and answers wrongly, which is the
# expensive kind of bug: it looks like a physics result. Checking them against
# native ngspice takes seconds and does not need an app build.
#
#   ./check_mappings.sh
set -uo pipefail

command -v ngspice >/dev/null || { echo "ngspice not installed" >&2; exit 1; }

pass=0; fail=0

# run <name> <expected> <tolerance> <vector> <deck...>
check() {
    local name="$1" expect="$2" tol="$3" vec="$4"; shift 4
    local deck; deck="$(mktemp)"
    printf '%s\n' "$@" > "$deck"
    local out; out="$(ngspice -b "$deck" 2>&1)"
    rm -f "$deck"

    # grep -F, not -E: every vector name here contains parentheses, which as a
    # regex match nothing and silently report "ngspice produced no v(out)" while
    # the value is sitting right there in the output.
    local got
    got="$(echo "$out" | grep -F "$vec = " | head -1 | awk '{print $3}')"
    if [ -z "$got" ]; then
        printf '  FAIL  %-34s ngspice produced no %s\n' "$name" "$vec"
        echo "$out" | tail -4 | sed 's/^/          /'
        fail=$((fail+1)); return
    fi
    local ok
    ok="$(awk -v a="$got" -v b="$expect" -v t="$tol" \
          'BEGIN{ d=a-b; if(d<0) d=-d; print (d<=t) ? 1 : 0 }')"
    if [ "$ok" = 1 ]; then
        printf '  ok    %-34s %s = %s  (exp %s +/-%s)\n' "$name" "$vec" "$got" "$expect" "$tol"
        pass=$((pass+1))
    else
        printf '  FAIL  %-34s %s = %s  (exp %s +/-%s)\n' "$name" "$vec" "$got" "$expect" "$tol"
        fail=$((fail+1))
    fi
}

echo
echo "LED — the derived model card"
echo "  SpiceNetlister derives IS so the exponential passes through the LED's own"
echo "  (Threshold, MaxCurrent). If that algebra is wrong the LED lights at the"
echo "  wrong voltage, which is precisely what the mapping exists to get right."

# IS is PINNED and N is derived — see the mapping for why the obvious way round
# (fix N, solve for IS) is wrong. N = Vf / (Vt * ln(Imax/IS)).
IS=1e-25
n_for() { awk -v vf="$1" -v is="$IS" 'BEGIN{ printf "%.6f", vf/(0.025865*log(0.02/is)) }'; }

# Threshold 2.0 V, MaxCurrent 20 mA, Resistance 1 ohm -> N = 1.441208.
# Forced at 20 mA the junction must sit at Threshold, plus I*RS across RS.
check "Vf at MaxCurrent (2.0V/20mA/1R)" 2.020 0.002 "v(a)" \
    "* led at its design point" \
    "I1 0 a DC 0.02" \
    "D1 a 0 LEDMOD" \
    ".model LEDMOD D(IS=$IS N=$(n_for 2.0) RS=1)" \
    ".control" "op" "print v(a)" ".endc" ".end"

# Half the rated current sits N*Vt*ln(2) = 25.8 mV below threshold, less the
# halved RS drop. Checks the SHAPE of the curve, not just the one fitted point.
check "Vf at half MaxCurrent"          1.9842 0.002 "v(a)" \
    "* led at half current" \
    "I1 0 a DC 0.01" \
    "D1 a 0 LEDMOD" \
    ".model LEDMOD D(IS=$IS N=$(n_for 2.0) RS=1)" \
    ".control" "op" "print v(a)" ".endc" ".end"

# THE REGRESSION GUARD. A 3.2 V blue LED must come out at 3.2 V.
#
# The first version of this mapping fixed N=2 and solved for IS, which needs
# 2.7e-29 here — below ngspice's IS floor of 1e-28. ngspice substituted its own
# value silently and the LED conducted 67 mV early. Blue/white/UV parts are
# exactly where that shows, so this case is not optional.
check "Vf tracks Threshold (3.2V blue)" 3.220 0.002 "v(a)" \
    "* blue led" \
    "I1 0 a DC 0.02" \
    "D1 a 0 LEDMOD" \
    ".model LEDMOD D(IS=$IS N=$(n_for 3.2) RS=1)" \
    ".control" "op" "print v(a)" ".endc" ".end"

# And prove the floor is real, so nobody "simplifies" the derivation back later:
# the same LED with the naive IS reads LOW, and this check FAILS if it ever stops
# doing so (i.e. if a future ngspice removes the clamp, revisit the mapping).
IS_NAIVE="$(awk 'BEGIN{ printf "%.6e", 0.02/exp(3.2/(2*0.025865)) }')"
check "naive IS still hits ngspice floor" 3.1528 0.002 "v(a)" \
    "* what the rejected derivation would have produced" \
    "I1 0 a DC 0.02" \
    "D1 a 0 LEDMOD" \
    ".model LEDMOD D(IS=$IS_NAIVE N=2 RS=1)" \
    ".control" "op" "print v(a)" ".endc" ".end"

# Reverse must block. A plain R+V equivalent would happily conduct backwards,
# which is the reason the mapping uses a diode at all.
check "reverse blocks (-5 V)"           0.0 1e-6 "i(vm)" \
    "* reverse biased led" \
    "V1 a 0 DC -5" \
    "VM a m DC 0" \
    "D1 m 0 LEDMOD" \
    ".model LEDMOD D(IS=$IS N=$(n_for 2.0) RS=1)" \
    ".control" "op" "print i(vm)" ".endc" ".end"

echo
echo "Voltage regulator — output AND input loading"
echo "  The F card is the part worth testing: without it the regulator invents its"
echo "  output current and the input rail sees no load, so any source resistance"
echo "  ahead of it reads a drop that is simply wrong."

# 9 V behind 10 ohm -> regulator set to 5 V -> 100 ohm load.
#   Vout = 5.000   Iload = 50 mA   input drop = 50 mA * 10 = 0.5 V -> Vin = 8.5 V
check "regulated output"                5.000 0.005 "v(out)" \
    "* 3-terminal regulator macromodel" \
    "VS s 0 DC 9" \
    "RS s in 10" \
    "VREG reg_o 0 DC 5" \
    "RREG reg_o out 0.01" \
    "FREG in 0 VREG -1" \
    "RL out 0 100" \
    ".control" "op" "print v(out)" ".endc" ".end"

check "input rail IS loaded"            8.500 0.010 "v(in)" \
    "* same deck, looking at the input side" \
    "VS s 0 DC 9" \
    "RS s in 10" \
    "VREG reg_o 0 DC 5" \
    "RREG reg_o out 0.01" \
    "FREG in 0 VREG -1" \
    "RL out 0 100" \
    ".control" "op" "print v(in)" ".endc" ".end"

echo
echo "Switch / relay contacts"
echo "  Trivial as physics; the point of the check is that the OPEN throw is"
echo "  emitted as a large resistor rather than omitted, so the branch hanging"
echo "  off it still has a DC path and ngspice does not reject the circuit."

# SPDT: common fed from 10 V, throw A closed (1 mohm), throw B open (1e12).
check "closed throw passes"            10.000 0.001 "v(ta)" \
    "* spdt, closed side" \
    "V1 c 0 DC 10" \
    "RSW00 c ta 1e-3" \
    "RSW01 c tb 1e12" \
    "RA ta 0 1e6" \
    "RB tb 0 1e6" \
    ".control" "op" "print v(ta)" ".endc" ".end"

check "open throw isolates"             0.0000 0.001 "v(tb)" \
    "* spdt, open side" \
    "V1 c 0 DC 10" \
    "RSW00 c ta 1e-3" \
    "RSW01 c tb 1e12" \
    "RA ta 0 1e6" \
    "RB tb 0 1e6" \
    ".control" "op" "print v(tb)" ".endc" ".end"

echo
echo "Thyristor (blocking)"
# SCR blocking across a 10 V supply and a 1k load: essentially no current.
check "SCR blocks (10e5 off-state)"     9.990 0.005 "v(a)" \
    "* scr blocking" \
    "V1 s 0 DC 10" \
    "RL s a 1k" \
    "RSCR a 0 10e5" \
    ".control" "op" "print v(a)" ".endc" ".end"

echo
echo "  $pass passed, $fail failed"
[ "$fail" -eq 0 ]

#!/usr/bin/env bash
# Part-library conformance: does each shipped SPICE card actually behave like the
# real component?
#
# For every part in resources/data/diodes.model that carries a `spice` attribute
# and has datasheet expectations listed below, this drives a current through it
# with ngspice and compares the forward voltage against the datasheet.
#
# WHY THIS EXISTS
# ---------------
# Phase 4 lets a component carry a manufacturer's model. That is only worth
# anything if the card we ship is RIGHT. "It ran without an error" is not
# evidence — a wrong IS still simulates happily, just at the wrong voltage. This
# turns "are our parts correct?" from an opinion into a pass/fail number.
#
# It is meant to be able to FAIL. A card that drifts from its datasheet should
# break this, loudly.
#
#   ./check_parts.sh            # check every part with expectations
#   ./check_parts.sh 1N4148     # just one
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MODELS="$HERE/../../resources/data/diodes.model"
FILTER="${1:-}"

command -v ngspice >/dev/null || { echo "ngspice not installed" >&2; exit 1; }
[ -f "$MODELS" ] || { echo "not found: $MODELS" >&2; exit 1; }

# part-name-fragment | test current (A) | expected Vf (V) | tolerance (V) | source
#
# Tolerances are per-part and deliberately not tight: a SPICE card reproduces a
# typical device, while a datasheet quotes a maximum over a production spread.
# The point is to catch a WRONG card (off by 100 mV+ or a decade of current),
# not to certify 1 mV accuracy.
EXPECT="
1N4148|0.001|0.62|0.10|1N4148 datasheet: Vf typ 0.62 V @ 1 mA
1N4148|0.010|0.72|0.10|1N4148 datasheet: Vf typ 0.72 V @ 10 mA
1N4148|0.100|0.95|0.15|1N4148 datasheet: Vf ~1.0 V max @ 100 mA
1N4007|1.000|0.93|0.20|1N4007 datasheet: Vf ~1.1 V max @ 1 A
1N5711|0.001|0.41|0.15|1N5711 Schottky: low Vf by construction
"

pass=0; fail=0; skip=0

while IFS='|' read -r frag cur vexp tol note; do
    [ -z "${frag// }" ] && continue

    if [ -n "$FILTER" ] && [[ "$frag" != *"$FILTER"* ]]; then continue; fi

    # Pull this part's spice body straight out of the shipped data file, so the
    # test checks what the APP will load — not a copy that can drift from it.
    # Flatten first: an <item ...> spans several lines in the data file, and a
    # line-oriented grep silently finds nothing (which looks like "no card").
    body="$(tr '\n' ' ' < "$MODELS" \
            | grep -o '<item[^>]*>' \
            | grep -- "$frag" \
            | grep -o 'spice="[^"]*"' \
            | head -1 | sed 's/^spice="//; s/"$//')"
    if [ -z "$body" ]; then
        printf '  SKIP  %-8s no spice= card in the data file\n' "$frag"
        # Every part listed above is one we intend to ship a card for, so a
        # missing card is a real problem, not a neutral "not applicable".
        skip=$((skip+1)); continue
    fi

    deck="$(mktemp)"
    {   echo "* conformance $frag"
        echo "I1 0 a DC $cur"          # force the test current INTO the anode
        echo "D1 a 0 PART"
        echo ".model PART $body"
        echo ".control"
        echo "op"
        echo "print v(a)"
        echo ".endc"
        echo ".end"
    } > "$deck"

    out="$(ngspice -b "$deck" 2>&1)"
    rm -f "$deck"

    vf="$(echo "$out" | grep -oE '^v\(a\) = [0-9.e+-]+' | head -1 | awk '{print $3}')"
    if [ -z "$vf" ]; then
        printf '  FAIL  %-8s ngspice produced no result\n' "$frag"
        echo "$out" | tail -3 | sed 's/^/          /'
        fail=$((fail+1)); continue
    fi

    ok="$(awk -v a="$vf" -v b="$vexp" -v t="$tol" \
          'BEGIN{ d=a-b; if(d<0) d=-d; print (d<=t) ? "1" : "0" }')"
    delta="$(awk -v a="$vf" -v b="$vexp" 'BEGIN{ printf "%+.0f", (a-b)*1000 }')"

    if [ "$ok" = "1" ]; then
        printf '  ok    %-8s %6.3f A -> Vf %s V  (exp %s +/-%s, %s mV)\n' \
               "$frag" "$cur" "$vf" "$vexp" "$tol" "$delta"
        pass=$((pass+1))
    else
        printf '  FAIL  %-8s %6.3f A -> Vf %s V  (exp %s +/-%s, %s mV)\n' \
               "$frag" "$cur" "$vf" "$vexp" "$tol" "$delta"
        printf '        %s\n' "$note"
        fail=$((fail+1))
    fi
done <<< "$EXPECT"

# ---------------------------------------------------------------------------
# Second check: the card is the SOURCE OF TRUTH (eDiode derives satCurr_nA /
# emCoef / resist / brkDown from it), so the plain attributes beside it are only
# a fallback. If the two disagree, the fallback is stale and anyone reading the
# data file is being misled about what the part actually does.
echo
echo "  card vs fallback attributes:"
if python3 - "$MODELS" <<'PYEOF'
import re, sys
def spiceNum(t):
    t=t.strip()
    if not t: return 0.0
    i=0
    while i<len(t) and (t[i].isdigit() or t[i] in '.+-' or
          (t[i] in 'eE' and i>0 and i+1<len(t) and (t[i+1].isdigit() or t[i+1] in '+-'))): i+=1
    v=float(t[:i] or 0); suf=t[i:].upper()
    for pre,mul in (("MEG",1e6),("T",1e12),("G",1e9),("K",1e3),("M",1e-3),
                    ("U",1e-6),("N",1e-9),("P",1e-12),("F",1e-15)):
        if suf.startswith(pre): return v*mul
    return v
def param(body,key):
    m=re.search(r'\b'+key+r'\s*=\s*([^\s,()]+)', body, re.I)
    return spiceNum(m.group(1)) if m else 0.0
flat=re.sub(r'\s+',' ',open(sys.argv[1]).read())
bad=0
for item in re.findall(r'<item[^>]*>', flat):
    def g(k):
        m=re.search(k+r'="([^"]*)"',item); return m.group(1) if m else None
    sp=g('spice')
    if not sp: continue
    for attr,key,scale in (('satCurr_nA','IS',1e9),('emCoef','N',1),
                           ('resist','RS',1),('brkDown','BV',1)):
        card=param(sp,key)*scale; plain=float(g(attr) or 0)
        if abs(card-plain) > max(1e-9, abs(plain)*0.02):
            print("    MISMATCH %s %s: card=%g attr=%g" % (g('name'),attr,card,plain)); bad+=1
print("    all parts consistent" if not bad else "    %d mismatch(es)" % bad)
sys.exit(1 if bad else 0)
PYEOF
then :; else fail=$((fail+1)); fi

echo
echo "  $pass passed, $fail failed, $skip skipped"
# A skip is a failure of intent: each EXPECT row names a part we mean to ship a
# card for. Exiting 0 on "all skipped" would make an empty data file look green.
[ "$fail" -eq 0 ] && [ "$skip" -eq 0 ]

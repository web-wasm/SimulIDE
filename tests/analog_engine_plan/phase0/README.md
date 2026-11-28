# Phase 0a test circuits — solver correctness

Changes under test (all in `src/simulator/`):

| # | Change | Files |
|---|---|---|
| M1 | Crout LU gains **partial pivoting** (`PA = LU`); the matrix is copied out of the pointer matrix before factoring so rows can be swapped | `circmatrix.cpp/h` |
| M2 | Singular groups are **detected and reported** instead of silently solving to 0 V; `solveMatrix()`'s return value is no longer discarded | `circmatrix.cpp`, `simulator.cpp` |

`m_groupOk[]` was added so a group that failed to factor is not re-solved through
a stale L/U when only its current vector changes later.

Open each file with **File ▸ Open Circuit**, press **Start**, compare against the
expected values. **Keep the browser console open** — both the singular-group
diagnostic and any circuit-load error print there.

---

## 1. `phase0a_1_divider.sim2` — regression baseline

5 V battery, 1 kΩ over 3 kΩ divider, both ends grounded, voltmeter on the tap.

**Expected: 3.750 V** (`5 × 3000 / 4000.001`, including the battery's 1 mΩ).

This is the case that must **not** move. A ground-referenced passive network has a
symmetric positive-definite matrix, and unpivoted Crout is provably stable on SPD —
so pivoting changes nothing here. Offline the two factorizations agree to the last
bit (residual 5.55e-16 either way). If this reads anything but 3.750 V, Phase 0a
has regressed and nothing else matters.

## 2. `phase0a_2_floating.sim2` — singular detection (M2)

The same divider, plus an **isolated 9 V battery + 470 Ω loop with no ground**.
That island is a 2-node group whose rows sum to zero, i.e. genuinely singular.

- **Before:** no indication at all. Both island nodes read 0 V; the discarded
  `luSolve` return value meant nothing ever surfaced.
- **After:**
  - console: `CircMatrix: SINGULAR node group N of 2 nodes (no DC path to reference?): ...`
  - status bar flashes **"Probably Circuit Error"** for ~0.5 s.

The divider must still read **3.750 V** — one bad group must not disturb the others.

> The status-bar message is deliberately brief (`m_warning = -10` counts back up
> over ten frames), so the console line is the reliable check.

## 3. `phase0a_3_transformer.sim2` — indefinite-matrix stress (M1)

10 V RMS / 50 Hz source, 1:1 transformer (`BaseInd=1 H`, `k=0.99`), 1 kΩ load,
voltmeter on the secondary.

This is what pivoting exists for: `eCoil::addIductor()` stamps **negative**
admittances for the mutual inductance
([e-coil.cpp:80](../../src/simulator/elements/passive/e-coil.cpp#L80)), so the
matrix is neither symmetric nor definite and unpivoted Crout has no stability
guarantee.

**What to check:** the secondary tracks the primary as a clean sinusoid — no
NaN/inf, no sudden jumps, no singular-group message. Please record the reading
**both before and after** the change. I can't tell from static analysis whether
this topology actually hits a bad pivot in the natural ordering, so the
before/after comparison *is* the measurement.

> Rebuilt to the same shape as the known-good circuit 1: **one Node**, with extra
> Ground symbols standing in for junctions (two Grounds are the same net by
> definition). That leaves the Transformer's own pins as the only untested
> variable. Their names (`-P00Pin`/`-P01Pin`/`-S00Pin`/`-S01Pin`) and 24 px
> spacing come from `Transformer::create()` with `Primary="1" Secondary="1"`
> (`m_lenght=3`, `coilSize=3`).

## 3b. `phase0a_3b_acsource_only.sim2` — diagnostic, 10 seconds

No solver content. AcSource + Resistor + two Grounds, **no Transformer, no Node**.
Open it only if circuit 3 still loads unwired; it splits the remaining cases:

| 3b | 3 | conclusion |
|---|---|---|
| wired | unwired | the Transformer's pin ids/offsets are wrong |
| unwired | unwired | the AcSource is the problem |
| wired | wired | it was the old three-Node layout |

---

# Phase 0b — Newton-Raphson convergence tolerance

| # | Change | Files |
|---|---|---|
| D1 | Device convergence tests become **relative** (`\|Δ\| < rel_tol·max(\|new\|,\|old\|) + floor`) instead of fixed-absolute | `e-element.h`, `e-diode.cpp`, `e-bjt.cpp`, `e-mosfet.cpp`, `e-jfet.cpp` |

The old tests did not scale with the operating point:

| device | old test | problem |
|---|---|---|
| diode | `\|ΔV\| < 10 mV` | at `N·Vt = 51.7 mV`, a ±10 mV window is −17.6% / +21.3% in current |
| BJT | `\|ΔVbc\|, \|ΔVbe\| < 10 mV` | at `Vt = 25.9 mV` that is `exp(0.01/0.0259)` = **47%** junction-current error |
| MOSFET | `\|ΔI\| < 5 µA` | far too loose for signal-level, needlessly tight for power |
| **JFET** | `\|ΔI\| < 1 A` | **converges on the first iteration, always** |

Tolerances live in one place — [e-element.h](../../src/simulator/e-element.h) —
as `rel_tol` / `volt_tol` / `curr_tol`. `rel_tol` and `volt_tol` match ngspice's
RELTOL/VNTOL. `curr_tol` is 1e-6 rather than ngspice's 1e-12 ABSTOL on purpose:
these models have no charge storage and only crude limiting, so a picoamp floor
buys iterations, not accuracy. **These are tuning knobs — change them here.**

The OpAmp is deliberately left alone: its 5 µV test is already tighter than any
SPICE default, and it is a fixed-point iteration on a high-gain loop rather than
a device linearization, so relative tolerances would loosen it ~1000× and hurt
closed-loop convergence.

## 4. `phase0b_4_diode.sim2`

5 V → 100 Ω → diode → ground, ammeter in the loop, voltmeter across the diode.

Solving the "Diode Default" model card (IS = 171.435 nA, N = 2, Vt = 25.865 mV,
RS = 0.05 Ω) against the loop exactly:

| quantity | exact value |
|---|---|
| junction Vd | 0.643779 V |
| loop current | **+43.540 mA** ← ammeter |
| node voltage | **0.646 V** ← voltmeter |

> The ammeter feed is routed over the top into its **lPin**. `Meter`'s lPin is the
> red `+` terminal and reads positive for current flowing lPin → rPin; this chain
> runs right-to-left (a Battery's `+` is its lPin, so the supply sits at the right
> end), so wiring it straight through fed rPin and read −43.5 mA.
> `Meter::setSwitchPins()` would be the tidy fix but is not registered as a saved
> property, so it cannot be set from a circuit file.

**What to check:** the ammeter should sit at ~43.5 mA. Record the reading before
and after — the pre-change tolerance permitted anywhere in **35.9–52.8 mA**, so if
the old build reads noticeably off 43.5 and the new one lands on it, that is the
fix working. If both already read ~43.5, the tolerance simply wasn't binding on
this circuit; that is a valid (null) result, not a failure.

**Also watch sim load.** Tighter tolerances mean more NR iterations per solve.
This circuit is trivial, so check a diode/transistor-heavy project you already
have and confirm the load is acceptable. If it regresses badly, relax `rel_tol`
to 1e-2 in `e-element.h` — still better than a flat 10 mV because it scales.

---

## If wires are missing

The loader prints the exact cause — see
[circuit.cpp:302](../../src/gui/circuitwidget/circuit.cpp#L302):

```
ERROR!!  Circuit::loadStrDoc:  null startpin in Connector <uid> <pinid>
ERROR!!  Circuit::loadStrDoc:  null endpin   in Connector <uid> <pinid>
```

Paste that line and it identifies the wrong pin id immediately. Note a pin accepts
**one** connector only — a second one referencing the same pin is silently dropped
([circuit.cpp:282](../../src/gui/circuitwidget/circuit.cpp#L282)), which is why
three-way joins go through a `Node`.

## Also worth eyeballing

Load an existing MCU/logic project you already trust and confirm:

1. Same behaviour as before.
2. **Sim load / FPS in the info bar is unchanged.** Pivoting adds an O(n²)
   max-search plus an O(n²) copy on top of an O(n³) factorization, so it should be
   noise — but this codebase is performance-tuned, so confirm on a large circuit
   rather than assuming.

## Regenerating

`gen_sim.py` emits the exact item/attribute shape SimulIDE's own save produces.
Circuit 1 is a verbatim GUI-authored circuit used as the known-good reference;
2 extends it; 3 is computed from the pin offsets in the source. The generator
refuses to emit a zero-length connector or two connectors on one pin.

# ComponentProbe test circuits — runtime voltages and currents

Verification for `planning/COMPONENT_PROBE_PLAN.md` §5. Nothing here has been run:
the fixtures are generated and the harness parses, but the feature has not been
built yet.

Under test:

| Phase | Change | Files |
|---|---|---|
| 1 | `updateCurrentsNow()` — recompute pin currents synchronously, ungated | `simulator/simulator.{h,cpp}` |
| 2 | terminal-aware measurements + KCL fallback for untrusted pins | `components/componentprobe.{h,cpp}`, `simulator/e-pin.h`, `gui/circuitwidget/iopin.h` |
| 3 | `readComponent` / `readAllComponents` / `readPin` | `wasm/jsbridge.{h,cpp}` |
| 4 | right-click ▸ **Measurements** tooltip | `components/component.{h,cpp}` |

---

## Running

The assertions live in **`test.html`** (repo root), under **Component probe
(live V / I per part)** — that is the only implementation of them, so there is
nothing to paste into a console and no second copy to drift.

```
python3 gen_probe_sims.py          # regenerate the .sim2 files (already committed)
```

Then, per fixture:

1. Serve the deploy dir and open `test.html`; wait for **bridge: ready**.
2. **File ▸ Open Circuit** in the embedded SimulIDE, pick the `.sim2`.
3. Press **Start**.
4. **Run probe self-checks**.

The checks select themselves from what is on the schematic, so the same button
covers every fixture. Everything is read-only: a failed run leaves the
circuit exactly as it was.

**Also run once, on any fixture — "Check Phase 1 inert"** (plan §5.1). It reads
every node voltage, forces `updateCurrentsNow()` via `readAllComponents()`, and
reads them again. **Not one may move.** `animateCurrents()` writes only
`Pin::m_current` / `Pin::m_hasCurrent`, so a moved voltage means Phase 1 is
touching the solver and everything else in this plan is void.

The other half of Phase 1 — that the readings do **not** depend on current
animation — is fixture 5, not a UI step. See §5 below.

The rest of the section drives the API by hand: **Refresh** calls
`readAllComponents()` into a table (click any row for `readComponent()` detail),
the text field calls `readPin()`, and **Poll** re-reads on the interval from
**Readings** above.

Also worth doing by hand once per fixture: right-click a part ▸ **Measurements**
and confirm the tooltip shows the same numbers the bridge returns. Both come from
`ComponentProbe::probe()`, so they cannot disagree — which makes a disagreement a
real finding.

> ### ⚠ `CircId` must be `Type-<integer>` — or every wire is silently dropped
>
> The first cut of `probe_3_bjt` and `probe_4_opamp` used readable ids
> (`Resistor-Rf`, `Node-in`). They load with **no connectors at all**: parts appear,
> correctly positioned, entirely unwired, and nothing warns.
>
> On load a circuit's components can be renumbered, and a connector's pin
> reference is remapped by `Circuit::replaceId()` (`circuit.cpp:160`), which scans
> the id for the **first segment that parses as an integer**:
>
> | pin reference | remapped to | outcome |
> |---|---|---|
> | `Resistor-3-lPin` | `Resistor-6-lPin` | wire survives |
> | `Resistor-Rf-lPin` | *unchanged* | points at a component that no longer exists → **dropped** |
> | `Node-in-0` | `Node-in-?` | worse: the pin **index** `0` is mistaken for the sequence number |
>
> `gen_probe_sims.py` now asserts the format, so this cannot ship again. It also
> gives every part a **label** (`Rf`, `U1`, `Q1`) distinct from its id — a label
> survives renumbering, because the loader only rewrites one when
> `idLabel() == uid` (`circuit.cpp:396`). The harness matches on label, or on
> type + value for the reused fixtures whose labels are their ids.

> **Load the fixture, not a circuit that looks like it.** The checks select
> themselves from what is on the schematic — part **labels** (`Rf`, `Q1`, `U1`) and
> **type + value** (the 1 kΩ vs the 3 kΩ resistor). A hand-built circuit of the same
> shape therefore runs only the universal checks and silently skips every
> fixture-specific assertion. If a run reports far fewer checks than you expected,
> that is why. The universal checks — per-part KCL, terminal balance, every current
> tagged — do run on any circuit and are worth pointing at one of your own.

---

## 1. `probe_1_divider.sim2` — the arithmetic baseline

Reused **verbatim** from `tests/analog_engine_plan/phase0/phase0a_1_divider.sim2` (GUI-authored,
known-good). 5 V battery, 1 kΩ over 3 kΩ, both ends grounded.

Total loop resistance is 4000.001 Ω — the battery's own 1 mΩ is in series — so
`I = 5 / 4000.001 = 1.2500 mA` and:

| Part | `V` | `I` | `P` |
|---|---|---|---|
| `Resistor-3` (1 kΩ) | 1.2500 V | 1.2500 mA | 1.5625 mW |
| `Resistor-5` (3 kΩ) | 3.7500 V | 1.2500 mA | 4.6875 mW |

Every quantity is computable by hand, which is the point: if this fixture is
wrong, nothing below is worth reading. The voltmeter already on the schematic must
read **3.750 V** (the `tests/analog_engine_plan/phase0` §1 regression value) and the probe's `V`
across the 3 kΩ must agree with it.

The two currents must be **bit-identical**, not merely close — it is one series
loop, and the harness asserts that separately from the tolerance checks.

---

## 2. `probe_2_diode.sim2` — a non-linear part

Reused **verbatim** from `tests/analog_engine_plan/phase0/phase0b_4_diode.sim2`. 5 V → 100 Ω → diode
→ ground, ammeter in the loop, voltmeter across the diode.

The operating point was solved offline for the "Diode Default" card
(IS = 171.435 nA, N = 2, Vt = 25.865 mV, RS = 0.05 Ω), `tests/analog_engine_plan/phase0/README.md` §4:

- junction `Vd = 0.643779 V`
- `I = 43.540 mA`
- node (junction + RS) `= 0.645956 V`

`Vf` is measured across the **whole part**, junction and series resistance
together, so it should read the node value **0.645956 V**, not 0.643779 V.

**What this fixture actually tests.** `eDiode` is stamped as a linearised
conductance *plus* a companion current source. A probe that reported `G·V` would
be wrong by whatever the companion source carries. `eNode::updateCurrents()` sums
both, so `If` must come out at the true **43.540 mA**. The on-canvas ammeter is an
independent reading of the same current and must agree.

---

## 3. `probe_3_bjt.sim2` — three terminals, and the terminal map

New circuit. 5 V rail → `Rb` 470 kΩ into the base, and → `Rc` 1 kΩ into the
collector; emitter grounded. NPN, `Gain = 100`.

`Rb` is deliberately large. At 47 kΩ the part would sit in **saturation**, where
`beta_eff` is meaningless and `region` cannot tell a correct terminal map from a
scrambled one. At 470 kΩ it is comfortably in forward-active.

**Exact — these hold whatever the model does, and a wrong terminal map breaks them:**

- `Ic + Ib + Ie == 0` (all three are into-terminal currents)
- `Vce == Vbe − Vbc`

**Operating point (approximate — `Vbe` comes out of the exponential):**

| | expected |
|---|---|
| `Vbe` | 0.60 – 0.75 V |
| `Ib` | ≈ (5 − Vbe)/470 kΩ ≈ 9.1 µA |
| `Ic` | ≈ 0.91 mA |
| `Ie` | ≈ −0.92 mA (negative: it flows *out* of the emitter) |
| `Vce` | ≈ 4.1 V |
| `beta_eff` | ≈ 100 |
| `region` | `"active"` |

`Ic` is cross-checked against `Rc`'s own current, which is measured
through a completely different code path (a plain two-terminal admittance branch).
They must agree.

> **If `region` reads `"saturation"` or `"cutoff"` here, suspect the terminal map
> before the model.** Swapping collector and emitter in the map is exactly the
> mistake that produces it, and every voltage would still look plausible.

---

## 4. `probe_4_opamp.sim2` — the KCL fallback ⚠ the important one

New circuit. Non-inverting amplifier, gain 1 + Rf/R1 = 2: 1 V battery into the
`+` input, `R1` 10 kΩ from the `−` input to ground, `Rf` 10 kΩ from the `−` input
to the output, `RL` 1 kΩ from the output to ground. `Power_Pins = false`, so the
rails are the defaults 0 V / +5 V and a 2 V output never clips.

Both interesting nets are **3-way junctions with exactly one IoPin leg**:

```
  inverting-input node : R1  + Rf + opAmp -inputInv   (IoPin, input mode)
  output node          : Rf  + RL + opAmp -output     (IoPin, source mode)
```

Neither IoPin current may be reported from `IoPin::getCurrent()` — that is F6 in
`CURRENT_ANIMATION_PLAN.md` — so both must arrive through the KCL fallback,
tagged `"source":"kcl"`.

**Expected:**

| | expected |
|---|---|
| `Vp` | 1.000 V |
| `Vout` | 1.996 V (2 V softened by the finite open-loop gain of 1000) |
| `Vn` | ≈ Vout/2 ≈ 0.998 V |
| `Iout` | ≈ **−2.1 mA** — magnitude `Vout/1k + (Vout−Vn)/10k` |
| output pin `source` | `"kcl"` |

`Iout` is negative because the convention is *into the terminal* and the op-amp is
sourcing.

### Why this fixture exists

`Iout` is verified against the two loads, whose currents are derived from
**voltages** — a completely independent path through the solver. That is what
makes it a real check rather than a restatement of the equation the fallback
solved.

And it is the **only** fixture that can catch the junction-exclusion bug
(`COMPONENT_PROBE_PLAN.md` §3, Phase 2c). If `Node` pins were included in the KCL
sum, every branch on the net would appear twice with opposite signs, the node
balance would be identically zero, and `Iout` would come back **≈ 0 A** instead of
≈ 2.1 mA — silently, with no error. The per-part KCL check in §5.2 is trivially
satisfied in that state and would not notice. The harness asserts `|Iout| > 0.1 mA` explicitly for this reason.

### One thing to record, not assert

The inverting input is an **input-mode IoPin**, and `setPinMode()` never assigns
`m_admit` in that branch — which is precisely why F6 was reverted rather than
landed. the harness prints the derived `In` as a **note**, not an assertion.

**Please copy that number into `CURRENT_ANIMATION_PLAN.md` F6.** It is the first
direct evidence of what an input-mode IoPin actually stamps, measured rather than
inferred, and it is what F6 says has to exist before that finding can be
reattempted.

---

## 5. `probe_5_anicurr_off.sim2` — the ungating ⚠ the other important one

`probe_1_divider.sim2` with **one byte changed**: `anicurr="1"` → `anicurr="0"` in
the circuit header. Everything else — every component, every wire, every value —
is byte-identical, so any difference in the readings is attributable to that flag
and to nothing else.

**Expected: readings identical to fixture 1.** Same voltages, same 1.2500 mA, same
power. What *should* differ is the canvas: no flow dots on the wires. That is the
correct outcome, not a bug — currents are data, decoration is decoration.

Before Phase 1, every current on this circuit read **0**, because
`Simulator::timerEvent` gates the whole compute on `Circuit::animateCurr()`
(`simulator.cpp:712`). This fixture is the only thing that demonstrates the gate is
gone.

### There is no UI toggle for this — do not look for one

`Circuit::m_animateCurr` is initialised `true` (`circuit.cpp:96`) and afterwards
written **only** by the circuit loader, from this header attribute
(`circuit.cpp:445`). The App Settings dialog that used to carry the *animate
current* checkbox (`appdialog.cpp:162630`) hangs off `settAppAct`, which sits
inside `#ifndef HIDE_SOME_ACTIONS` (`circuitwidget.cpp:298`) — and
`SimulIDE.pri:19` defines `HIDE_SOME_ACTIONS` unconditionally. **That toolbar
button is not compiled into this build.** The `.sim2` header is the entire
interface, which is why this is a committed fixture rather than a manual step.

The harness reads the flag out of `getCircuit()` and asserts accordingly, so
loading this file is all you have to do.

---

## Not covered

- **Subcircuit package pins.** They are `Tunnel` pins (`SubCircuit::addPin` returns
  `tunnel->getPin()`), which stamp nothing, so they report `known:false`. The
  subcircuit's internal pins sit on the *same* eNode — tunnels merge nodes — so
  the net's KCL is still complete and every other part on it reads correctly. See
  `COMPONENT_PROBE_PLAN.md` §6 for the fix direction.
- **MCU pins.** Same IoPin story as the op-amp, recoverable by KCL on a node where
  every other leg is known. No fixture yet; add one when an MCU exercise needs it.
- **Transformer / coupled inductors.** `eCoil` uses `addSingAdm` on internal ePins
  with no `m_circuitPin`, which `updateCurrents()` deliberately does not walk.
  Generic pins only, no measurements.
- **AC / transient readings at a `runFor` boundary.** The plan's §5.3 RC fixture is
  not written; every circuit here is a DC operating point, deliberately, so a
  failure is never a timing question.

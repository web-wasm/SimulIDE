# `phase2_5_rc_lowpass.sim2` — AC sweep test

The first circuit that exercises the **frequency domain**, which Engine A cannot do
at all. Everything before this was DC.

```
  AcSource-1 (+) ── Resistor-3 (1 kΩ) ──┬── Node-9 ──── Voltimeter-7 ──── Ground-8
   10 V rms, 50 Hz                      │
  AcSource-1 (−) ── Ground-2         Capacitor-5 (1 µF)
                                        │
                                     Ground-6
```

Built on the exact coordinates of `phase0a_1_divider.sim2` (your GUI-authored
divider, known to load), with the lower resistor swapped for a capacitor — hand-made
files containing an `AcSource` have failed to load their connectors before, so this
reuses proven geometry rather than inventing new. **If the wires are missing again,
that is the known AcSource issue, not this circuit** — draw the 7 connectors by hand
and save over the file.

## Run it

1. Open the circuit, press **▶ Start** (required — the net graph comes from
   `Simulator::createNodes()`).
2. **SPICE analysis** → preset **AC sweep**, or type `ac dec 10 10 100k`.
3. Leave the vector box blank to get everything, or enter the node vector to isolate
   the output.

The results table renders complex vectors as **dB and phase**, which is what an AC
sweep is read as.

## Expected — verified against native ngspice

`fc = 1/(2πRC) = 159.155 Hz`

| f (Hz) | Vout (rms) | dB | phase |
|---:|---:|---:|---:|
| 10 | 9.9803 | −0.017 | −3.60° |
| 100 | 8.4671 | −1.445 | −32.14° |
| **159.155** | **7.0707** | **−3.011** | **−45.00°** |
| 1 000 | 1.5716 | −16.073 | −80.96° |
| 10 000 | 0.1591 | −35.966 | −89.09° |
| 100 000 | 0.0159 | −55.964 | −89.91° |

The two signatures to look for: **−3 dB / −45° exactly at 159 Hz**, and a clean
**−20 dB/decade** slope above it (−16.07 → −35.97 → −55.96 dB is −20.0 per decade).

### Reading the harness output

dB values are **absolute** (re. 1 V), not relative to the source. The passband
therefore reads **23.010 dB** = 20·log₁₀(14.1421) — which is itself the check that
the rms→peak ×√2 conversion happened. Subtract 23.010 to get the response in the
table above.

The results panel prints a per-vector summary line with the peak and the **−3 dB
crossing**; that is the number to read for a filter. Expect it slightly high — with
`ac dec 100` the points are 2.3 % apart and the first sample at or past the
threshold is reported, so 159.155 Hz shows up as ≈162 Hz. Use a finer sweep
(`ac dec 1000 100 300`) to pin it down.

Useful vectors here are the output node and `frequency`; `vacsource_1#branch` and
`vacsource_1_int` are the source's own branch current and internal node. Put the
output node's name in the **vectors** box to drop the rest.

## What this actually tests

Everything before it was DC, so this is the first exercise of:

- the **capacitor** mapping (`C n1 n2 value`, and its deliberate exclusion from the
  DC-path union-find — a capacitor is an open circuit at DC);
- **AC stimulus tagging** on `AcSource` — `DC 0 AC <peak> SIN(...)`, including the
  RMS→peak ×√2 conversion. `Voltage="10 V"` is rms, so the deck must carry
  `AC 14.14213562`; if the dB figures are off by 3.01 dB, that conversion is wrong;
- **complex vector extraction** through `ngGet_Vec_Info` (`v_compdata`), the path
  that every future Bode plot depends on.

## Cross-check

The voltmeter still reads the live Engine A value (a 50 Hz sine), and that is
independent of the SPICE result — the AC sweep is a separate small-signal analysis.
They are not expected to agree numerically; at 50 Hz the sweep says −0.4 dB while the
meter shows an instantaneous time-domain sample.

To verify the deck outside the app: **Download .cir**, then

```bash
cd tests/analog_engine_plan/phase1 && ./check_netlist.sh ~/Downloads/circuit.cir
```

Note the netlist box shows the deck actually used, so it is worth a glance to confirm
`AC 14.14213562` appears on the `VAcSource_1` line.

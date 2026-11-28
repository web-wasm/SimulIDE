# tests/

**One folder per plan, named after the plan file it verifies.**

| Folder | Plan | Covers |
|---|---|---|
| `analog_engine_plan/` | `planning/ANALOG_ENGINE_PLAN.md` | solver correctness, the SPICE netlister, ngspice analyses, co-simulation, the shipped part library |
| `component_probe_plan/` | `planning/COMPONENT_PROBE_PLAN.md` | runtime per-component voltages and currents |

`analog_engine_plan/` keeps its `phaseN/` subfolders — they map to the phase
numbering inside that plan document, and its README files and session log refer to
them by number.

`planning/CURRENT_ANIMATION_PLAN.md` has no folder here: its Phase 4 (regression
fixtures) is still open. When it gets one, name it `current_animation_plan/`.

## Adding a folder for a new plan

1. Name it after the plan file, lowercased, `.md` dropped.
2. Put a `README.md` in it stating what is under test, the **expected values and
   where they come from**, and how to run it.
3. Say plainly whether anything has actually been run. A fixture that has only been
   generated is not a passing test, and the README is where that gets recorded.

## Running

Most of these drive the WASM build through the bridge test harness, `test.html` at
the repo root — serve the deploy dir, open it, and use the section named for the
feature. The rest are shell scripts that shell out to a native `ngspice` for an
independent second opinion; each folder's README says which.

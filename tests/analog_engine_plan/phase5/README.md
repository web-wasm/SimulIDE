# Phase 5 — co-simulated transient: the mechanism probe

`cosim_probe.c` answers the three questions the whole co-simulation design rests
on, by driving **our own `libngspice.a`** directly. It exists because getting any
of them wrong invalidates every line of app code written afterwards — and two of
the three turned out to contradict what the documentation implies.

## Run it

```bash
NG=../../../../utils/ngspice/emcc/build
emcc -O0 -pthread -I"$NG" cosim_probe.c "$NG/libngspice.a" \
     -sINITIAL_MEMORY=512MB -sSTACK_SIZE=8MB -sDEFAULT_PTHREAD_STACK_SIZE=4MB \
     -sPTHREAD_POOL_SIZE=4 -sALLOW_MEMORY_GROWTH=0 -o cosim.js

node cosim.js "V1 1 0 external"
```

Expected:

```
GetVSRCData calls : 511   (source name seen: "v1")
GetSyncData calls : 506   redostep fired: 2
delta range       : 1.5e-19 .. 2e-05
clamps applied at t<1ms: 2
last time seen    : 0.002
```

A `Stack overflow! Stack cookie...` abort **after** the results print is a harness
artifact at `postRun`, not a failure — the measurements above are already
complete. The app itself has run ngspice since Phase 2 without it.

## What it established

| question | answer |
|---|---|
| deck syntax for an external source | **`V1 1 0 external`** |
| what `GetVSRCData` is handed | the **source instance name**, lowercased |
| can `GetSyncData` clamp the timestep? | **yes** — and `redostep` really fires |

### Three traps, in the order they will bite

1. **`/usr/bin/ngspice` rejects `external`** with *"unknown parameter"*. That is
   not evidence the syntax is wrong: the parser case is inside
   `#ifdef SHARED_MODULE`, which only a `--with-ngshared` build defines. Testing
   deck syntax against the CLI is invalid for anything shared-mode-only.

2. **`sharedspice.h` says `GetVSRCData` receives a "node name". It does not.**
   `vsrcload.c` calls `getvsrcval(time, here->VSRCname)` — the *instance* name,
   lowercased by the parser. Key your providers by source ref (`VMcu_1_13`), not
   by net. A design keyed on nets silently never matches.

3. **`SendData` did not fire** — 511 `GetVSRCData` calls, zero data callbacks.
   The original design said "advance the host engine on accepted points"; that
   hook is not available here, so progression must be driven from `GetSyncData`.

### Two things to design around

- **`*delta` reached 1.5e-19 s.** Clamping to a digital event very close to `now`
  can stall the run outright. v1 needs a floor on the clamped step, and a way to
  give up and report rather than hang the tab.
- **A `DC` value is added to the external value**
  (`if(here->VSRCdcGiven) value += here->VSRCdcValue;`), so emit the source with
  no DC term or every reading is offset.

The probe also re-hit the missing `/proc/meminfo` failure from Phase 2
(*"ngspice.dll cannot recover"*), which is why it carries the same
`fakeProcMeminfo()` workaround as `SpiceEngine`.

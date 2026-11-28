#ifndef JSBRIDGE_H
#define JSBRIDGE_H

#ifdef __EMSCRIPTEN__

#include <string>
#include <cstdint>

// SimulIDEBridge — same-origin JavaScript control surface for the SimulIDE
// WASM build. The C++ singleton is unchanged from earlier revisions; only
// the JS-facing layer moved off embind to plain C exports + an EM_JS
// callback dispatch, because embind's Promise wrapper hangs forever under
// the pthread + ASYNCIFY combination Qt6's wasm_multithread build requires.
//
// The parent-facing API is preserved by a JS shim (src/wasm/jsbridge_wrapper.js,
// injected via --pre-js): a parent web app still does
//
//   const bridge = iframe.contentWindow.Module.SimulIDEBridge.instance();
//   bridge.onStateChange(s => console.log("sim:", s));
//   bridge.setCircuit(savedSim2Xml);
//   bridge.compileAndFlash();
//   bridge.startSimulation();
//
// Calls return values directly (no await needed) AS LONG AS the underlying
// bridge method does not transitively call into Qt code that suspends via
// ASYNCIFY (QEventLoop::exec, QDialog::exec, QFuture::waitForFinished,
// processEvents, etc.). For methods that might suspend, defer the body
// with QTimer::singleShot(0, [...]{...}) and return immediately — that
// way the call returns synchronously and the Qt work runs from within
// Qt's own event loop where suspension is expected. The JS shim detects
// accidental suspension and throws a clear error naming the method, so a
// missed deferral is loud rather than corrupting the wasm heap.
class SimulIDEBridge
{
    public:
        static SimulIDEBridge* instance();

        // Circuit (symmetric — set takes a .sim2 XML string, get returns one).
        bool        setCircuit( const std::string& sim2Xml );
        std::string getCircuit();

        // Sketch (symmetric). setSketch needs an MCU on the schematic to know
        // which folder and extension the source belongs to. When there is none
        // yet it returns false, but the source is NOT thrown away: it is held
        // and applied when the NEXT circuit load completes. That matters
        // because setCircuit defers its work onto Qt's event loop, so a parent
        // that calls setCircuit and then setSketch is racing the load — and
        // losing that race used to leave the editor permanently empty with no
        // way back. Returning false with a hold in place raises a
        // "sketchPending" event, not "error": on the documented ordering it is
        // the normal path, not a failure.
        //
        // The hold lasts exactly one circuit load, and any load counts —
        // setCircuit, openProjectFromUrl, or the user opening a file. If that
        // circuit has an MCU the source lands on it; if it does not, the hold
        // is DROPPED with an error rather than kept, so a sketch staged for one
        // exercise can never surface later on an unrelated circuit and replace
        // the source that circuit shipped with.
        bool        setSketch( const std::string& source );
        std::string getSketch();
        std::string getProjectZip();

        // Project zip from a URL. Downloads asynchronously (a full-window
        // "Loading Project" overlay is shown meanwhile) and opens it through
        // the same flow as the toolbar Open Project button: circuit loads,
        // MCU folders extract, firmware preloads. Outcome is delivered via
        // events: "projectLoaded" on success, "error" on failure.
        bool openProjectFromUrl( const std::string& url );

        // Build + flash. Fire-and-forget: outcome is delivered via
        // emitCompiled / emitStateChange when the remote build replies.
        void compileAndFlash();

        // Simulation lifecycle.
        void        startSimulation();
        void        stopSimulation();
        void        pauseSimulation();
        std::string getSimulationState();

        // Timed run — advance the circuit by a bounded amount of SIMULATED time,
        // then pause and emit "runComplete". This is the parent's stepping
        // primitive: start/resume, run exactly `amount` of circuit time, stop.
        //
        //   bridge.on('runComplete', d => {
        //       console.log(d.circTimeMs, JSON.parse(bridge.readAllMeters()));
        //       bridge.runFor(10);            // next slice
        //   });
        //   bridge.runFor(10);                // ms is the default unit
        //   bridge.runFor(250, 'us');         // microseconds
        //
        // `unit` is "s" | "ms" (default) | "us" (or "µs") | "ns" | "ps". Circuit
        // time is kept in picoseconds internally and the window boundary is
        // enforced in the sim's inner loop, so sub-millisecond windows are exact
        // — the granularity limit is 1 ps, not the frame rate. What the frame
        // rate does bound is LATENCY: a call takes at least one timer tick
        // (~2 ms of wall clock) to come back, however short the window is.
        //
        // Starts a stopped simulation and resumes a paused one, so the parent
        // never has to interleave startSimulation() calls. Returns false (and
        // emits "error") for a non-positive amount or an unknown unit.
        bool        runFor( double amount, const std::string& unit );

        // Disarm an in-flight runFor without touching the run state (the sim
        // keeps running freely if it was running). Restores the interactive fps.
        void        cancelRun();

        // Where the circuit currently is, in every unit, plus the armed window
        // if any. Cheap — safe to poll.
        std::string getRunStatus();

        // View. `mode` is one of: "fit", "scale1" (alias "1", "reset"),
        // "selected". Returns false for an unknown mode.
        bool        zoom( const std::string& mode );

        // Theme. `mode` is "light" | "dark". Applies live (no reload) — the
        // embedding shell calls this from its theme toggle. Returns false for
        // an unrecognised mode.
        bool        setTheme( const std::string& mode );

        // Returns the current circuit view as a PNG data URL
        // ("data:image/png;base64,<...>") so the parent can drop it into
        // an <img src> directly or POST it to a server. `mode` is one of
        // "view" (default — what's visible in the viewport, matches the
        // right-click "Save Circuit As Image" output) or "fit" (the full
        // itemsBoundingRect rendered to a fixed-size pixmap). Empty
        // string on failure.
        std::string getCircuitImage( const std::string& mode );

        // ---- Display capture ------------------------------------------
        //
        // Character LCDs (Hd44780, Aip31068), monochrome graphic LCDs
        // (KS0108, Pcd8544), OLEDs (SSD1306, Sh1107), colour TFTs (Ili9341,
        // St7735, St7789, Pcf8833, GC9A01A) and the LED-module family (Led, LedBar,
        // LedMatrix, Max72xx, 7-segment, WS2812, RGB LED) all render their
        // visible state inside their own paint(). These three calls capture
        // that state as a picture, so a parent can show "what the screen
        // says" without screenshotting the whole canvas.
        //
        // listDisplays() -> JSON array of descriptors:
        //   [{ id, label, type, kind, screenOnly, width, height,
        //      rows?, cols?,              // character LCDs
        //      pixelWidth?, pixelHeight?, // OLED / GLCD / TFT panels
        //      state?, bits?              // LED modules (bit pattern)
        //   }, ...]
        // `kind` is one of "lcd" | "glcd" | "oled" | "tft" | "led" |
        // "segment" | "matrix" — a coarse grouping for parents that want to
        // treat all screens alike.
        //
        // getDisplayImage( id, scale ) -> a PNG data URL of WHAT THE DEVICE
        // DISPLAYS: cropped to Component::screenRect(), so the LCD glass /
        // OLED panel / TFT image alone, with no PCB, bezel, mounting holes,
        // pins or id label. Transparent background, `scale` device pixels per
        // scene unit (0 or omitted => 3.0, clamped to [0.5, 16]). Empty string
        // if the id is unknown or is not a display.
        //
        // The LED modules (matrix, 7-segment, bar, single LEDs) have no
        // distinct screen — the part itself is the picture — so for those the
        // capture is the whole part. `screenOnly` in the descriptor says which
        // you are getting.
        //
        // getAllDisplayImages( scale ) -> JSON array of the listDisplays()
        // descriptors, each with an extra "image" field holding the same
        // data URL. One round trip for a board with several screens.
        //
        // readDisplay( id ) / readAllDisplays() -> WHAT IS ON THE SCREEN, as
        // data instead of pixels, so a task can assert on it:
        //
        //   character LCDs   text:   ["Hello, World!   ", "Count: 42       "]
        //                    codes:  raw HD44780 character codes, row-major
        //                    cgram:  the 8 custom glyphs as 5x8 bitmaps
        //                    glyphs: per slot, bitmap + what it means (or null)
        //                    textDecoded: rows with custom glyphs substituted
        //                    cursor: { row, col, visible, blinking }
        //
        //                    `text` decodes the full A00 ROM, katakana and the
        //                    Greek/maths block included. A cell showing a
        //                    CGRAM glyph reads as U+E000 + slot (0..7): a
        //                    sketch-defined bitmap is not a character, so the
        //                    slot is named and `cgram` carries its pixels.
        //   mono panels      pixels: one "0101..." string per pixel row, top
        //                    (OLED,  row first, '1' = lit
        //                     GLCD)  litPixels: count of '1's
        //   colour TFTs      geometry + `on` only; their content is only
        //                    meaningful as an image (getDisplayImage).
        //   LED modules      the bit pattern already in the descriptor.
        //
        // Every reading also carries the listDisplays() descriptor fields, so
        // one call answers both "which display is this" and "what does it say".
        std::string listDisplays();
        std::string getDisplayImage( const std::string& id, double scale );
        std::string getAllDisplayImages( double scale );
        std::string readDisplay( const std::string& id );
        std::string readAllDisplays();

        // ---- Custom glyphs (CGRAM) ------------------------------------
        //
        // A sketch that renders a non-Latin script on a character LCD uploads
        // its own 5x8 bitmaps into CGRAM and prints codes 0-7, so those cells
        // carry no character the controller could name. Turning them back into
        // text is a dictionary lookup once the dictionary exists, and there are
        // two ways to get one:
        //
        //  1. setGlyphMap( json ) — hand over { "<bitmap>": "<text>" } once.
        //     Keys are the bitmap strings readDisplay() reports in `cgram`
        //     ("01110/10001/..." — 8 rows of 5 bits, MSB left). A fixed font
        //     uploads byte-identical bitmaps every time, so the keys are
        //     stable. Pass "" or "{}" to clear. Returns false on bad JSON.
        //
        //  2. Nothing at all — the glyph tables are harvested out of the
        //     loaded sketch. An 8-element byte array whose values all fit in
        //     5 bits is a CGRAM glyph and practically nothing else, so each is
        //     keyed by its bitmap and labelled with the author's own variable
        //     name. The explicit map wins wherever both have a key.
        //
        // With either in place, readDisplay() gains `textDecoded` (the rows
        // with resolved cells substituted) and `glyphs` (per slot: bitmap +
        // resolved text, or null). getGlyphMap() returns both layers, so a
        // parent can see what the scan found and promote it to an explicit map
        // without having to guess the key format.
        bool        setGlyphMap( const std::string& jsonMap );
        std::string getGlyphMap();

        // ---- Serial ---------------------------------------------------
        //
        // What the firmware PRINTED, as data. A serial terminal is how most
        // microcontroller exercises report anything at all, and until these
        // existed the bridge could see an LCD and an LED but not a single
        // Serial.println.
        //
        // Capture is headless: TransModule records every byte crossing the
        // endpoint whether or not a monitor window is open, so a parent
        // stepping the circuit with runFor() reads the same bytes a user would
        // have watched scroll past. Buffers are cleared when the circuit is
        // powered (stamp), so a reading always belongs to the current run.
        // It is opt-in per endpoint and SerialTerm is the only one that turns
        // it on — the same printIn/printOut path carries SPI/I2C/1-Wire
        // traffic for every peripheral on the schematic, and buffering all of
        // that would cost a display's worth of appends per frame plus 128 KB
        // of wasm heap per part, for bytes nothing here can read.
        //
        // listSerials() -> JSON array of descriptors:
        //   [{ id, label, type, baud, bytesIn, bytesOut, dropped, droppedSent }, ...]
        // Only SerialTerm: SerialPort is #ifndef __EMSCRIPTEN__ (it bridges a
        // real host port through QtSerialPort) and does not exist in this build.
        //
        // readSerial( id ) -> what crossed that endpoint:
        //   { id, label, baud,
        //     text:    everything the MCU sent, decoded as latin-1 so every
        //              byte round-trips and no byte can merge with its
        //              neighbour the way invalid UTF-8 would,
        //     lines:   `text` split on \n with a trailing \r removed, and the
        //              final unterminated fragment DROPPED — a half-printed
        //              line is not yet a line, and a testbench polling mid-print
        //              would otherwise match on it
        //     partial: that dropped fragment, so a caller can see a print in
        //              progress rather than wonder where it went
        //     sent:    what the parent/terminal sent TO the MCU
        //     dropped: bytes discarded from the head of `text` after the 64 KB
        //              cap. Non-zero means `text` is missing its beginning.
        //     droppedSent: the same for `sent`. Reported separately and never
        //              folded into `dropped`, so overflowing the buffer a
        //              caller WRITES cannot make it think the output it READS
        //              was truncated.
        //   }
        // Returns the string "null" — a parseable JSON document, not "" — when
        // the id names nothing or names a part that is not a serial terminal.
        //
        // writeSerial( id, text ) -> queue bytes INTO the MCU, as if typed at
        // the terminal. Latin-1 encoded, same round-trip rule. This is an input
        // primitive, not a diagnostic: an AT-command exercise is driven through
        // it. Returns false for an unknown id, a non-terminal, or a payload
        // holding a codepoint above U+00FF — that has no byte to be sent as,
        // and silently substituting one would put a byte on the wire the caller
        // never wrote.
        //
        // clearSerial( id ) -> drop both buffers without restarting the
        // circuit, so a test row can assert only what arrives after it.
        std::string listSerials();
        std::string readSerial( const std::string& id );
        bool        writeSerial( const std::string& id, const std::string& text );
        bool        clearSerial( const std::string& id );

        // Every part on the schematic, keyed by the type id the component
        // picker uses. Unlike listMeters / listControllables — which each see
        // only the slice they can read or drive — this covers passive and
        // active parts too (Resistor, Capacitor, Led, Diode...), so a parent
        // can validate that a circuit was actually *built* the required way.
        std::string listComponents();

        // ---- Component probe: live voltages and currents ---------------
        //
        // "What is the voltage across and the current through this part, right
        // now?" — the analog counterpart to readDisplay / readSerial. See
        // planning/COMPONENT_PROBE_PLAN.md.
        //
        // listComponents() says what is on the schematic; these say what the
        // electrics are doing to it. Unlike listMeters / readMeter, no meter part
        // has to be placed on the canvas: every part is measurable in situ.
        //
        //   readComponent( id )   -> one part
        //   readAllComponents()   -> every non-annotation part, one array
        //   readPin( pinId )      -> a single pin ("Resistor-1-lPin")
        //
        // Each refreshes the pin currents FIRST (Simulator::updateCurrentsNow),
        // so a reading taken immediately after driving an input reflects the
        // change — the same problem readMeterLive() solves for meters, and the
        // reason these are not bounded by the GUI frame rate. readAllComponents()
        // refreshes ONCE for the whole sweep, so prefer it over a loop of
        // readComponent calls: the refresh joins the simulation worker, and doing
        // that per part costs real simulation speed.
        //
        // Shape of one part:
        //
        //   { id, label, type, simState,
        //     pins: [ { pin, pinId, label, node, connected,
        //                voltage, current, known, source } ],
        //     measurements: { ... } }
        //
        // `pin` is the terminal name — the pin id with the part's own id stripped:
        // "collector", "base", "Gate", "lPin". `source` is "solver" (straight from
        // the matrix solution) or "kcl" (derived from Kirchhoff at that node);
        // it is absent when `known` is false.
        //
        // SIGN CONVENTION. A PIN current is positive flowing OUT of the component
        // INTO its node, so for a two-terminal part I(pin0 -> pin1) = -I(pin0).
        // The DEVICE currents in `measurements` use the conventional direction
        // instead: Ic / Ib / Ie / Id / Is / Ig / Iout are positive flowing INTO the
        // named terminal, which makes Kirchhoff directly checkable (Ic+Ib+Ie == 0).
        //
        // `measurements`, by part type:
        //   2-pin (Resistor, Capacitor, Inductor, the variable passives, the
        //          resistive sensors, Battery, AcSource, Lamp, DcMotor, meters...)
        //                       V, I, P
        //   Diode / Zener / Led Vf, If, P          (anode is pin 0)
        //   BJT                 Vbe, Vbc, Vce, Ic, Ib, Ie, beta_eff, region, P
        //                       `region` is "cutoff" | "active" | "saturation" |
        //                       "reverse". It is the ONLY field derived through a
        //                       reporting threshold (0.5 V silicon knee); every
        //                       number is solver output.
        //   Mosfet / Jfet       Vgs, Vds, Vgd, Id, Is, Ig, P
        //   SCR / Triac         Vak, Vgk, Ia, Ig, P
        //   opAmp / Comparator  Vp, Vn, Vdiff, Vout, Iout, Ip, In
        //   VoltReg             Vin, Vout, dropout, Iin, Iout, P
        //   Potentiometer       Vab, Vam, Vmb, Ia, Im, Ib
        //   MCU / Subcircuit / anything else — `pins` only, no measurements.
        //
        // A QUANTITY THAT COULD NOT BE MEASURED IS null, NEVER 0. The pins that
        // produce nulls are the IoPins: MCU and logic pins, the MOSFET/JFET gate,
        // and the op-amp inputs and output. IoPin overrides getCurrent()/
        // hasCurrent() with a recompute whose sign and magnitude are unverified
        // (CURRENT_ANIMATION_PLAN.md F6 — a correction was written and then
        // reverted), so reporting that number would be publishing a value we know
        // we cannot stand behind. Where Kirchhoff at the pin's own node can recover
        // it from its neighbours, it comes back with "source":"kcl"; otherwise it
        // is null. Subcircuit package pins are likewise not yet traced and report
        // unknown.
        //
        // `simState` is carried on every reading so a caller can reject one taken
        // while the sim was not running (a non-converged step is not a measurement).
        //
        //   bridge.on('runComplete', () => {
        //       const q1 = JSON.parse(bridge.readComponent('Q1'));
        //       console.log(q1.measurements.Vce, q1.measurements.Ic);
        //       bridge.runFor(1, 'ms');
        //   });
        //   bridge.runFor(1, 'ms');
        //
        // readComponent / readPin return the string "null" — a parseable JSON
        // document, not "" — when the id names nothing.
        std::string readComponent( const std::string& id );
        std::string readAllComponents();
        std::string readPin( const std::string& pinId );

        // Meters / nodes / controllables — see original surface for shape.
        std::string listMeters();
        std::string readMeter( const std::string& id );
        // As readMeter, but bypasses the frame-rate-limited display cache and
        // reads the meter at this instant. Use it when the caller drives the
        // circuit and measures the response.
        std::string readMeterLive( const std::string& id );
        std::string readAllMeters();

        std::string listNodes();
        double      getNodeVoltage( const std::string& id );
        std::string readAllNodes();

        // SPICE netlist of the current circuit, for the ngspice backend
        // (ANALOG_ENGINE_PLAN.md, Phase 1). Returns a JSON envelope:
        //   { ok, netlist, error, warnings[], skipped[] }
        // Requires the simulation to have been started at least once — the net
        // graph is built by Simulator::createNodes(). `analysis` is appended
        // verbatim before .end, e.g. ".ac dec 100 1 1G"; empty gives topology only.
        std::string getSpiceNetlist( const std::string& analysis );

        // Runs an analysis through the linked libngspice (Engine B) and returns
        //   { ok, error, log, netlist, vectors:[{ name, complex, re[], im[] }] }
        // `analysis` is a bare ngspice command ("ac dec 100 1 1G", "op",
        // "dc V1 0 5 0.01"); it is wrapped in a .control block automatically.
        // `vectors` is a comma-separated selection, empty for every vector.
        //
        // BLOCKING: ngspice runs synchronously on the calling thread.
        std::string runSpiceAnalysis( const std::string& analysis,
                                      const std::string& vectors );

        // Inventory of the deck the netlister WOULD produce, without running
        // anything:  { ok, error, sources:[{ref,uid,type,kind,value}],
        //              nets:[{name,node,pin}] }
        // `.dc` and `.tf` name a source as their sweep/input variable and the
        // user cannot know that "Battery-1" is emitted as "VBattery_1" — this is
        // what lets a UI offer that choice. (ANALOG_ENGINE_PLAN.md, Phase 3.)
        std::string getSpiceSources();

        // Runs `op` and maps the result back onto the schematic:
        //   { ok, error, log, netlist, nodes:[{net,node,volts}],
        //     currents:[{ref,uid,amps}], annotated }
        // With `annotate` true the values are also drawn on the canvas.
        std::string runSpiceOp( bool annotate );

        // Removes the on-canvas .op annotation.
        void clearSpiceAnnotation();

        // True while .op labels are on the canvas. Only .op can be annotated —
        // ac/tran give a curve per node, not a number — so labels left over from
        // an earlier run are a stale-reading trap worth warning about.
        bool hasSpiceAnnotation();

        // Runs an analysis and shows the result in the in-app plot window (Bode
        // for a complex frequency sweep, XY otherwise). Same JSON envelope as
        // runSpiceAnalysis, plus "plotted".
        std::string plotSpiceAnalysis( const std::string& analysis,
                                       const std::string& vectors );

        // Circuit-wide SPICE model library (.model / .subckt cards). Saved with
        // the circuit; components reference a name through their "SpiceModel"
        // property. (ANALOG_ENGINE_PLAN.md, Phase 4.)
        // Co-simulated transient (Phase 5): ngspice integrates the analog while
        // the event engine advances in lockstep, so MCU/logic pins CHANGE during
        // the run instead of being frozen. Returns the usual envelope plus
        // { steps, redos, clamps, events, endTime }.
        // BLOCKING for the whole simulated duration.
        std::string runSpiceCoSim( const std::string& tranCmd );

        std::string getSpiceModels();
        bool        setSpiceModels( const std::string& text );

        // Everything the parent can DRIVE, as a flat property bag per part.
        // listControllables gives { id, label, type, kind, unit?, properties[] };
        // getProperties gives the same header plus "props" with live values.
        //
        // `kind` says what the numbers mean:
        //   "source"  volts / amps / hertz — Fixed Voltage, Battery, Rail,
        //             Voltage/Current Source, Clock, WaveGen, Csource,
        //             AcSource, DigitalInput, DigitalInputBus.
        //   "switch"  contact position — Switch, Push, SwitchDip, Relay.
        //             "closed" is read-only (where the contacts ARE) and is
        //             not "nClose" (where they rest).
        //   "passive" the part's OWN value — Potentiometer, VarResistor,
        //             VarCapacitor, VarInductor. Ohms / farads / henries.
        //   "sensor"  the physical STIMULUS, not the ohms — LDR (lux),
        //             Thermistor and RTD (°C), Strain (newtons). The
        //             resistance the sensor curve produces comes back as
        //             read-only "resistance".
        //   "dial"    a bare Dial driving whatever it is linked to. "value"
        //             is the detent index; "linkedValue" is what the linked
        //             components receive.
        //
        // Every dial-driven part carries value/min/max/step; send the range
        // in the same setProperty call as the value and it is applied first,
        // so the value is never clipped against the old range. Potentiometer
        // is the exception — it has resistance/value/position (0..1) instead.
        //
        // setProperty returns true if at least one key was recognised AND
        // applied. Keys that are read-only for that type ("resistance" on a
        // sensor, "closed", "poles") are ignored, so echoing a whole props
        // object back is safe.
        std::string listControllables();
        std::string getProperties( const std::string& id );
        bool        setProperty( const std::string& id, const std::string& jsonProps );
        bool        pressButton( const std::string& id, bool down );

        // Event emission — invoked from C++ when the corresponding event
        // happens. Each calls into JS via an EM_JS stub that looks up the
        // currently-registered callback on Module.SimulIDEBridge._cb. Safe
        // to call when no callback has been registered (no-op).
        void emitStateChange( const std::string& state );
        void emitError      ( const std::string& message );
        void emitCompiled   ( bool ok );
        // Fired by Simulator::checkRunFor when a runFor window is covered. The
        // payload carries the circuit time reached and the window that was run,
        // each in ps / us / ms. A "stateChange" -> "paused" precedes it.
        void emitRunComplete( uint64_t circTimePs, uint64_t windowPs );

        // Called by CircuitView every time a circuit load COMPLETES, on every
        // path into one. Applies a sketch that was held for want of an MCU, or
        // drops it if this circuit has none — see setSketch above. Hooking the
        // completion rather than the call site is what makes the hold work for
        // openProjectFromUrl and for a file the user opens, and what keeps it
        // from firing on a loadCirc() that returned without loading anything.
        void onCircuitLoaded();

    private:
        SimulIDEBridge() = default;

        // Apply a sketch that arrived before there was an MCU to put it on.
        // No-op when nothing is pending. Clears the pending source once it
        // lands, so a later circuit load can never overwrite the student's
        // own edits with a stale one.
        void applyPendingSketch();

        std::string m_pendingSketch;
        bool        m_hasPendingSketch = false;
};

#endif // __EMSCRIPTEN__
#endif // JSBRIDGE_H

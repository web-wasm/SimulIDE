#!/usr/bin/env python3
"""Generate the ComponentProbe verification circuits.

See planning/COMPONENT_PROBE_PLAN.md §5. Expected values and the check procedure
are in README.md next to this file.

Follows tests/analog_engine_plan/phase0/gen_sim.py exactly — same header, same item shape, same
one-connector-per-pin guard — because that form is empirically known to load.
Two circuits are reused VERBATIM from tests/analog_engine_plan/phase0 (the divider and the diode
loop): they are GUI-authored / already-validated geometry with analytic operating
points, so a probe reading that disagrees with them is the probe's fault and
nothing else's.

Pin offsets. The first block is copied from tests/analog_engine_plan/phase0/gen_sim.py; the parts
below it are new here and were read off the constructors:
  BJT     Pin(90,(8,-16)) Pin(270,(8,16)) Pin(180,(-16,0))
          -collector(8,-16)  -emiter(8,16)  -base(-16,0)   [components/active/bjt.cpp:44]
          NOTE the spelling: "-emiter", one 't'.
  opAmp   IoPin(180,(-24,-8)) IoPin(180,(-24,8)) IoPin(0,(24,0))
          -inputNinv(-24,-8) -inputInv(-24,8) -output(24,0)  [op_amp.cpp:45]
          plus -powerPos(0,-16) / -powerNeg(0,16), hidden while Power_Pins=false.
"""
import os, sys

PINS = {
    "Comp2Pin":    {"lPin": (-16, 0), "rPin": (16, 0)},
    "Ground":      {"Gnd":  (0, -16)},
    "Meter":       {"lPin": (-8, 16), "rPin": (8, 16)},
    "Node":        {"0": (0, 0), "1": (0, 0), "2": (0, 0)},
    "BJT":         {"collector": (8, -16), "emiter": (8, 16), "base": (-16, 0)},
    "opAmp":       {"inputNinv": (-24, -8), "inputInv": (-24, 8), "output": (24, 0),
                    "powerPos": (0, -16), "powerNeg": (0, 16)},
}
KIND = {
    "Resistor": "Comp2Pin", "Capacitor": "Comp2Pin", "Battery": "Comp2Pin",
    "AcSource": "Comp2Pin", "Diode": "Comp2Pin",
    "Ground": "Ground", "Voltimeter": "Meter", "Amperimeter": "Meter",
    "Node": "Node", "BJT": "BJT", "opAmp": "opAmp",
}
IDLABPOS = {"Ground": "-8,-30", "Resistor": "-11,-24.5", "Battery": "-10,-30",
            "AcSource": "-10,-30", "Voltimeter": "-32,-44", "Amperimeter": "-32,-44",
            "Diode": "-11,-24.5", "BJT": "18,0", "opAmp": "-16,-32"}
WIRECOLORS = ["#65a30d", "#0891b2", "#0a626f", "#2dd4bf", "#16a34a",
              "#c026d3", "#ea580c", "#4f46e5", "#0d9488", "#b45309", "#7c3aed"]

HEADER = ('<circuit version="2.0.0-i1" rev="260807" stepSize="1000000" '
          'stepsPS="1000000" NLsteps="100000" reaStep="1000000" animate="1" '
          'anicurr="1" ansi="0" width="3200" height="2400" >')


class Circuit:
    """Parts are addressed by LABEL here; CircIds are generated as Type-<int>.

    THE CIRCID FORMAT IS NOT COSMETIC — a non-numeric suffix silently destroys
    every wire in the file. On load, components can be renumbered, and a
    connector's pin reference is remapped by Circuit::replaceId()
    (circuit.cpp:160), which scans the id for the FIRST segment that parses as an
    integer and substitutes the new number for it:

        "Resistor-3-lPin"   -> "Resistor-6-lPin"     remapped, wire survives
        "Resistor-Rf-lPin"  -> "Resistor-Rf-lPin"    no integer, NOT remapped ->
                                                     points at a component that no
                                                     longer exists -> pin lookup
                                                     fails -> connector DROPPED
        "Node-in-0"         -> "Node-in-?"           worse: the pin INDEX "0" is
                                                     mistaken for the sequence
                                                     number and replaced

    Nothing warns. The parts all appear, correctly positioned, with no wires at
    all — which is what an authoring mistake here looks like on screen.

    Labels are the stable handle instead, and are what the test harness matches
    on. A label survives renumbering as long as it DIFFERS from the CircId: the
    loader only rewrites it when `comp->idLabel() == uid` (circuit.cpp:396). So
    "Rf" is safe where "Resistor-Rf" would not be.
    """
    def __init__(self):
        self.items, self.conns, self.comps = [], [], {}
        self.cid = {}          # label -> CircId
        self._seq = 0          # ONE counter for the whole circuit: m_seqNumber is
                               # global, and two parts sharing a number collide in
                               # Circuit::m_compMap.

    def add(self, itemtype, label, pos, showprop=None, **props):
        self._seq += 1
        cid = "%s-%d" % (itemtype, self._seq)
        if label in self.cid:
            sys.exit("ERROR: duplicate label %s" % label)
        self.cid[label] = cid
        self.comps[cid] = (itemtype, pos)

        if itemtype == "Node":                       # Node: loader reads only Pos
            self.items.append('<item itemtype="Node" CircId="%s" mainComp="false" '
                              'Pos="%d,%d" />' % (cid, pos[0], pos[1]))
            return cid
        sp = ' ShowProp="%s"' % showprop if showprop else ""
        extra = "".join(' %s="%s"' % kv for kv in props.items())
        self.items.append(
            '<item itemtype="%s" CircId="%s" mainComp="false"%s Show_id="true" '
            'Show_Val="true" Pos="%d,%d" rotation="0" hflip="1" vflip="1" '
            'label="%s" idLabPos="%s" labelrot="0" valLabPos="-16,8" '
            'valLabRot="0"%s />'
            % (itemtype, cid, sp, pos[0], pos[1], label,
               IDLABPOS.get(itemtype, "-16,-24"), extra))
        return cid

    def pinpos(self, cid, pin):
        itemtype, (x, y) = self.comps[cid]
        dx, dy = PINS[KIND[itemtype]][pin]
        return (x + dx, y + dy)

    def wire(self, a, b, route=None):
        a = (self.cid[a[0]], a[1])            # labels in, CircIds out
        b = (self.cid[b[0]], b[1])
        pa, pb = self.pinpos(*a), self.pinpos(*b)
        pts = [pa] + list(route or []) + [pb]
        if pa == pb:
            sys.exit("ERROR: zero-length connector %s -> %s" % (a, b))
        dedup = [pts[0]]
        for p in pts[1:]:
            if p != dedup[-1]:
                dedup.append(p)
        n = len(self.conns) + 1
        self.conns.append(
            '<item itemtype="Connector" uid="Connector-%d" startpinid="%s-%s" '
            'endpinid="%s-%s" pointList="%s" color="%s" />'
            % (n, a[0], a[1], b[0], b[1],
               ",".join("%d,%d" % p for p in dedup),
               WIRECOLORS[(n - 1) % len(WIRECOLORS)]))

    def render(self):
        # Every CircId must be Type-<int>. See the class docstring: a non-numeric
        # suffix drops every wire in the file, silently. Asserted rather than
        # trusted, because the failure looks like "the fixture is fine, the app
        # is broken".
        for cid in self.comps:
            tail = cid.rsplit("-", 1)[-1]
            if not tail.isdigit():
                sys.exit("ERROR: CircId %s must end in an integer" % cid)

        seen = {}
        for c in self.conns:            # one connector per pin, else it is dropped
            for key in ("startpinid", "endpinid"):
                v = c.split(key + '="')[1].split('"')[0]
                if v in seen:
                    sys.exit("ERROR: pin %s used by two connectors" % v)
                seen[v] = True
        # A Node with fewer than 3 connectors is auto-removed on load
        # (Node::checkRemove), silently taking its wires with it.
        for cid, (itemtype, _) in self.comps.items():
            if itemtype != "Node":
                continue
            n = sum(1 for c in self.conns if ('"%s-' % cid) in c)
            if n != 3:
                sys.exit("ERROR: %s has %d connectors, needs exactly 3" % (cid, n))
        return HEADER + "\n\n" + "\n\n".join(self.items + self.conns) + "\n\n</circuit>"


def reuse(path):
    """Copy a validated circuit from tests/analog_engine_plan/phase0 verbatim."""
    here = os.path.dirname(os.path.abspath(__file__))
    src = os.path.join(here, "..", "analog_engine_plan", "phase0", path)
    if not os.path.exists(src):
        sys.exit("ERROR: %s not found — did tests/analog_engine_plan/phase0 move again?" % src)
    with open(src, encoding="utf-8") as f:
        return f.read()


def anicurr_off(text):
    """Same circuit with current animation DISABLED in its header.

    `anicurr` is the only way to reach Circuit::m_animateCurr in this build. It
    is initialised true (circuit.cpp:96) and afterwards written ONLY by the
    circuit loader (circuit.cpp:445); the App Settings dialog that used to carry
    the checkbox lives behind `settAppAct`, which is inside `#ifndef
    HIDE_SOME_ACTIONS` (circuitwidget.cpp:298) — and SimulIDE.pri:19 defines
    HIDE_SOME_ACTIONS unconditionally. So the toolbar button does not exist and
    there is no runtime toggle: a circuit file is the whole interface.
    """
    out = text.replace('anicurr="1"', 'anicurr="0"', 1)
    if out == text:
        sys.exit("ERROR: no anicurr=\"1\" in the header to turn off")
    return out


# --------------------------------------------------------------------------
# 1. Divider — reused verbatim. 5 V, 1 kΩ over 3 kΩ, both ends grounded.
#    Every quantity the probe reports here is exactly computable by hand, which
#    is what makes it the baseline: see README §1.
c1 = reuse("phase0a_1_divider.sim2")

# --------------------------------------------------------------------------
# 2. Diode — reused verbatim. 5 V -> 100 Ω -> diode -> ground.
#    Its operating point was solved offline for the "Diode Default" model card
#    (tests/analog_engine_plan/phase0/README.md §4): Vd = 0.643779 V, I = 43.540 mA.
#    Exercises a NON-LINEAR part: the probe must report the true device current
#    (linearised conductance + companion source), not G*V.
c2 = reuse("phase0b_4_diode.sim2")

# --------------------------------------------------------------------------
# 3. NPN common-emitter — three-terminal terminal map + Ic/Ib/Ie/region.
#
#    5 V rail feeds Rb = 470 kΩ into the base and Rc = 1 kΩ into the collector;
#    emitter grounded. Rb is deliberately large: at the default Gain = 100,
#    Rb = 47 kΩ would drive Ic to ~9 mA and slam the part into saturation, where
#    beta_eff is meaningless and `region` could not distinguish a correct map
#    from a broken one.
c3 = Circuit()
c3.add("Battery",  "V1",  (192, 40), Voltage="5 V", Resistance="1 mΩ")
c3.add("Ground",   "GND1", (240, 56))
c3.add("Node",     "rail", (120, 40))                  # +5 V rail junction
c3.add("Resistor", "Rb", (40, -40), showprop="Resistance", Resistance="470000 Ω")
c3.add("Resistor", "Rc", (40, 40),  showprop="Resistance", Resistance="1000 Ω")
c3.add("BJT",      "Q1", (-40, 40), PNP="false", Gain="100")
c3.add("Ground",   "GND2", (-32, 88))                  # emitter return
c3.wire(("V1", "lPin"), ("rail", "0"))
c3.wire(("V1", "rPin"), ("GND1", "Gnd"))
c3.wire(("rail", "1"), ("Rb", "rPin"), [(120, -40)])
c3.wire(("rail", "2"), ("Rc", "rPin"))
c3.wire(("Rc", "lPin"), ("Q1", "collector"), [(24, 24)])
c3.wire(("Rb", "lPin"), ("Q1", "base"), [(-88, -40), (-88, 40)])
c3.wire(("Q1", "emiter"), ("GND2", "Gnd"))

# --------------------------------------------------------------------------
# 4. Non-inverting op-amp, gain 2 — THE KCL TEST.
#
#    This is the fixture planning/COMPONENT_PROBE_PLAN.md §3 Phase 2c calls for,
#    and the only one that can catch the junction-exclusion bug. Both interesting
#    nets are 3-way junctions with exactly one IoPin leg:
#
#      inverting-input node : R1 + Rf + opAmp -inputInv   (IoPin, input mode)
#      output node          : Rf + Rload + opAmp -output  (IoPin, source mode)
#
#    Neither IoPin current may be reported from IoPin::getCurrent() (F6), so both
#    have to come back through the KCL fallback. And because each junction is a
#    Node component, a KCL sum that failed to exclude Node pins would be
#    identically zero and would report Iout ~ 0 instead of ~2.1 mA. See README §4.
#
#    Power_Pins=false -> the rails are the defaults 0 V / +5 V (op_amp.cpp:77),
#    so a 2 V output is well inside the swing and never clips.
c4 = Circuit()
c4.add("Battery",  "Vin",  (-152, -8), Voltage="1 V", Resistance="1 mΩ")
c4.add("Ground",   "GND1", (-104, 8))
c4.add("opAmp",    "U1",   (0, 0), Gain="1000", Power_Pins="false")
c4.add("Node",     "ninv", (-64, 40))                  # inverting input junction
c4.add("Node",     "nout", (72, 0))                    # output junction
c4.add("Resistor", "R1", (-64, 96), showprop="Resistance", Resistance="10000 Ω")
c4.add("Ground",   "GND2", (-64, 144))
c4.add("Resistor", "Rf", (0, 72),  showprop="Resistance", Resistance="10000 Ω")
c4.add("Resistor", "RL", (128, 40), showprop="Resistance", Resistance="1000 Ω")
c4.add("Ground",   "GND3", (128, 88))
# input
c4.wire(("Vin", "lPin"), ("U1", "inputNinv"))
c4.wire(("Vin", "rPin"), ("GND1", "Gnd"))
# inverting input junction: U1 -inputInv, R1 (to ground), Rf (to output)
c4.wire(("U1", "inputInv"), ("ninv", "0"), [(-64, 8)])
c4.wire(("ninv", "1"), ("R1", "lPin"), [(-96, 40), (-96, 96)])
c4.wire(("R1", "rPin"), ("GND2", "Gnd"), [(-48, 96), (-48, 128), (-64, 128)])
c4.wire(("ninv", "2"), ("Rf", "lPin"), [(-64, 72)])
# output junction: U1 -output, Rf, RL
c4.wire(("U1", "output"), ("nout", "0"))
c4.wire(("nout", "1"), ("Rf", "rPin"), [(72, 72)])
c4.wire(("nout", "2"), ("RL", "lPin"), [(72, 40)])
c4.wire(("RL", "rPin"), ("GND3", "Gnd"), [(144, 40), (144, 72), (128, 72)])


# --------------------------------------------------------------------------
# 5. The divider again, with current animation OFF in the header.
#
#    This is the ONLY way to exercise the ungating that is the whole point of
#    Phase 1 — see anicurr_off() above for why there is no UI toggle to use
#    instead. Before Phase 1, every current on this circuit would read 0 because
#    Simulator::timerEvent gates the compute on Circuit::animateCurr()
#    (simulator.cpp:712). After it, the readings must be IDENTICAL to
#    probe_1_divider: currents are data, not decoration.
#
#    Expect the wires to show no flow dots while the numbers are still right.
#    That is the correct outcome, not a bug.
c5 = anicurr_off(c1)


out = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
for name, circ in [("probe_1_divider",     c1),
                   ("probe_2_diode",       c2),
                   ("probe_3_bjt",         c3),
                   ("probe_4_opamp",       c4),
                   ("probe_5_anicurr_off", c5)]:
    text = circ if isinstance(circ, str) else circ.render()
    path = os.path.join(out, name + ".sim2")
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    print("wrote", path)

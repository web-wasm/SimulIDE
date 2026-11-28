#!/usr/bin/env python3
"""Generate SimulIDE Phase 0 test circuits.

Emits the EXACT item/attribute shape that SimulIDE's own save produces (units on
numeric values, `color` on connectors, minimal Node items), because that form is
empirically known to load. Circuit 1 is a verbatim GUI-authored circuit used as
the reference; 2 and 3 follow its conventions.

Pin offsets (verified against a GUI-saved file, and against the source):
  Comp2Pin (Resistor/Capacitor/Battery/AcSource/Diode)  -lPin(-16,0)  -rPin(16,0)
  Ground   IoPin(90,(0,-16))                            -Gnd(0,-16)
  Meter    Pin(270,(-8,16)) / Pin(270,(8,16))           -lPin(-8,16)  -rPin(8,16)
  Node     3 pins all at (0,0)                          -0 -1 -2
  Transformer Primary="1" Secondary="1" -> m_lenght=3, coilSize=3, y0=0
           -P00Pin(-16,0) -P01Pin(-16,24) -S00Pin(16,0) -S01Pin(16,24)
"""
import os, sys

PINS = {
    "Comp2Pin":    {"lPin": (-16, 0), "rPin": (16, 0)},
    "Ground":      {"Gnd":  (0, -16)},
    "Meter":       {"lPin": (-8, 16), "rPin": (8, 16)},
    "Node":        {"0": (0, 0), "1": (0, 0), "2": (0, 0)},
    "Transformer": {"P00Pin": (-16, 0), "P01Pin": (-16, 24),
                    "S00Pin": (16, 0),  "S01Pin": (16, 24)},
}
KIND = {
    "Resistor": "Comp2Pin", "Capacitor": "Comp2Pin", "Battery": "Comp2Pin",
    "AcSource": "Comp2Pin", "Diode": "Comp2Pin",
    "Ground": "Ground", "Voltimeter": "Meter", "Amperimeter": "Meter",
    "Node": "Node", "Transformer": "Transformer",
}
IDLABPOS = {"Ground": "-8,-30", "Resistor": "-11,-24.5", "Battery": "-10,-30",
            "AcSource": "-10,-30", "Voltimeter": "-32,-44", "Transformer": "-16,-24",
            "Diode": "-11,-24.5", "Amperimeter": "-32,-44"}
WIRECOLORS = ["#65a30d", "#0891b2", "#0a626f", "#2dd4bf", "#16a34a",
              "#c026d3", "#ea580c", "#4f46e5", "#0d9488", "#b45309", "#7c3aed"]

HEADER = ('<circuit version="2.0.0-i1" rev="260807" stepSize="1000000" '
          'stepsPS="1000000" NLsteps="100000" reaStep="1000000" animate="1" '
          'anicurr="1" ansi="0" width="3200" height="2400" >')


class Circuit:
    def __init__(self):
        self.items, self.conns, self.comps = [], [], {}

    def add(self, itemtype, cid, pos, showprop=None, **props):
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
            % (itemtype, cid, sp, pos[0], pos[1], cid,
               IDLABPOS.get(itemtype, "-16,-24"), extra))
        return cid

    def pinpos(self, cid, pin):
        itemtype, (x, y) = self.comps[cid]
        dx, dy = PINS[KIND[itemtype]][pin]
        return (x + dx, y + dy)

    def wire(self, a, b, route=None):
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
        seen = {}
        for c in self.conns:                 # one connector per pin, else it is dropped
            for key in ("startpinid", "endpinid"):
                v = c.split(key + '="')[1].split('"')[0]
                if v in seen:
                    sys.exit("ERROR: pin %s used by two connectors" % v)
                seen[v] = True
        return HEADER + "\n\n" + "\n\n".join(self.items + self.conns) + "\n\n</circuit>"


# --------------------------------------------------------------------------
# 1. Regression baseline -- GUI-authored verbatim (known-good reference).
#    5 V battery, 1 kOhm / 3 kOhm divider, voltmeter on the tap.
DIVIDER = """<item itemtype="Ground" CircId="Ground-6" mainComp="false" Show_id="true" Show_Val="true" Pos="-104,20" rotation="0" hflip="1" vflip="1" label="Ground-6" idLabPos="-8,-30" labelrot="0" valLabPos="-16,8" valLabRot="0" />

<item itemtype="Node" CircId="Node-9" mainComp="false" Pos="-16,4" />

<item itemtype="Battery" CircId="Battery-1" mainComp="false" Show_id="true" Show_Val="true" Pos="88,4" rotation="0" hflip="1" vflip="1" label="Battery-1" idLabPos="-10,-30" labelrot="0" valLabPos="-16,8" valLabRot="0" Voltage="5 V" Resistance="1 mΩ" />

<item itemtype="Resistor" CircId="Resistor-3" mainComp="false" ShowProp="Resistance" Show_id="true" Show_Val="true" Pos="24,4" rotation="0" hflip="1" vflip="1" label="Resistor-3" idLabPos="-11,-24.5" labelrot="0" valLabPos="-16,8" valLabRot="0" Resistance="1000 Ω" />

<item itemtype="Ground" CircId="Ground-8" mainComp="false" Show_id="true" Show_Val="true" Pos="40,-44" rotation="0" hflip="1" vflip="1" label="Ground-8" idLabPos="-8,-30" labelrot="0" valLabPos="-16,8" valLabRot="0" />

<item itemtype="Ground" CircId="Ground-2" mainComp="false" Show_id="true" Show_Val="true" Pos="136,20" rotation="0" hflip="1" vflip="1" label="Ground-2" idLabPos="-8,-30" labelrot="0" valLabPos="-16,8" valLabRot="0" />

<item itemtype="Voltimeter" CircId="Voltimeter-7" mainComp="false" Show_id="true" Show_Val="true" Pos="-8,-76" rotation="0" hflip="1" vflip="1" label="Voltimeter-7" idLabPos="-32,-44" labelrot="0" valLabPos="-16,8" valLabRot="0" />

<item itemtype="Resistor" CircId="Resistor-5" mainComp="false" ShowProp="Resistance" Show_id="true" Show_Val="true" Pos="-56,4" rotation="0" hflip="1" vflip="1" label="Resistor-5" idLabPos="-11,-24.5" labelrot="0" valLabPos="-16,8" valLabRot="0" Resistance="3000 Ω" />

<item itemtype="Connector" uid="Connector-8" startpinid="Resistor-3-lPin" endpinid="Node-9-0" pointList="8,4,-16,4" color="#65a30d" />

<item itemtype="Connector" uid="Connector-9" startpinid="Node-9-2" endpinid="Resistor-5-rPin" pointList="-16,4,-40,4" color="#65a30d" />

<item itemtype="Connector" uid="Connector-4" startpinid="Battery-1-lPin" endpinid="Resistor-3-rPin" pointList="72,4,40,4" color="#0891b2" />

<item itemtype="Connector" uid="Connector-3" startpinid="Battery-1-rPin" endpinid="Ground-2-Gnd" pointList="104,4,136,4" color="#0a626f" />

<item itemtype="Connector" uid="Connector-6" startpinid="Ground-6-Gnd" endpinid="Resistor-5-lPin" pointList="-104,4,-72,4" color="#2dd4bf" />

<item itemtype="Connector" uid="Connector-7" startpinid="Voltimeter-7-lPin" endpinid="Node-9-1" pointList="-16,-60,-16,4" color="#65a30d" />

<item itemtype="Connector" uid="connector-2" startpinid="Voltimeter-7-rPin" endpinid="Ground-8-Gnd" pointList="0,-60,40,-60" color="#16a34a" />"""

c1 = HEADER + "\n\n" + DIVIDER + "\n\n</circuit>"

# --------------------------------------------------------------------------
# 2. Singular detection: the same known-good divider PLUS an isolated
#    9 V + 470 Ohm loop with no path to the reference. That island is a 2-node
#    group whose rows sum to zero, i.e. genuinely singular.
ISLAND = """<item itemtype="Battery" CircId="Battery-11" mainComp="false" Show_id="true" Show_Val="true" Pos="88,140" rotation="0" hflip="1" vflip="1" label="Battery-11" idLabPos="-10,-30" labelrot="0" valLabPos="-16,8" valLabRot="0" Voltage="9 V" Resistance="1 mΩ" />

<item itemtype="Resistor" CircId="Resistor-12" mainComp="false" ShowProp="Resistance" Show_id="true" Show_Val="true" Pos="24,140" rotation="0" hflip="1" vflip="1" label="Resistor-12" idLabPos="-11,-24.5" labelrot="0" valLabPos="-16,8" valLabRot="0" Resistance="470 Ω" />

<item itemtype="Connector" uid="Connector-13" startpinid="Battery-11-lPin" endpinid="Resistor-12-rPin" pointList="72,140,40,140" color="#c026d3" />

<item itemtype="Connector" uid="Connector-14" startpinid="Resistor-12-lPin" endpinid="Battery-11-rPin" pointList="8,140,8,188,104,188,104,140" color="#ea580c" />"""

c2 = HEADER + "\n\n" + DIVIDER + "\n\n" + ISLAND + "\n\n</circuit>"

# --------------------------------------------------------------------------
# 3. Indefinite-matrix stress: eCoil::addIductor() stamps NEGATIVE admittances
#    for the mutual inductance, so the transformer matrix is asymmetric and
#    indefinite -- exactly where unpivoted Crout has no stability guarantee.
#    Deliberately shaped like the known-good circuit 1: ONE Node, and separate
#    Ground symbols wherever a net needs a third connection (two Grounds are the
#    same net by definition, so they stand in for a junction). That keeps the
#    only untested variables to the Transformer's and AcSource's own pins.
c3 = Circuit()
c3.add("AcSource",    "AcSource-1",    (-120, 0), Voltage="10 V", Frequency="50 Hz")
c3.add("Transformer", "Transformer-1", (0, 0), CoupCoeff="0.99", BaseInd="1 H")
c3.add("Ground",      "Ground-3",      (-104, 72))   # AcSource -
c3.add("Ground",      "Ground-4",      (-56, 72))    # primary  P01
c3.add("Ground",      "Ground-5",      (16, 72))     # secondary S01
c3.add("Node",        "Node-9",        (56, 0))      # secondary S00 tap
c3.add("Resistor",    "Resistor-1",    (104, 0), showprop="Resistance", Resistance="1000 Ω")
c3.add("Ground",      "Ground-6",      (160, 16))    # load return
c3.add("Voltimeter",  "Voltimeter-7",  (64, -88))
c3.add("Ground",      "Ground-8",      (112, -56))   # voltmeter return
# primary
c3.wire(("AcSource-1", "lPin"), ("Transformer-1", "P00Pin"), [(-136, -40), (-16, -40)])
c3.wire(("AcSource-1", "rPin"), ("Ground-3", "Gnd"))
c3.wire(("Transformer-1", "P01Pin"), ("Ground-4", "Gnd"), [(-16, 56)])
# secondary + load
c3.wire(("Transformer-1", "S01Pin"), ("Ground-5", "Gnd"))
c3.wire(("Transformer-1", "S00Pin"), ("Node-9", "0"))
c3.wire(("Node-9", "1"), ("Resistor-1", "lPin"))
c3.wire(("Resistor-1", "rPin"), ("Ground-6", "Gnd"))
# probe
c3.wire(("Node-9", "2"), ("Voltimeter-7", "lPin"))
c3.wire(("Voltimeter-7", "rPin"), ("Ground-8", "Gnd"))

# --------------------------------------------------------------------------
# 4. Phase 0b: Newton-Raphson convergence tolerance.
#    5 V -> 100 Ohm -> diode -> ground, with an ammeter in the loop and a
#    voltmeter across the diode. Uses only component types proven to load
#    (Battery/Resistor/Diode/Ground/Node/Meter -- Diode is a plain 2-pin part
#    with -lPin = anode, -rPin = cathode).
#
#    Exact operating point for the "Diode Default" model card
#    (IS=171.435 nA, N=2, Vt=25.865 mV, RS=0.05 Ohm):
#        junction Vd = 0.643779 V,  I = 43.540 mA,  node = 0.645956 V
#    The old fixed 10 mV test allowed the solver to stop anywhere in a window
#    worth -17.6% / +21.3% in current.
#    Ammeter polarity: Meter's lPin is the red '+' terminal and reads positive
#    for current flowing lPin -> rPin. The chain runs RIGHT to left (a Battery's
#    '+' is its lPin, so the supply sits at the right end), which would feed the
#    ammeter's rPin and read negative. Meter::setSwitchPins() would fix that but
#    is not registered as a saved property, so the feed is routed over the top
#    into lPin instead.
c4 = Circuit()
c4.add("Battery",     "Battery-1",      (88, 4), Voltage="5 V", Resistance="1 mΩ")
c4.add("Ground",      "Ground-2",       (136, 20))
c4.add("Resistor",    "Resistor-3",     (24, 4), showprop="Resistance", Resistance="100 Ω")
c4.add("Amperimeter", "Amperimeter-10", (-36, -12))
c4.add("Node",        "Node-9",         (-76, 4))
c4.add("Diode",       "Diode-5",        (-124, 4))
c4.add("Ground",      "Ground-6",       (-180, 20))
c4.add("Voltimeter",  "Voltimeter-7",   (-68, -76))
c4.add("Ground",      "Ground-8",       (-20, -44))
c4.wire(("Battery-1", "lPin"), ("Resistor-3", "rPin"))
c4.wire(("Battery-1", "rPin"), ("Ground-2", "Gnd"))
c4.wire(("Resistor-3", "lPin"), ("Amperimeter-10", "lPin"), [(8, -24), (-44, -24)])
c4.wire(("Amperimeter-10", "rPin"), ("Node-9", "0"))
# anode to the node (routed under the diode body), cathode to ground (over it)
c4.wire(("Node-9", "2"), ("Diode-5", "lPin"), [(-76, 48), (-140, 48)])
c4.wire(("Diode-5", "rPin"), ("Ground-6", "Gnd"), [(-108, -24), (-180, -24)])
c4.wire(("Voltimeter-7", "lPin"), ("Node-9", "1"))
c4.wire(("Voltimeter-7", "rPin"), ("Ground-8", "Gnd"))

# --------------------------------------------------------------------------
# 3b. Diagnostic only, no solver content: AcSource + Resistor + Grounds, no
#     Transformer and no Node. Splits the remaining possibilities if circuit 3
#     still loads without wires --
#       3b wired, 3 not  -> the Transformer's pin ids/offsets are wrong
#       3b also unwired  -> the AcSource is the problem
#       both wired       -> it was the three-Node layout in the old circuit 3
c3b = Circuit()
c3b.add("AcSource",   "AcSource-1",   (-80, 0), Voltage="10 V", Frequency="50 Hz")
c3b.add("Resistor",   "Resistor-1",   (16, 0), showprop="Resistance", Resistance="1000 Ω")
c3b.add("Ground",     "Ground-3",     (-64, 72))
c3b.add("Ground",     "Ground-6",     (72, 16))
c3b.wire(("AcSource-1", "lPin"), ("Resistor-1", "lPin"), [(-96, -40), (0, -40)])
c3b.wire(("AcSource-1", "rPin"), ("Ground-3", "Gnd"))
c3b.wire(("Resistor-1", "rPin"), ("Ground-6", "Gnd"))

# --------------------------------------------------------------------------
# 5. Phase 2 AC test: RC low-pass. AcSource -> 1k -> node -> 1uF -> ground,
#    voltmeter on the node.
#
#    Laid out on the SAME coordinates as circuit 1 (the GUI-authored divider,
#    known to load) with the lower resistor replaced by a capacitor -- hand-made
#    files containing an AcSource have failed to load their connectors before,
#    so reuse proven geometry rather than inventing new.
#
#    fc = 1/(2*pi*R*C) = 159.155 Hz
c5 = Circuit()
c5.add("AcSource",   "AcSource-1",   (88, 4), Voltage="10 V", Frequency="50 Hz")
c5.add("Ground",     "Ground-2",     (136, 20))
c5.add("Resistor",   "Resistor-3",   (24, 4), showprop="Resistance", Resistance="1000 \u03a9")
c5.add("Node",       "Node-9",       (-16, 4))
c5.add("Capacitor",  "Capacitor-5",  (-56, 4), showprop="Capacitance", Capacitance="1 \u00b5F")
c5.add("Ground",     "Ground-6",     (-104, 20))
c5.add("Voltimeter", "Voltimeter-7", (-8, -76))
c5.add("Ground",     "Ground-8",     (40, -44))
c5.wire(("AcSource-1", "lPin"), ("Resistor-3", "rPin"))
c5.wire(("AcSource-1", "rPin"), ("Ground-2", "Gnd"))
c5.wire(("Resistor-3", "lPin"), ("Node-9", "0"))
c5.wire(("Node-9", "2"), ("Capacitor-5", "rPin"))
c5.wire(("Capacitor-5", "lPin"), ("Ground-6", "Gnd"))
c5.wire(("Voltimeter-7", "lPin"), ("Node-9", "1"))
c5.wire(("Voltimeter-7", "rPin"), ("Ground-8", "Gnd"))

out = sys.argv[1] if len(sys.argv) > 1 else "."
os.makedirs(out, exist_ok=True)
for name, text in [("phase0a_1_divider", c1),
                   ("phase0a_2_floating", c2),
                   ("phase0a_3_transformer", c3.render()),
                   ("phase0a_3b_acsource_only", c3b.render()),
                   ("phase0b_4_diode", c4.render()),
                   ("phase2_5_rc_lowpass", c5.render())]:
    path = os.path.join(out, name + ".sim2")
    open(path, "w", encoding="utf-8").write(text)
    print("wrote %s  (%d connectors)" % (path, text.count('itemtype="Connector"')))

#!/usr/bin/env python3
"""Generate perfboard_2board.html: main board (5x7 cm) + front-panel board (4x6 cm)."""
import html, sys

P = 22.0            # px per hole (2.54 mm)
MM = P / 2.54       # px per mm
PAD = 30.0          # viewBox margin around the board (room for axis labels)

ROWS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"

def hole(name):
    """'C12' -> (12, 3)"""
    return (int(name[1:]), ROWS.index(name[0]) + 1)

def hn(c, r):
    return f"{ROWS[r-1]}{c}"


class Board:
    def __init__(self, key, title, cols, rows, wmm, hmm):
        self.key, self.title, self.cols, self.rows = key, title, cols, rows
        self.wmm, self.hmm = wmm, hmm
        self.mx = (wmm * MM - (cols - 1) * P) / 2   # board edge to first hole centre
        self.my = (hmm * MM - (rows - 1) * P) / 2
        self.ox = PAD + self.mx
        self.oy = PAD + self.my
        self.W = 2 * PAD + wmm * MM
        self.H = 2 * PAD + hmm * MM + 14
        self.parts = []      # (kind, dict) in grid units
        self.pins = []       # dict(c,r,net,title,lbl,pos)
        self.bare = []       # (pts, text, holes-desc)
        self.ins = []        # (net, pts, text)
        self.fly = []        # (net, pts, text)
        self.comp = {}       # hole -> list of component pins (for the netlist check)

    def X(self, c): return self.ox + (c - 1) * P
    def Y(self, r): return self.oy + (r - 1) * P

    # --- builders -------------------------------------------------------
    def pin(self, h, net, title, lbl=None, pos="below", comp=None):
        c, r = hole(h)
        self.pins.append(dict(c=c, r=r, net=net, title=title, lbl=lbl, pos=pos, h=h))
        if comp:
            self.comp.setdefault(h, []).append(comp)


def esc(s): return html.escape(s, quote=True)
def f(v): return f"{v:.1f}"


def render(b, side):
    back = side == "back"
    W = b.W
    mx = (lambda x: W - x) if back else (lambda x: x)
    anchor_flip = {"start": "end", "end": "start", "middle": "middle"}
    out = []
    o = out.append
    o(f'<svg class="{side}view" viewBox="0 0 {f(W)} {f(b.H)}" role="img" aria-label="{esc(b.title)}, {"solder side" if back else "parts side"}">')
    # board
    bx, by = PAD, PAD
    bw, bh = b.wmm * MM, b.hmm * MM
    o(f'<rect class="pcb" x="{f(bx)}" y="{f(by)}" width="{f(bw)}" height="{f(bh)}" rx="6"/>')
    # axes
    for c in range(1, b.cols + 1):
        o(f'<text class="axis" x="{f(mx(b.X(c)))}" y="{f(by - 7)}" text-anchor="middle">{c}</text>')
    for r in range(1, b.rows + 1):
        if back:
            o(f'<text class="axis" x="{f(W - PAD + 8)}" y="{f(b.Y(r) + 3.5)}" text-anchor="start">{ROWS[r-1]}</text>')
        else:
            o(f'<text class="axis" x="{f(PAD - 8)}" y="{f(b.Y(r) + 3.5)}" text-anchor="end">{ROWS[r-1]}</text>')
    # holes
    for c in range(1, b.cols + 1):
        for r in range(1, b.rows + 1):
            o(f'<circle class="hole" cx="{f(mx(b.X(c)))}" cy="{f(b.Y(r))}" r="4.4"/>')

    def path(pts):
        return "M" + " L".join(f"{f(mx(b.X(c)))},{f(b.Y(r))}" for c, r in pts)

    def wires():
        for pts, _t in b.bare:
            o(f'<path class="bare" d="{path(pts)}"/>')
        for net, pts, _t in b.ins:
            d = path(pts)
            o(f'<path class="under" d="{d}"/>')
            o(f'<path class="ins" d="{d}" style="stroke:var(--n-{net})"/>')

    if not back:
        o('<g class="ghost">'); wires(); o('</g>')

    # parts (on the back, part names go on top of the wires so they stay readable)
    def parts(want_text):
      for kind, p in b.parts:
        if (kind == "text") != want_text:
            continue
        cls = p.get("cls", "")
        if back:
            cls = (cls + " back").strip()
        if kind == "rect":
            x0, x1 = b.X(p["x0"]), b.X(p["x1"])
            y0, y1 = b.Y(p["y0"]), b.Y(p["y1"])
            if back:
                x0, x1 = W - x1, W - x0
            o(f'<rect class="part {cls}" x="{f(x0)}" y="{f(y0)}" width="{f(x1-x0)}" height="{f(y1-y0)}" rx="3"/>')
        elif kind == "circle":
            o(f'<circle class="part {cls}" cx="{f(mx(b.X(p["c"])))}" cy="{f(b.Y(p["r"]))}" r="{f(p["rad"]*P)}"/>')
            if p.get("stripe"):
                o(f'<circle class="stripe" cx="{f(mx(b.X(p["c"])))}" cy="{f(b.Y(p["r"]))}" r="{f(p["rad"]*P)}"/>')
        elif kind == "text":
            a = p.get("anchor", "middle")
            tcls = p.get("cls", "")
            if back:
                a = anchor_flip[a]
                tcls = tcls.replace("onscreen", "").strip()
            o(f'<text class="plbl {tcls}" x="{f(mx(b.X(p["c"])))}" y="{f(b.Y(p["r"]))}" text-anchor="{a}">{esc(p["t"])}</text>')
        elif kind == "link":
            x0, x1 = b.X(p["x0"]), b.X(p["x1"])
            y0, y1 = b.Y(p["y0"]), b.Y(p["y1"])
            if back:
                x0, x1 = W - x1, W - x0
            o(f'<rect class="link" x="{f(x0)}" y="{f(y0)}" width="{f(x1-x0)}" height="{f(y1-y0)}" rx="5"/>')

    parts(False)
    if back:
        wires()
    parts(True)

    # pins
    for p in b.pins:
        o(f'<circle class="pin" cx="{f(mx(b.X(p["c"])))}" cy="{f(b.Y(p["r"]))}" r="6.6" style="fill:{"var(--muted)" if p["net"] == "muted" else "var(--n-" + p["net"] + ")"}">'
          f'<title>{esc(p["title"])} · {p["h"]}</title></circle>')

    if not back:
        for net, pts, _t in b.fly:
            d = path(pts)
            o(f'<path class="under" d="{d}"/>')
            o(f'<path class="fly" d="{d}" style="stroke:var(--n-{net})"/>')

    # pin labels
    for p in b.pins:
        if not p["lbl"]:
            continue
        x, y = b.X(p["c"]), b.Y(p["r"])
        pos = p["pos"]
        if pos == "below":
            tx, ty, a = x, y + 20.9, "middle"
        elif pos == "above":
            tx, ty, a = x, y - 11.5, "middle"
        elif pos == "right":
            tx, ty, a = x + 10.5, y + 3.2, "start"
        else:
            tx, ty, a = x - 10.5, y + 3.2, "end"
        if back:
            tx, a = W - tx, anchor_flip[a]
        o(f'<text class="pinlbl" x="{f(tx)}" y="{f(ty)}" text-anchor="{a}">{esc(p["lbl"])}</text>')
    o('</svg>')
    return "\n".join(out)


# =====================================================================
# MAIN BOARD  (5 x 7 cm, 24 x 18 holes)
# =====================================================================
M = Board("main", "Main board", 24, 18, 70, 50)

# Arduino Nano: pins C1..C15 and I1..I15, USB to the left edge
top = ["D12", "D11", "D10", "D9", "D8", "D7", "D6", "D5", "D4", "D3", "D2", "GND", "RST", "RX0", "TX1"]
bot = ["D13", "3V3", "REF", "A0", "A1", "A2", "A3", "A4", "A5", "A6", "A7", "5V", "RST", "GND", "VIN"]
M.parts += [
    ("rect", dict(x0=-0.7, x1=15.7, y0=2.35, y1=9.65)),
    ("rect", dict(x0=-1.55, x1=0.6, y0=4.4, y1=7.6, cls="usb")),
    ("text", dict(c=8.0, r=5.75, t="Arduino Nano")),
    ("text", dict(c=8.0, r=6.85, t="USB faces the left edge", cls="sm")),
    ("text", dict(c=-0.45, r=6.3, t="USB", cls="sm")),
]
nano_net = {"D7": "d7", "D5": "sig", "D4": "sig", "D3": "sig", "D2": "sig", "GND": "gnd",
            "A4": "sda", "A5": "scl", "5V": "5v", "VIN": "12v"}
for i, n in enumerate(top, 1):
    net = nano_net.get(n, "muted")
    lbl = n if n in nano_net else None
    M.pin(f"C{i}", net, f"Nano {n} (top row)" if n in ("GND", "RST") else f"Nano {n}", lbl,
          "below", comp=f"Nano {n}" if n in nano_net else None)
for i, n in enumerate(bot, 1):
    net = nano_net.get(n, "muted")
    lbl = n if n in nano_net else None
    M.pin(f"I{i}", net, f"Nano {n} (bottom row)" if n in ("GND", "RST") else f"Nano {n}", lbl,
          "above", comp=f"Nano {n}" if n in nano_net else None)

# link to the front panel: row A, columns 8..15
FRONT_LINK_MAIN = [("A8", "BACK", "sig"), ("A9", "SW", "sig"), ("A10", "DT", "sig"), ("A11", "CLK", "sig"),
                   ("A12", "GND", "gnd"), ("A13", "SDA", "sda"), ("A14", "SCL", "scl"), ("A15", "5V", "5v")]
for h, s, net in FRONT_LINK_MAIN:
    M.pin(h, net, f"Front-panel wire {s}", s, "above", comp=f"LINK-F {s}")
M.parts += [("link", dict(x0=7.5, x1=15.5, y0=0.5, y1=1.5)),
            ("text", dict(c=16.0, r=1.2, t="to front panel", cls="xs", anchor="start"))]

# link to the sensor: column 19, rows D..G (same order as the sensor's own header)
SENSOR_LINK = [("D19", "SDA", "sda"), ("E19", "SCL", "scl"), ("F19", "GND", "gnd"), ("G19", "VIN", "5v")]
for h, s, net in SENSOR_LINK:
    M.pin(h, net, f"Sensor wire {s}", s, "right", comp=f"LINK-S {s}")
M.parts += [("link", dict(x0=18.5, x1=19.5, y0=3.5, y1=7.5)),
            ("text", dict(c=19.0, r=8.3, t="to sensor", cls="xs"))]

# D4184 MOSFET module, taped flat, screw terminal to the left
mx0, my0 = 7.0, 11.9
M.parts += [
    ("rect", dict(x0=mx0, x1=mx0 + 13.4, y0=my0, y1=my0 + 6.7, cls="mos")),
    ("rect", dict(x0=mx0 + 0.2, x1=mx0 + 1.35, y0=my0 + 2.45, y1=my0 + 5.25, cls="tb")),
    ("text", dict(c=mx0 + 6.6, r=my0 + 3.0, t="D4184 MOSFET")),
    ("text", dict(c=mx0 + 6.6, r=my0 + 4.0, t="module, taped flat,", cls="sm")),
    ("text", dict(c=mx0 + 6.6, r=my0 + 4.9, t="screw terminal on the left", cls="sm")),
    ("text", dict(c=mx0 + 1.6, r=my0 + 3.5, t="TRIG", cls="xs", anchor="start")),
    ("text", dict(c=mx0 + 1.6, r=my0 + 4.7, t="GND", cls="xs", anchor="start")),
]
pads = {"OUT−": (mx0 + 10.56, my0 + 0.85), "OUT+": (mx0 + 12.46, my0 + 0.85),
        "VIN−": (mx0 + 10.56, my0 + 5.85), "VIN+": (mx0 + 12.46, my0 + 5.85)}
for n, (c, r) in pads.items():
    M.parts.append(("circle", dict(c=c, r=r, rad=0.38, cls="pad")))
    if n == "OUT−":
        M.parts.append(("text", dict(c=c - 0.6, r=r + 0.15, t=n, cls="xs", anchor="end")))
    else:
        M.parts.append(("text", dict(c=c, r=r + (0.9 if n.startswith("OUT") else -0.6), t=n, cls="xs")))
trig_scr = (mx0 + 0.75, my0 + 3.35)
gnd_scr = (mx0 + 0.75, my0 + 4.55)

# screw terminals on the right edge
for (y0, y1, name, ly) in [(11.0, 15.0, "VALVE", 10.65), (15.0, 19.0, "12 V IN", 19.95)]:
    M.parts.append(("rect", dict(x0=23.0, x1=25.45, y0=y0, y1=y1, cls="tb")))
    M.parts.append(("text", dict(c=24.2, r=ly, t=name, cls="xs")))
for r in (12, 14, 16, 18):
    M.parts.append(("circle", dict(c=24.6, r=r, rad=0.42, cls="screw")))
# flyback diode, upright
M.parts += [("circle", dict(c=22, r=12, rad=0.45, cls="diode", stripe=True)),
            ("text", dict(c=21.6, r=10.65, t="diode", cls="xs"))]

M.pin("L24", "valve", "Valve terminal +", "+", "right", comp="Valve +")
M.pin("N24", "valve", "Valve terminal −", "−", "right", comp="Valve −")
M.pin("P24", "12v", "Power terminal +12 V", "+12", "right", comp="PSU +12")
M.pin("R24", "gnd", "Power terminal GND", "−", "right", comp="PSU −")
M.pin("L22", "valve", "Diode stripe end", comp="Diode cathode")
M.pin("N22", "valve", "Diode plain end", comp="Diode anode")
M.pin("O6", "d7", "MOSFET TRIG wire", comp="MOSFET TRIG")
M.pin("Q6", "gnd", "MOSFET GND wire", comp="MOSFET GND")
M.pin("L21", "valve", "MOSFET OUT+ wire", comp="MOSFET OUT+")
M.pin("N21", "valve", "MOSFET OUT− wire", comp="MOSFET OUT−")
M.pin("P21", "12v", "MOSFET VIN+ wire", comp="MOSFET VIN+")
M.pin("R21", "gnd", "MOSFET VIN− wire", comp="MOSFET VIN−")

M.bare = [
    ([hole("A8"), hole("C8")], ("A8 → C8", "Front-panel BACK wire to Nano D5")),
    ([hole("A9"), hole("C9")], ("A9 → C9", "Front-panel SW wire to Nano D4")),
    ([hole("A10"), hole("C10")], ("A10 → C10", "Front-panel DT wire to Nano D3")),
    ([hole("A11"), hole("C11")], ("A11 → C11", "Front-panel CLK wire to Nano D2")),
    ([hole("A12"), hole("C12")], ("A12 → C12", "Front-panel GND wire to Nano GND (top row)")),
    ([hole("L21"), hole("L24")], ("L21 → L24", "OUT+ hole, diode stripe end and valve +")),
    ([hole("N21"), hole("N24")], ("N21 → N24", "OUT− hole, diode plain end and valve −")),
    ([hole("P21"), hole("P24")], ("P21 → P24", "VIN+ hole to power terminal +12 V")),
    ([hole("Q6"), hole("R6"), hole("R24")], ("Q6 → R6 → R24", "GND bus along the bottom edge: MOSFET GND hole, Nano GND wire (R14), VIN− hole (R21) and power terminal −")),
]
M.ins = [
    ("sda", [(8, 9), (8, 4), (19, 4)], ("I8 → D19", "Nano A4 to sensor SDA (runs under the Nano)")),
    ("scl", [(9, 9), (9, 5), (19, 5)], ("I9 → E19", "Nano A5 to sensor SCL")),
    ("gnd", [(14, 9), (14, 6), (19, 6)], ("I14 → F19", "Nano GND (bottom row) to sensor GND")),
    ("5v", [(12, 9), (12, 7), (19, 7)], ("I12 → G19", "Nano 5V to sensor VIN (crosses the GND wire)")),
    ("sda", [(19, 4), (19, 2.4), (13, 2.4), (13, 1)], ("D19 → A13", "Sensor SDA on to the front-panel SDA hole")),
    ("scl", [(19, 5), (19.6, 5), (19.6, 2.0), (14, 2.0), (14, 1)], ("E19 → A14", "Sensor SCL on to the front-panel SCL hole")),
    ("5v", [(19, 7), (20.2, 7), (20.2, 1.6), (15, 1.6), (15, 1)], ("G19 → A15", "Sensor VIN on to the front-panel 5V hole")),
    ("d7", [(6, 3), (6, 3.6), (0.3, 3.6), (0.3, 15), (6, 15)], ("C6 → O6", "Nano D7 round the USB end to the MOSFET TRIG hole")),
    ("gnd", [(14, 9), (14, 18)], ("I14 → R14", "Nano GND (bottom row) down to the GND bus")),
    ("12v", [(15, 9), (15, 10.4), (20.4, 10.4), (20.4, 16), (21, 16)], ("I15 → P21", "Nano VIN to the +12 V hole")),
]
M.fly = [
    ("d7", [trig_scr, hole("O6")], "Module TRIG/PWM screw to hole O6"),
    ("gnd", [gnd_scr, hole("Q6")], "Module GND screw to hole Q6"),
    ("valve", [pads["OUT+"], hole("L21")], "Module OUT+ to hole L21"),
    ("valve", [pads["OUT−"], (mx0 + 11.3, 14.0), hole("N21")], "Module OUT− to hole N21"),
    ("12v", [pads["VIN+"], hole("P21")], "Module VIN+ to hole P21"),
    ("gnd", [pads["VIN−"], (mx0 + 10.9, my0 + 6.45), (20.6, my0 + 6.45), hole("R21")], "Module VIN− to hole R21"),
]

# =====================================================================
# FRONT-PANEL BOARD  (4 x 6 cm, 20 x 14 holes)
# =====================================================================
F = Board("front", "Front-panel board", 20, 14, 60, 40)
F.parts += [
    ("rect", dict(x0=-0.9, x1=9.9, y0=0.55, y1=11.45)),
    ("rect", dict(x0=-0.4, x1=9.4, y0=2.6, y1=9.6, cls="screen")),
    ("text", dict(c=4.5, r=5.9, t='0.96" OLED', cls="onscreen")),
    ("text", dict(c=4.5, r=7.0, t="header along the top", cls="sm onscreen")),
    # bare EC11-style rotary encoder (about 12 x 12 mm), shaft through the front wall
    ("rect", dict(x0=12.65, x1=17.35, y0=3.14, y1=7.86)),
    ("circle", dict(c=15, r=5.5, rad=1.38, cls="knob")),
    ("text", dict(c=15, r=2.55, t="rotary encoder", cls="sm")),
    ("text", dict(c=18.0, r=5.0, t="tabs", cls="xs", anchor="start")),
    ("text", dict(c=18.0, r=5.75, t="bent", cls="xs", anchor="start")),
    ("text", dict(c=18.0, r=6.5, t="flat", cls="xs", anchor="start")),
    ("rect", dict(x0=13.55, x1=16.45, y0=9.55, y1=12.45)),
    ("circle", dict(c=15, r=11, rad=0.9, cls="knob")),
    ("text", dict(c=13.1, r=11.3, t="Back", cls="sm", anchor="end")),
    ("link", dict(x0=2.5, x1=10.5, y0=13.5, y1=14.5)),
    ("text", dict(c=6.5, r=12.75, t="to main board", cls="xs")),
]
for h, s, net in [("A3", "GND", "gnd"), ("A4", "VCC", "5v"), ("A5", "SCL", "scl"), ("A6", "SDA", "sda")]:
    F.pin(h, net, f"OLED {s}", s, "below", comp=f"OLED {s}")
for h, s, net, pos in [("D14", "SW", "sig", "above"), ("D16", "GND", "gnd", "above"),
                       ("G14", "DT", "sig", "below"), ("G15", "GND", "gnd", "below"), ("G16", "CLK", "sig", "below")]:
    name = {"D14": "Encoder switch", "D16": "Encoder switch GND", "G14": "Encoder B (DT)",
            "G15": "Encoder C (GND)", "G16": "Encoder A (CLK)"}[h]
    F.pin(h, net, name, s, pos, comp=name)
F.pin("J14", "muted", "Button leg (unused)")
F.pin("J16", "gnd", "Button leg (GND)", comp="Button GND leg")
F.pin("L14", "sig", "Button leg (BACK)", comp="Button BACK leg")
F.pin("L16", "muted", "Button leg (unused)")
FRONT_LINK_FRONT = [("N3", "GND", "gnd"), ("N4", "5V", "5v"), ("N5", "SCL", "scl"), ("N6", "SDA", "sda"),
                    ("N7", "SW", "sig"), ("N8", "DT", "sig"), ("N9", "CLK", "sig"), ("N10", "BACK", "sig")]
for h, s, net in FRONT_LINK_FRONT:
    F.pin(h, net, f"Main-board wire {s}", s, "below", comp=f"LINK-F {s}")

F.bare = [
    ([hole("G15"), hole("D15"), hole("D16")], ("G15 → D15 → D16", "Encoder middle pin (C) to the switch's GND pin, under the encoder")),
]
F.ins = [
    ("gnd", [(3, 1), (3, 14)], ("A3 → N3", "OLED GND to the GND wire hole (runs under the screen)")),
    ("5v", [(4, 1), (4, 14)], ("A4 → N4", "OLED VCC to the 5V wire hole")),
    ("scl", [(5, 1), (5, 14)], ("A5 → N5", "OLED SCL to the SCL wire hole")),
    ("sda", [(6, 1), (6, 14)], ("A6 → N6", "OLED SDA to the SDA wire hole")),
    ("gnd", [(16, 4), (16, 0.35), (3, 0.35), (3, 1)], ("D16 → A3", "Encoder GND up and along the top edge to OLED GND")),
    ("sig", [(14, 4), (7, 4), (7, 14)], ("D14 → N7", "Encoder switch to the SW wire hole")),
    ("sig", [(14, 7), (14, 8.6), (8, 8.6), (8, 14)], ("G14 → N8", "Encoder outer pin (B) to the DT wire hole")),
    ("sig", [(16, 7), (16, 9.2), (9, 9.2), (9, 14)], ("G16 → N9", "Encoder outer pin (A) to the CLK wire hole")),
    ("sig", [(14, 12), (14, 13.4), (10, 13.4), (10, 14)], ("L14 → N10", "Back button to the BACK wire hole")),
    ("gnd", [(16, 10), (17.2, 10), (17.2, 4.6), (16, 4)], ("J16 → D16", "Back button's other leg up to encoder GND")),
]
F.fly = []

# =====================================================================
# Netlist check
# =====================================================================
def nets_of(boards, links):
    parent = {}
    def find(a):
        parent.setdefault(a, a)
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    def union(a, b): parent[find(a)] = find(b)

    def grid_holes(b, pts):
        hs = []
        for c, r in pts:
            if float(c).is_integer() and float(r).is_integer() and 1 <= c <= b.cols and 1 <= r <= b.rows:
                hs.append((int(c), int(r)))
        return hs

    for b in boards:
        for pts, _ in b.bare:
            # bare trails touch every hole along straight segments
            hs = []
            for (c0, r0), (c1, r1) in zip(pts, pts[1:]):
                if c0 == c1:
                    step = 1 if r1 > r0 else -1
                    hs += [(c0, r) for r in range(r0, r1 + step, step)]
                else:
                    step = 1 if c1 > c0 else -1
                    hs += [(c, r0) for c in range(c0, c1 + step, step)]
            for h in hs[1:]:
                union((b.key, hs[0]), (b.key, h))
        for net, pts, _ in b.ins:
            ends = [pts[0], pts[-1]]
            union((b.key, ends[0]), (b.key, ends[1]))
        for net, pts, _ in b.fly:
            # fly wires join a module pin (comp) to a hole; handled via comp map below
            pass
        for h, comps in b.comp.items():
            for cmp in comps:
                union((b.key, hole(h)), ("comp", cmp))
    # flying wires: module screw/pad -> hole
    for a, bb in links:
        union(("comp", a), ("comp", bb))
    groups = {}
    for k in list(parent):
        if k[0] == "comp":
            groups.setdefault(find(k), set()).add(k[1])
    return [g for g in groups.values()]

links = [(f"LINK-F {s}" , f"LINK-F {s}") for _, s, _ in FRONT_LINK_MAIN]
# sensor lead: main LINK-S pins to the sensor board pins
links += [("LINK-S SDA", "Sensor SDA"), ("LINK-S SCL", "Sensor SCL"), ("LINK-S GND", "Sensor GND"), ("LINK-S VIN", "Sensor VIN")]
groups = nets_of([M, F], links)

def norm(g):
    return frozenset(x for x in g if not x.startswith("LINK"))

got = {norm(g) for g in groups if len(norm(g)) > 1 or True}
got = {g for g in got if g}
expected = [
    {"Nano GND", "OLED GND", "Encoder C (GND)", "Encoder switch GND", "Button GND leg", "Sensor GND", "MOSFET GND", "MOSFET VIN−", "PSU −"},
    {"Nano 5V", "OLED VCC", "Sensor VIN"},
    {"Nano A4", "OLED SDA", "Sensor SDA"},
    {"Nano A5", "OLED SCL", "Sensor SCL"},
    {"Nano D2", "Encoder A (CLK)"}, {"Nano D3", "Encoder B (DT)"}, {"Nano D4", "Encoder switch"}, {"Nano D5", "Button BACK leg"},
    {"Nano D7", "MOSFET TRIG"},
    {"PSU +12", "MOSFET VIN+", "Nano VIN"},
    {"MOSFET OUT+", "Diode cathode", "Valve +"},
    {"MOSFET OUT−", "Diode anode", "Valve −"},
]
exp = {frozenset(e) for e in expected}
if got != exp:
    print("NETLIST MISMATCH", file=sys.stderr)
    for g in got - exp: print("  got     ", sorted(g), file=sys.stderr)
    for g in exp - got: print("  expected", sorted(g), file=sys.stderr)
    sys.exit(1)
print("netlist OK:", len(got), "nets", file=sys.stderr)

# every wire endpoint must sit on a hole of its board
for b in (M, F):
    for pts, t in b.bare:
        for c, r in pts:
            assert 1 <= c <= b.cols and 1 <= r <= b.rows, (b.key, t)
    for net, pts, t in b.ins:
        for c, r in (pts[0], pts[-1]):
            assert float(c).is_integer() and float(r).is_integer() and 1 <= c <= b.cols and 1 <= r <= b.rows, (b.key, t)

# no hole used by two different nets (pins)
for b in (M, F):
    seen = {}
    for p in b.pins:
        assert p["h"] not in seen, (b.key, p["h"])
        seen[p["h"]] = p["net"]


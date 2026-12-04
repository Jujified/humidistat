#!/usr/bin/env python3
import sys, os, html
sys.path.insert(0, os.path.dirname(__file__))
import gen
from gen import M, F, render, esc, FRONT_LINK_MAIN, FRONT_LINK_FRONT, SENSOR_LINK

OUT = sys.argv[1]
css = open(os.path.join(os.path.dirname(__file__), "base.css")).read()
css = css.replace("/* Layout: one column; the board drawing is the hero, build steps follow in order. */",
                  "/* Layout: one column; the board drawing is the hero, build steps follow in order. */")
css += """
  svg .link { fill: none; stroke: var(--accent); stroke-width: 1.5; stroke-dasharray: 5 3; }
  svg .onscreen { fill: #dfe8f2; }
  svg .plbl.sm.onscreen { fill: #a9b8c8; }
  .bar .seg + .seg { margin-left: 8px; }
  .boardname { font-size: 13px; color: var(--muted); margin: 0 0 10px; }
  table.link { border-collapse: collapse; font-size: 14px; margin-top: 8px; }
  table.link th, table.link td { text-align: left; padding: 5px 14px 5px 0; border-bottom: 1px solid var(--line); }
  table.link th { font-weight: 600; color: var(--muted); font-size: 13px; }
  table.link td b { font-family: var(--f-mono); font-weight: 500; }
  .tablewrap { overflow-x: auto; }
  h3 { font-size: 15px; margin: 14px 0 0; }
  svg .pinlbl, svg.backview .plbl { paint-order: stroke; stroke: var(--pcb); stroke-width: 3px; stroke-linejoin: round; }
"""

NETCOL = {"GND": "gnd", "5V": "5v", "VIN": "5v", "SDA": "sda", "SCL": "scl", "SW": "sig", "DT": "sig", "CLK": "sig", "BACK": "sig"}
WHAT = {"GND": "ground", "5V": "5 V supply", "SDA": "I²C data (Nano A4)", "SCL": "I²C clock (Nano A5)",
        "SW": "knob press (Nano D4)", "DT": "knob DT (Nano D3)", "CLK": "knob CLK (Nano D2)", "BACK": "Back button (Nano D5)"}


def conn_list(items, kind):
    lis = []
    for it in items:
        if kind == "bare":
            pts, (holes, text) = it
            col = "var(--bare)"
        elif kind == "ins":
            net, pts, (holes, text) = it
            col = f"var(--n-{net})"
        else:
            net, pts, text = it
            col = f"var(--n-{net})"
            lis.append(f'<li><span class="sw" style="background:{col}"></span>{esc(text)}</li>')
            continue
        lis.append(f'<li><span class="sw" style="background:{col}"></span><b>{esc(holes)}</b> {esc(text)}</li>')
    return '<ul class="conn">' + "\n".join(lis) + "</ul>"


main_hole = {s: h for h, s, _ in FRONT_LINK_MAIN}
front_hole = {s: h for h, s, _ in FRONT_LINK_FRONT}
order = ["GND", "5V", "SDA", "SCL", "CLK", "DT", "SW", "BACK"]
link_rows = "\n".join(
    f'<tr><td><span class="sw" style="background:var(--n-{NETCOL[s]})"></span> {s}</td><td>{WHAT[s]}</td>'
    f'<td><b>{main_hole[s]}</b></td><td><b>{front_hole[s]}</b></td></tr>' for s in order)
sensor_rows = "\n".join(
    f'<tr><td><span class="sw" style="background:var(--n-{n})"></span> {s}</td><td><b>{h}</b></td><td>{s}</td></tr>'
    for h, s, n in SENSOR_LINK)

def views(b):
    return (f'<div class="scroll" id="view-{b.key}-front"{" hidden" if b.key != "main" else ""}>{render(b, "front")}</div>\n'
            f'<div class="scroll" id="view-{b.key}-back" hidden>{render(b, "back")}</div>')

page = f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>Humidistat Perfboards (two boards)</title>
<meta name="claude:viewport-fit-sides" content="cover">
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=IBM+Plex+Sans:wght@400;600;700&family=IBM+Plex+Mono:wght@500&display=swap">
<style>
{css}
</style>
</head>
<body>
<main>
  <header>
    <h1>Humidistat perfboards: two-board build</h1>
    <p class="sub">Nano build split in two. The <b>main board</b> holds the Nano, the MOSFET module, the diode and both screw terminals. The <b>front-panel board</b> holds the screen, the knob and the Back button. Eight loose wires join the boards, and the humidity sensor hangs off a 4-wire lead. Pins and firmware are unchanged.</p>
    <div class="facts">
      <span>Main board <b>5 × 7 cm</b> (24 × 18 holes)</span>
      <span>Front panel <b>4 × 6 cm</b> (20 × 14 holes)</span>
      <span><b>8</b> wires between the boards</span>
      <span><b>4</b> wires to the sensor</span>
    </div>
  </header>

  <section class="card" aria-labelledby="board-h">
    <div class="bar">
      <h2 id="board-h" style="margin:0">Board layout</h2>
      <div>
        <div class="seg" role="group" aria-label="Board">
          <button type="button" id="btn-main" aria-pressed="true">Main board</button>
          <button type="button" id="btn-front-panel" aria-pressed="false">Front panel</button>
        </div>
        <div class="seg" role="group" aria-label="Board side">
          <button type="button" id="btn-front" aria-pressed="true">Parts side</button>
          <button type="button" id="btn-back" aria-pressed="false">Solder side</button>
        </div>
      </div>
    </div>
    <p class="boardname" id="name-main">Main board · 5 × 7 cm · columns 1–24, rows A–R</p>
    <p class="boardname" id="name-front" hidden>Front-panel board · 4 × 6 cm · columns 1–20, rows A–N · the parts side faces out of the box</p>
    <p class="hint" id="hint-front">This is the parts side. Use it to place the parts. The faint lines are the wiring on the back.</p>
    <p class="hint" id="hint-back" hidden>This is the solder side, mirrored, exactly as you see it when you flip the board over. Columns run right to left here. Dashed outlines show where the parts sit on the other side.</p>
    {views(M)}
    {views(F)}
    <div class="legend">
      <span><i class="bare"></i>bare solder trail</span>
      <span><i style="background:var(--n-12v)"></i>12 V</span>
      <span><i style="background:var(--n-5v)"></i>5 V</span>
      <span><i style="background:var(--n-gnd)"></i>GND</span>
      <span><i style="background:var(--n-sda)"></i>SDA</span>
      <span><i style="background:var(--n-scl)"></i>SCL</span>
      <span><i style="background:var(--n-sig)"></i>knob and button</span>
      <span><i style="background:var(--n-d7)"></i>D7 valve signal</span>
      <span><i style="background:var(--n-valve)"></i>valve coil</span>
      <span><i class="fly"></i>wire from the MOSFET module (parts side)</span>
      <span><i style="background:none;border:1.5px dashed var(--accent);height:10px;width:22px;border-radius:4px"></i>holes for wires to the other board or the sensor</span>
    </div>
  </section>

  <section aria-labelledby="check-h">
    <h2 id="check-h">Check before you solder</h2>
    <div class="note"><p><b>Hole count.</b> The drawings assume the usual double-sided prototype boards: 5 × 7 cm has 18 × 24 holes and 4 × 6 cm has 14 × 20 holes, with no power rails. Count one long edge of each board before you start. If yours differ, the drawings need redoing before you solder.</p></div>
    <div class="note"><p><b>Dry fit.</b> Set every part on its board before soldering anything. Module sizes vary between sellers.</p></div>
    <div class="note"><p><b>Rotary encoder.</b> It's a bare encoder, not a KY-040 board. The row of three pins (A, GND, B) goes in G14–G16 with the middle pin (GND) on G15. The two switch pins go in D14 and D16. Bend the two wide metal tabs flat so they clear the board. The firmware's built-in pull-ups do the job of the KY-040's resistors, so nothing else is needed. If turning the knob clockwise moves the wrong way on the screen, swap the CLK and DT wires (or set <code>ENCODER_REVERSE</code> in <code>Config.h</code>).</p></div>
    <div class="note"><p><b>Nano orientation.</b> USB faces the left edge of the main board with the parts side up, so D12 … TX1 is row C and D13 … VIN is row I. Check that VIN lands on I15 before you solder.</p></div>
  </section>

  <section class="card" aria-labelledby="link-h">
    <h2 id="link-h">Wires between the boards</h2>
    <p>For now each wire is soldered straight into both boards. Match the signal name, not the position: the order along the row is different on each board. Leave enough slack to open the box. Thread each wire through a spare hole before soldering it so a tug doesn't pull on the joint.</p>
    <div class="tablewrap"><table class="link">
      <thead><tr><th>Signal</th><th>What it carries</th><th>Main board</th><th>Front panel</th></tr></thead>
      <tbody>
{link_rows}
      </tbody>
    </table></div>
    <h3>Sensor lead</h3>
    <p>The AHT20+BMP280 board sits at the end of a 4-wire lead, wherever you want to measure. Holes D19–G19 are in the same order as the pins on the sensor board.</p>
    <div class="tablewrap"><table class="link">
      <thead><tr><th>Signal</th><th>Main board</th><th>Sensor pin</th></tr></thead>
      <tbody>
{sensor_rows}
      </tbody>
    </table></div>
  </section>

  <section aria-labelledby="build-h">
    <h2 id="build-h">Build order</h2>
    <h3>Main board</h3>
    <ol class="steps">
      <li><b>Nano headers.</b> Solder female headers on rows C and I, columns 1–15, so the Nano can be swapped.</li>
      <li><b>Terminals and diode.</b> Fit the two screw terminals on column 24 with their openings facing the right edge: valve on L24 and N24, 12 V on P24 and R24. Stand the diode upright with the stripe end in L22 and the plain end in N22.</li>
      <li><b>Bare trails on the back.</b> Make the {len(M.bare)} trails listed below. The long one along row R is the GND bus; tinned wire is easier than a solder bridge there.</li>
      <li><b>Insulated wires on the back.</b> Solder each one straight onto the pins at both ends. Four of them run under the Nano between its two rows of pins.</li>
      <li><b>MOSFET module.</b> Stick it to the board with double-sided foam tape, screw terminal on the left. Run its six wires through the holes on the parts side and solder them on the back.</li>
      <li><b>Test before plugging in the Nano.</b> With no power and a meter on continuity: +12 to GND should not beep, A15 (5V) to A12 (GND) should not beep, and the valve terminals should show the diode. Then power from 12 V without the Nano and check 0 V at A15. Fit the Nano.</li>
    </ol>
    <h3>Front-panel board</h3>
    <ol class="steps">
      <li><b>Screen.</b> Solder the OLED's header into A3–A6, screen facing out, header along the top.</li>
      <li><b>Encoder.</b> Bend its mounting tabs flat, push its five pins into D14, D16 and G14–G16, shaft facing out, and solder. The threaded collar goes through the front wall of the box and its nut holds the encoder, which takes the force of pushing and turning off the solder joints.</li>
      <li><b>Back button.</b> Fit it on J14, J16, L14 and L16. Only the diagonal legs J16 and L14 get wired, so its orientation doesn't matter.</li>
      <li><b>Bare trail on the back.</b> Join G15, D15 and D16 with one short trail under the encoder. D15 must not touch D14.</li>
      <li><b>Insulated wires on the back.</b> Make the {len(F.ins)} wires listed below. None of them cross.</li>
      <li><b>Wires to the main board.</b> Push each one in from the back and solder it, so the wires leave the back of the panel into the box.</li>
    </ol>
  </section>

  <section class="cols" aria-label="Main board connection lists">
    <div class="card">
      <h2>Main board: bare trails (back)</h2>
      {conn_list(M.bare, "bare")}
    </div>
    <div class="card">
      <h2>Main board: insulated wires (back)</h2>
      {conn_list(M.ins, "ins")}
      <h2 style="margin-top:16px">MOSFET module wires (parts side)</h2>
      {conn_list(M.fly, "fly")}
    </div>
  </section>

  <section class="cols" aria-label="Front-panel connection lists">
    <div class="card">
      <h2>Front panel: bare trails (back)</h2>
      {conn_list(F.bare, "bare")}
    </div>
    <div class="card">
      <h2>Front panel: insulated wires (back)</h2>
      {conn_list(F.ins, "ins")}
    </div>
  </section>

  <section aria-labelledby="why-h">
    <h2 id="why-h">Why it's laid out this way</h2>
    <ul class="steps" style="padding-left:20px;display:grid;gap:8px;margin:0">
      <li><b>Board sizes.</b> The front panel can't go smaller than 4 × 6 cm: the screen alone is nearly 28 mm tall, so a 3 × 7 cm board leaves no row for the eight wires. The main board fits on 5 × 7 cm; the 7 × 9 cm board stays spare.</li>
      <li>The Nano's USB sits on the main board's left edge and both screw terminals on its right edge, so all three can be reached through the box wall.</li>
      <li>Back, SW, DT, CLK and GND on row A sit straight above Nano D5, D4, D3, D2 and GND, so those five joins are one short trail each.</li>
      <li>The sensor is on a lead, away from the Nano's regulator and the MOSFET, so their heat doesn't skew the humidity reading.</li>
      <li>All 12 V parts are on the right and bottom of the main board. No 12 V goes to the front panel.</li>
      <li>On the front panel the four screen wires drop straight down under the screen to the wire holes.</li>
    </ul>
  </section>
</main>

<script>
  (function () {{
    var state = {{ board: "main", side: "front" }};
    var bm = document.getElementById("btn-main"), bf = document.getElementById("btn-front-panel");
    var sf = document.getElementById("btn-front"), sb = document.getElementById("btn-back");
    function apply() {{
      ["main", "front"].forEach(function (b) {{
        ["front", "back"].forEach(function (s) {{
          document.getElementById("view-" + b + "-" + s).hidden = !(state.board === b && state.side === s);
        }});
        document.getElementById("name-" + b).hidden = state.board !== b;
      }});
      bm.setAttribute("aria-pressed", String(state.board === "main"));
      bf.setAttribute("aria-pressed", String(state.board === "front"));
      sf.setAttribute("aria-pressed", String(state.side === "front"));
      sb.setAttribute("aria-pressed", String(state.side === "back"));
      document.getElementById("hint-front").hidden = state.side !== "front";
      document.getElementById("hint-back").hidden = state.side !== "back";
      try {{ localStorage.setItem("perfboard2-state", JSON.stringify(state)); }} catch (e) {{}}
    }}
    bm.addEventListener("click", function () {{ state.board = "main"; apply(); }});
    bf.addEventListener("click", function () {{ state.board = "front"; apply(); }});
    sf.addEventListener("click", function () {{ state.side = "front"; apply(); }});
    sb.addEventListener("click", function () {{ state.side = "back"; apply(); }});
    try {{
      var saved = JSON.parse(localStorage.getItem("perfboard2-state") || "null");
      if (saved && (saved.board === "main" || saved.board === "front")) state.board = saved.board;
      if (saved && (saved.side === "front" || saved.side === "back")) state.side = saved.side;
    }} catch (e) {{}}
    var m = /^#(main|front)-(front|back)$/.exec(location.hash);
    if (m) {{ state.board = m[1]; state.side = m[2]; }}
    apply();
  }})();
</script>
</body>
</html>
"""
open(OUT, "w").write(page)
print("wrote", OUT)

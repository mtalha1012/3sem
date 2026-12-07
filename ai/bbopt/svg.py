from pathlib import Path
from xml.sax.saxutils import escape

from .board import BOTTOM_ROWS, COLUMNS, RAIL_ROWS, ROW_Y, TOP_ROWS, Hole, pin_hole, row_y
from .build import Build

# Distance between holes in pixels
PITCH = 14
MARGIN = 40
# Colours for signal wires, picked in turn
PALETTE = ["#1f77b4", "#2ca02c", "#9467bd", "#8c564b", "#e377c2", "#17becf", "#bcbd22", "#ff7f0e", "#7f7f7f", "#393b79"]
NET_COLOURS = {"VCC": "#d62728", "GND": "#222222"}


# Pixel position of a hole
def xy(h: Hole) -> tuple[float, float]:
    row, col = h
    return MARGIN + (col - 1) * PITCH, MARGIN + row_y(row) * PITCH


# Write a top view of the board as an SVG file
def write_svg(b: Build, path: Path) -> None:
    path.write_text(svg_text(b), encoding="utf-8")


# A top view of the board as SVG text
def svg_text(b: Build) -> str:
    p = b.placement
    w = b.wiring
    width = 2 * MARGIN + (COLUMNS - 1) * PITCH
    height = 2 * MARGIN + max(ROW_Y.values()) * PITCH + 60
    parts = []
    parts.append(f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
                 f'viewBox="0 0 {width} {height}" font-family="sans-serif">')
    parts.append(f'<title>{escape(b.spec.name)} breadboard</title>')
    # The board itself, drawn as a polygon so the only rectangles are chips
    x0, y0, x1, y1 = 10, 10, width - 10, MARGIN + max(ROW_Y.values()) * PITCH + 30
    parts.append(f'<polygon points="{x0},{y0} {x1},{y0} {x1},{y1} {x0},{y1}" fill="#f4f1e8" stroke="#bbb"/>')
    # Rail lines
    for row in RAIL_ROWS:
        colour = NET_COLOURS["VCC"] if "+" in row else "#1f3fbf"
        _, y = xy((row, 1))
        parts.append(f'<line x1="{MARGIN - 8}" y1="{y}" x2="{width - MARGIN + 8}" y2="{y}" '
                     f'stroke="{colour}" stroke-width="1" opacity="0.35"/>')
    # Every hole
    for row in list(RAIL_ROWS) + list(TOP_ROWS) + list(BOTTOM_ROWS):
        for col in range(1, COLUMNS + 1):
            x, y = xy((row, col))
            parts.append(f'<circle cx="{x}" cy="{y}" r="2" fill="#999"/>')
    # Column numbers every five columns
    for col in range(1, COLUMNS + 1, 5):
        x, _ = xy(("a", col))
        parts.append(f'<text x="{x}" y="{MARGIN - 18}" font-size="8" text-anchor="middle" fill="#777">{col}</text>')
    # Chips with their notch and part number
    for ci, chip in enumerate(p.chips):
        xa, ya = xy(pin_hole(chip.col, 14))
        xb, yb = xy(pin_hole(chip.col, 7))
        left, top = xa - 6, ya - 4
        cw, ch = xb - xa + 12, yb - ya + 8
        parts.append(f'<rect class="chip" x="{left}" y="{top}" width="{cw}" height="{ch}" rx="2" fill="#333"/>')
        parts.append(f'<circle cx="{left}" cy="{top + ch / 2}" r="4" fill="#f4f1e8"/>')
        parts.append(f'<text x="{left + cw / 2}" y="{top + ch / 2 + 4}" font-size="10" text-anchor="middle" '
                     f'fill="#fff">{escape(chip.part)} #{ci + 1}</text>')
    # Wires coloured by net
    colours = dict(NET_COLOURS)
    for x in w.wires:
        if x.net not in colours:
            colours[x.net] = PALETTE[(len(colours) - 2) % len(PALETTE)]
        points = " ".join(f"{px},{py}" for px, py in (xy(h) for h in x.path))
        parts.append(f'<polyline class="wire" points="{points}" fill="none" stroke="{colours[x.net]}" '
                     f'stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round" opacity="0.85">'
                     f'<title>{escape(x.net)}</title></polyline>')
    # Switches as triangles and LEDs as filled circles
    for name in b.spec.inputs:
        x, y = xy(w.io_hole[name])
        parts.append(f'<polygon points="{x},{y - 7} {x - 6},{y + 4} {x + 6},{y + 4}" fill="#f0b400" stroke="#333"/>')
        parts.append(f'<text x="{x}" y="{y - 10}" font-size="10" text-anchor="middle">{escape(name)}</text>')
    for name in b.spec.outputs:
        x, y = xy(w.io_hole[name])
        parts.append(f'<circle cx="{x}" cy="{y}" r="5" fill="#e8312f" stroke="#333"/>')
        parts.append(f'<text x="{x}" y="{y - 9}" font-size="10" text-anchor="middle">{escape(name)}</text>')
    # Legend under the board
    lx = MARGIN
    ly = y1 + 20
    status = "verified" if b.verified else "NOT verified"
    parts.append(f'<text x="{lx}" y="{ly}" font-size="11">{escape(b.spec.name)}, {len(p.chips)} chips, '
                 f'{len(w.wires)} wires, {b.cost.total:.2f} PKR, {status}</text>')
    lx = MARGIN + 340
    for net, colour in colours.items():
        parts.append(f'<line x1="{lx}" y1="{ly - 4}" x2="{lx + 14}" y2="{ly - 4}" stroke="{colour}" stroke-width="3"/>')
        parts.append(f'<text x="{lx + 18}" y="{ly}" font-size="10">{escape(net)}</text>')
        lx += 30 + 7 * len(net)
    parts.append("</svg>")
    return "\n".join(parts) + "\n"

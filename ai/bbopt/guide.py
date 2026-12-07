from pathlib import Path

from .board import hole_name, pin_hole
from .build import Build
from .wire import signal_names, wire_length

# Note printed wherever expected cost is used
ASSUMPTION_NOTE = "Failure probabilities and repair cost are our own assumptions, not measured values."


# Describe what one chip slot does, like n5 is A XOR B
def slot_text(b: Build, gi: int) -> str:
    c = b.circuit
    names = signal_names(c, b.spec)
    g = c.gates[gi]
    out = names[c.n_inputs + gi]
    if g.kind == "NOT":
        return f"{out} = NOT {names[g.a]}"
    return f"{out} = {names[g.a]} {g.kind} {names[g.b]}"


# Write the step by step wiring guide
def write_guide(b: Build, path: Path) -> None:
    path.write_text(guide_text(b), encoding="utf-8")


# The step by step wiring guide as text
def guide_text(b: Build) -> str:
    c = b.circuit
    p = b.placement
    w = b.wiring
    cat_parts = {}
    names = signal_names(c, b.spec)
    lines = [f"Wiring guide for {b.spec.name}", ""]
    lines.append(f"Verified: {'yes' if b.verified else 'NO'}")
    for problem in b.problems:
        lines.append(f"  problem: {problem}")
    lines.append(f"Chips: {len(p.chips)}, wires: {len(w.wires)}, total wire length: "
                 f"{sum(wire_length(x) for x in w.wires)} holes")
    lines.append(f"Cost: {b.cost.total:.2f} PKR (chips {b.cost.chips:.2f}, wires {b.cost.wires:.2f}, risk {b.cost.risk:.2f})")
    if b.cost.risk:
        lines.append(ASSUMPTION_NOTE)
    lines.append("")
    steps = []
    steps.append("Join the top outer rail to the bottom outer rail, and the top inner rail to the bottom inner rail, at the right edge of the board. The outer rails are the plus rails and the inner rails next to the chips are the minus rails.")
    steps.append("Connect the 5 V supply to an outer rail and 0 V to an inner rail. Do not switch it on yet. The red and blue lines printed on the board do not matter.")
    for ci, chip in sorted(enumerate(p.chips), key=lambda item: item[1].col):
        steps.append(f"Chip {ci + 1}: push a {chip.part} across the centre gap with the notch to the left, "
                     f"pin 1 in hole {hole_name(pin_hole(chip.col, 1))} and pin 14 in hole {hole_name(pin_hole(chip.col, 14))}.")
        cat_parts[ci] = chip.part
    for x in w.wires:
        if x.net in ("VCC", "GND"):
            steps.append(f"Power wire ({x.net}): from {hole_name(x.a)} to {hole_name(x.b)}.")
    for x in w.wires:
        if x.net not in ("VCC", "GND"):
            steps.append(f"Signal wire ({x.net}): from {hole_name(x.a)} to {hole_name(x.b)}, "
                         f"length {wire_length(x)}.")
    for name in b.spec.inputs:
        steps.append(f"Switch {name}: plug its output lead into hole {hole_name(w.io_hole[name])}. "
                     f"Up gives 1 (5 V), down gives 0 (0 V).")
    for name in b.spec.outputs:
        steps.append(f"LED {name}: plug the long lead into hole {hole_name(w.io_hole[name])} and the short lead "
                     f"through a 330 ohm resistor to a minus rail.")
    steps.append("Switch the supply on and test every row of the truth table with the switches.")
    for k, text in enumerate(steps, 1):
        lines.append(f"{k:3}. {text}")
    lines.append("")
    lines.append("What each chip slot does")
    for gi, (ci, si) in sorted(p.slot_of.items(), key=lambda item: item[1]):
        morph = " (used as NOT)" if gi in p.morphed else ""
        lines.append(f"  chip {ci + 1} ({cat_parts[ci]}) slot {si + 1}{morph}: {slot_text(b, gi)}")
    inside = [sid for sid in range(c.n_inputs, c.n_inputs + len(c.gates)) if names[sid] == f"n{sid}"]
    if inside:
        lines.append("Signals named n and a number are inside the circuit and have no LED.")
    lines.append("Unused gate inputs are wired to GND.")
    return "\n".join(lines) + "\n"

from dataclasses import dataclass, field
from itertools import permutations

from .board import COLUMNS, Hole, Strip, hole_distance, pin_hole, strip_of
from .model import CONST0, CONST1, Catalog, Circuit, Spec
from .netlist import MORPH_KINDS, chip_bill


# One chip on the board
@dataclass
class PlacedChip:
    part: str
    # Column of pin 1
    col: int


# Where everything sits on the board
@dataclass
class Placement:
    chips: list[PlacedChip]
    # Gate index to chip index and slot index
    slot_of: dict[int, tuple[int, int]]
    # NOT gates that sit on a NAND, NOR or XOR slot
    morphed: set[int] = field(default_factory=set)
    # Every input and output name to the strip its switch or LED plugs into
    io_strip: dict[str, Strip] = field(default_factory=dict)
    # Gates whose two input pins are swapped, every two input gate gives the same answer either way
    swapped: set[int] = field(default_factory=set)


# Raised when the circuit needs more chips than fit on one board
class BoardFullError(Exception):
    pass


# Column of the first chip, after the switch columns and one empty column
def first_chip_col(spec: Spec) -> int:
    return spec.n + 2


# How many chips fit between the switches and the LEDs, with two empty columns between chips
def board_capacity(spec: Spec) -> int:
    room = COLUMNS - len(spec.outputs) - 1 - (first_chip_col(spec) + 6)
    if room < 0:
        return 0
    return room // 9 + 1


# The columns chips use, two empty columns apart
def chip_columns(spec: Spec, count: int) -> list[int]:
    start = first_chip_col(spec)
    return [start + 9 * k for k in range(count)]


# Default strip for each switch and LED, switches on the left and LEDs on the right
def default_io(spec: Spec) -> dict[str, Strip]:
    io = {}
    for i, name in enumerate(spec.inputs):
        io[name] = (i + 1, "top")
    first_led = COLUMNS - len(spec.outputs) + 1
    for j, name in enumerate(spec.outputs):
        io[name] = (first_led + j, "top")
    return io


# The net on every used chip pin, a signal id or VCC or GND
# Unused gate inputs are tied to GND and unused gate outputs are left out
def pin_nets(c: Circuit, p: Placement, cat: Catalog) -> dict[tuple[int, int], object]:
    nets: dict[tuple[int, int], object] = {}
    for ci, chip in enumerate(p.chips):
        nets[(ci, 14)] = "VCC"
        nets[(ci, 7)] = "GND"
        for slot in cat.chips[chip.part].slots:
            for pin in slot.inputs:
                nets[(ci, pin)] = "GND"
    for gi, (ci, si) in p.slot_of.items():
        gate = c.gates[gi]
        chip = cat.chips[p.chips[ci].part]
        slot = chip.slots[si]
        nets[(ci, slot.output)] = c.n_inputs + gi
        if len(slot.inputs) == 1:
            nets[(ci, slot.inputs[0])] = gate.a
        elif gate.kind == "NOT" and chip.kind == "XOR":
            # A XOR with one input on VCC works as a NOT
            first, second = swap_pins(slot.inputs, gi in p.swapped)
            nets[(ci, first)] = gate.a
            nets[(ci, second)] = "VCC"
        elif gate.kind == "NOT":
            # A NAND or NOR with both inputs joined works as a NOT
            nets[(ci, slot.inputs[0])] = gate.a
            nets[(ci, slot.inputs[1])] = gate.a
        else:
            first, second = swap_pins(slot.inputs, gi in p.swapped)
            nets[(ci, first)] = gate.a
            nets[(ci, second)] = gate.b
    return nets


# The two input pins of a slot, the other way round when the gate is swapped
def swap_pins(inputs: tuple, swapped: bool) -> tuple:
    if swapped:
        return inputs[1], inputs[0]
    return inputs[0], inputs[1]


# The signals a gate touches, its inputs and its output
def gate_signals(c: Circuit, gi: int) -> set[int]:
    g = c.gates[gi]
    signals = {g.a, c.n_inputs + gi}
    if g.b is not None:
        signals.add(g.b)
    return signals


# Every legal chip slot for each gate
def slot_domains(c: Circuit, chips: list[PlacedChip], cat: Catalog, morph: bool) -> dict[int, list]:
    domains = {}
    for gi, gate in enumerate(c.gates):
        values = []
        for ci, chip in enumerate(chips):
            ct = cat.chips[chip.part]
            fits = ct.kind == gate.kind
            if gate.kind == "NOT" and morph and ct.kind in MORPH_KINDS:
                fits = True
            if fits:
                values.extend((ci, si) for si in range(len(ct.slots)))
        domains[gi] = values
    return domains


# Backtracking search with MRV and forward checking that gives each gate its own slot
class SlotSearch:
    def __init__(self, c: Circuit, chips: list[PlacedChip], cat: Catalog, morph: bool, strip_aware: bool):
        self.c = c
        self.chips = chips
        self.cat = cat
        self.strip_aware = strip_aware
        self.domains = slot_domains(c, chips, cat, morph)
        self.assigned: dict[int, tuple[int, int]] = {}
        self.nodes = 0
        self.backtracks = 0

    # Pick the unassigned gate with the fewest values left
    def pick_gate(self) -> int:
        free = [g for g in self.domains if g not in self.assigned]
        return min(free, key=lambda g: (len(self.domains[g]), g))

    # How many gates on this chip share a signal with the gate
    def neighbours_on_chip(self, gi: int, ci: int) -> int:
        mine = gate_signals(self.c, gi)
        count = 0
        for other, (oc, _) in self.assigned.items():
            if oc == ci and mine & gate_signals(self.c, other):
                count += 1
        return count

    # Order the values to try, real slots before morphed ones
    def ordered_values(self, gi: int) -> list[tuple[int, int]]:
        gate = self.c.gates[gi]

        # Smaller keys are tried first
        def key(value):
            ci, si = value
            morphed = self.cat.chips[self.chips[ci].part].kind != gate.kind
            near = -self.neighbours_on_chip(gi, ci) if self.strip_aware else 0
            return (near, morphed, ci, si)

        return sorted(self.domains[gi], key=key)

    # Try to assign every gate, true when it worked
    def solve(self) -> bool:
        if len(self.assigned) == len(self.domains):
            return True
        gi = self.pick_gate()
        for value in self.ordered_values(gi):
            self.nodes += 1
            self.assigned[gi] = value
            # Forward checking, no other gate may use this slot now
            removed = []
            dead_end = False
            for other, values in self.domains.items():
                if other in self.assigned or value not in values:
                    continue
                values.remove(value)
                removed.append(other)
                if not values:
                    dead_end = True
            if not dead_end and self.solve():
                return True
            # Undo and try the next value
            for other in removed:
                self.domains[other].append(value)
            del self.assigned[gi]
            self.backtracks += 1
        return False


# Holes of every pin on each net, for a given chip order
def net_holes(nets: dict[tuple[int, int], object], cols: list[int]) -> dict[object, list[Hole]]:
    holes: dict[object, list[Hole]] = {}
    for (ci, pin), net in nets.items():
        holes.setdefault(net, []).append(pin_hole(cols[ci], pin))
    return holes


# Total distance from the first hole of each signal to its other holes
def layout_score(nets, cols: list[int]) -> int:
    total = 0
    for net, holes in net_holes(nets, cols).items():
        if net in ("VCC", "GND"):
            continue
        holes = sorted(holes, key=lambda h: h[1])
        first = holes[0]
        total += sum(hole_distance(first, h) for h in holes[1:])
    return total


# Pick the order of chips that keeps each signal short
def best_chip_order(nets, count: int, cols: list[int]) -> list[int]:
    if count <= 1:
        return list(range(count))
    if count <= 6:
        best = None
        best_score = None
        for order in permutations(range(count)):
            placed = [0] * count
            for pos, ci in enumerate(order):
                placed[ci] = cols[pos]
            score = layout_score(nets, placed)
            if best_score is None or score < best_score:
                best, best_score = order, score
        return list(best)
    # Too many orders to try, so chain chips that share the most signals
    signals: dict[int, set] = {ci: set() for ci in range(count)}
    for (ci, _), net in nets.items():
        if net not in ("VCC", "GND"):
            signals[ci].add(net)
    order = [max(range(count), key=lambda ci: len(signals[ci]))]
    while len(order) < count:
        last = order[-1]
        rest = [ci for ci in range(count) if ci not in order]
        order.append(max(rest, key=lambda ci: (len(signals[ci] & signals[last]), -ci)))
    return order


# Plug each switch and LED into the strip of a pin on its signal when we can
def attach_io(c: Circuit, spec: Spec, p: Placement, cat: Catalog, strip_aware: bool) -> dict[str, Strip]:
    io = default_io(spec)
    if not strip_aware:
        return io
    nets = pin_nets(c, p, cat)
    # Find the leftmost pin of each net
    first_pin: dict[object, Hole] = {}
    for (ci, pin), net in nets.items():
        hole = pin_hole(p.chips[ci].col, pin)
        if net not in first_pin or hole[1] < first_pin[net][1]:
            first_pin[net] = hole
    for i, name in enumerate(spec.inputs):
        if i in first_pin:
            io[name] = strip_of(first_pin[i])
    for name in spec.outputs:
        sid = c.outputs[name]
        if sid in (CONST0, CONST1):
            continue
        if sid < c.n_inputs:
            io[name] = io[spec.inputs[sid]]
        elif sid in first_pin:
            io[name] = strip_of(first_pin[sid])
    return io


# Put every gate into a chip slot and every chip on the board
def place(c: Circuit, spec: Spec, cat: Catalog, morph: bool = True,
          strip_aware: bool = True, stats: dict | None = None) -> Placement:
    bill = chip_bill(c.gates, cat, morph)
    count = sum(bill.values())
    room = board_capacity(spec)
    if count > room:
        raise BoardFullError(f"the circuit needs {count} chips but only {room} chips fit on one board")
    chips = [PlacedChip(part, 0) for part in sorted(bill) for _ in range(bill[part])]
    search = SlotSearch(c, chips, cat, morph, strip_aware)
    if not search.solve():
        raise BoardFullError("no slot assignment exists for these chips")
    if stats is not None:
        stats["nodes"] = search.nodes
        stats["backtracks"] = search.backtracks
    cols = chip_columns(spec, count)
    p = Placement(chips, dict(search.assigned))
    p.morphed = {gi for gi, (ci, _) in p.slot_of.items() if cat.chips[chips[ci].part].kind != c.gates[gi].kind}
    if strip_aware:
        order = best_chip_order(pin_nets(c, p, cat), count, cols)
    else:
        order = list(range(count))
    for pos, ci in enumerate(order):
        chips[ci].col = cols[pos]
    p.io_strip = attach_io(c, spec, p, cat, strip_aware)
    return p

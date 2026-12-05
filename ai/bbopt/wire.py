import heapq
from dataclasses import dataclass, field

from .board import (
    BOTTOM_ROWS, COLUMNS, GND_STRIP, ROWS_IN_ORDER, TOP_ROWS, VCC_STRIP,
    Hole, Strip, hole_distance, is_rail, pin_hole, strip_holes, strip_of,
)
from .dsu import DSU
from .model import CONST0, CONST1, Catalog, Circuit, Spec
from .place import Placement, pin_nets

# Holes in one strip
STRIP_SIZE = 5


# One jumper wire
@dataclass
class Wire:
    a: Hole
    b: Hole
    # Holes the wire runs over, both ends included
    path: list[Hole]
    # Signal name, or VCC or GND
    net: str


# Every wire on the board, and how full each strip is
@dataclass
class Wiring:
    wires: list[Wire]
    # Holes used in each strip by pins, wire ends, switches and LEDs
    used: dict[Strip, int]
    # The hole each switch and LED lead plugs into
    io_hole: dict[str, Hole] = field(default_factory=dict)


# Length of a wire in holes, crossing the centre gap counts 2
def wire_length(w: Wire) -> int:
    return sum(hole_distance(a, b) for a, b in zip(w.path, w.path[1:]))


# Readable name for each signal, input names, output names, or n followed by the signal id
def signal_names(c: Circuit, spec: Spec) -> dict[object, str]:
    names: dict[object, str] = {"VCC": "VCC", "GND": "GND"}
    for i, name in enumerate(spec.inputs):
        names[i] = name
    for out in spec.outputs:
        sid = c.outputs[out]
        if sid >= c.n_inputs and sid not in names:
            names[sid] = out
    for gi in range(len(c.gates)):
        names.setdefault(c.n_inputs + gi, f"n{c.n_inputs + gi}")
    return names


# The net key of each output LED, a signal id or a rail
def output_net(c: Circuit, out: str) -> object:
    sid = c.outputs[out]
    if sid == CONST0:
        return "GND"
    if sid == CONST1:
        return "VCC"
    return sid


# Every net with the strips it must join, keyed by net name
def nets(c: Circuit, spec: Spec, p: Placement, cat: Catalog) -> dict[str, list[Strip]]:
    names = signal_names(c, spec)
    by_key: dict[object, list[Strip]] = {"VCC": [VCC_STRIP], "GND": [GND_STRIP]}
    for (ci, pin), key in sorted(pin_nets(c, p, cat).items(), key=lambda item: item[0]):
        by_key.setdefault(key, []).append(strip_of(pin_hole(p.chips[ci].col, pin)))
    for i, name in enumerate(spec.inputs):
        by_key.setdefault(i, []).append(p.io_strip[name])
    for out in spec.outputs:
        by_key.setdefault(output_net(c, out), []).append(p.io_strip[out])
    result = {}
    for key, strips in by_key.items():
        unique = list(dict.fromkeys(strips))
        if key in ("VCC", "GND") and len(unique) == 1:
            continue
        result[names[key]] = unique
    return result


# Tracks which holes are taken while we wire
class Board:
    def __init__(self):
        self.taken: set[Hole] = set()
        self.used: dict[Strip, int] = {}

    # Mark a hole as taken
    def take(self, h: Hole) -> None:
        self.taken.add(h)
        s = strip_of(h)
        if not is_rail(s):
            self.used[s] = self.used.get(s, 0) + 1

    # Free holes left in a strip, rails never run out
    def room(self, s: Strip) -> int:
        if is_rail(s):
            return COLUMNS
        return STRIP_SIZE - self.used.get(s, 0)

    # The free hole of a strip closest to a target hole
    def free_hole_near(self, s: Strip, target: Hole) -> Hole:
        free = [h for h in strip_holes(s) if h not in self.taken]
        if not free:
            raise RuntimeError(f"strip {s} has no free hole")
        return min(free, key=lambda h: (hole_distance(h, target), h))

    # The free hole farthest from the centre gap, where a switch or LED lead goes
    def outer_hole(self, s: Strip) -> Hole:
        col, half = s
        rows = TOP_ROWS if half == "top" else BOTTOM_ROWS[::-1]
        for r in rows:
            if (r, col) not in self.taken:
                return (r, col)
        raise RuntimeError(f"strip {s} has no room for a switch or LED")


# The centre hole of a strip, used to measure how far apart strips are
def strip_centre(s: Strip, near: Hole) -> Hole:
    if is_rail(s):
        rows = ("T+", "B+") if s == VCC_STRIP else ("T-", "B-")
        return min(((r, near[1]) for r in rows), key=lambda h: hole_distance(h, near))
    col, half = s
    return ("c", col) if half == "top" else ("h", col)


# Distance between two strips through their closest holes
def strip_distance(s: Strip, t: Strip) -> int:
    if is_rail(s):
        s, t = t, s
    a = strip_centre(s, ("c", 1))
    return hole_distance(a, strip_centre(t, a))


# An empty strip near a hole, used as a junction when strips are full
def junction_strip(board: Board, near: Hole) -> Strip:
    options = []
    for col in range(1, COLUMNS + 1):
        for half in ("top", "bottom"):
            s = (col, half)
            if board.used.get(s, 0) == 0:
                options.append(s)
    if not options:
        raise RuntimeError("no empty strip left for a junction")
    return min(options, key=lambda s: (hole_distance(strip_centre(s, near), near), s))


# Add one wire between two strips, taking a free hole in each
def add_wire(board: Board, wires: list[Wire], s: Strip, t: Strip, net: str) -> None:
    a = board.free_hole_near(s, strip_centre(t, strip_centre(s, ("c", 1))))
    b = board.free_hole_near(t, a)
    a = board.free_hole_near(s, b)
    board.take(a)
    board.take(b)
    wires.append(Wire(a, b, [a, b], net))


# Join the strips of one signal with Kruskal and a capacity check on each strip
def connect_net(board: Board, wires: list[Wire], name: str, strips: list[Strip]) -> None:
    dsu = DSU()
    members = list(strips)
    for s in members:
        dsu.find(s)
    groups_before = None
    while True:
        edges = []
        for i, s in enumerate(members):
            for t in members[i + 1:]:
                heapq.heappush(edges, (strip_distance(s, t), s, t))
        while edges:
            _, s, t = heapq.heappop(edges)
            if dsu.find(s) == dsu.find(t):
                continue
            # A strip with no free hole cannot take another wire
            if board.room(s) < 1 or board.room(t) < 1:
                continue
            add_wire(board, wires, s, t, name)
            dsu.union(s, t)
        groups = {dsu.find(s) for s in strips}
        if len(groups) == 1:
            return
        # The last junction did not help, so the net cannot be joined
        if groups_before is not None and len(groups) >= groups_before:
            raise RuntimeError(f"net {name} cannot be joined, its strips are full")
        groups_before = len(groups)
        # Some strips are full, so add an empty strip as a junction
        junction = junction_strip(board, strip_centre(strips[0], ("c", 1)))
        members.append(junction)
        dsu.find(junction)


# Wire every power pin and tie straight to the nearest rail hole
def connect_power(board: Board, wires: list[Wire], name: str, strips: list[Strip]) -> None:
    rail = VCC_STRIP if name == "VCC" else GND_STRIP
    for s in strips:
        if is_rail(s):
            continue
        if board.room(s) < 1:
            raise RuntimeError(f"strip {s} has no room for a {name} wire")
        a = board.free_hole_near(s, strip_centre(rail, strip_centre(s, ("c", 1))))
        b = board.free_hole_near(rail, a)
        board.take(a)
        board.take(b)
        wires.append(Wire(a, b, [a, b], name))


# The holes next to a hole, with the cost of each step
def neighbours(h: Hole):
    row, col = h
    k = ROWS_IN_ORDER.index(row)
    steps = []
    if k > 0:
        steps.append((ROWS_IN_ORDER[k - 1], col))
    if k + 1 < len(ROWS_IN_ORDER):
        steps.append((ROWS_IN_ORDER[k + 1], col))
    if col > 1:
        steps.append((row, col - 1))
    if col < COLUMNS:
        steps.append((row, col + 1))
    return steps


# A star search for a path over free holes between two wire ends
def route_path(a: Hole, b: Hole, blocked: set[Hole]) -> list[Hole] | None:
    frontier = [(hole_distance(a, b), 0, a)]
    came_from = {a: None}
    best_g = {a: 0}
    while frontier:
        _, g, h = heapq.heappop(frontier)
        if h == b:
            path = []
            while h is not None:
                path.append(h)
                h = came_from[h]
            return path[::-1]
        if g > best_g[h]:
            continue
        for nxt in neighbours(h):
            if nxt in blocked and nxt != b:
                continue
            ng = g + hole_distance(h, nxt)
            if ng < best_g.get(nxt, ng + 1):
                best_g[nxt] = ng
                came_from[nxt] = h
                heapq.heappush(frontier, (ng + hole_distance(nxt, b), ng, nxt))
    return None


# Wire the whole board
def wire(c: Circuit, spec: Spec, p: Placement, cat: Catalog, route: bool = True) -> Wiring:
    board = Board()
    # Every chip pin takes its hole
    for chip in p.chips:
        for pin in range(1, 15):
            board.take(pin_hole(chip.col, pin))
    # Each switch and LED lead takes the outer free hole of its strip
    io_hole = {}
    for name in spec.inputs + spec.outputs:
        h = board.outer_hole(p.io_strip[name])
        board.take(h)
        io_hole[name] = h
    wires: list[Wire] = []
    all_nets = nets(c, spec, p, cat)
    for name in ("VCC", "GND"):
        if name in all_nets:
            connect_power(board, wires, name, all_nets[name])
    for name in sorted(n for n in all_nets if n not in ("VCC", "GND")):
        connect_net(board, wires, name, all_nets[name])
    if route:
        for w in wires:
            path = route_path(w.a, w.b, board.taken)
            if path is not None:
                w.path = path
    return Wiring(wires, dict(board.used), io_hole)

import heapq
import os
import random
import time
from dataclasses import dataclass, field
from functools import lru_cache

from .board import (
    BOTTOM_ROWS, COLUMNS, GND_STRIP, TOP_ROWS, VCC_STRIP,
    LATTICE_INDEX, LATTICE_ROWS, Hole, Strip, ROW_Y, ROWS_IN_ORDER, hole_distance, is_rail, row_y, pin_hole, strip_holes, strip_of,
)
from .dsu import DSU
from .model import CONST0, CONST1, Catalog, Circuit, Spec
from .place import Placement, pin_nets

# Holes in one strip
STRIP_SIZE = 5

# How many times every wire gets to pick a better plug hole
REFINE_PASSES = 6

# How many different wire orders we try before we accept the best one
ROUTE_TRIES = 5

# How many rounds the wires get to settle where they cross, and the extra cost a crossing point gets each round
NEGOTIATE_ROUNDS = 40
NEGOTIATE_TRIES = 2
# How far a seeded try may shake the short wires first order, in holes of length
SHAKE = 4.0

# A try stops after this many rounds in a row with nothing better
QUIET_ROUNDS = 8
HISTORY_COST = 100

# Crossings start at this share of their full cost and grow by this factor each round
START_SHARE = 0.05
GROWTH = 1.3

# Routing cost of one hole of wire, of a bend, of one crossing and of sharing a hole with another wire
# A bend is worth a few holes of wire and a crossing is worth more than any wire on the board
STEP_COST = 10
BEND_COST = 35
# The time at which the route search must give up, zero means it never does, the tidy search sets it for each change it tries
GIVE_UP_AT = [0.0]
# Extra cost of each hole of a diagonal run, so a diagonal only wins where straight turns would pile up
DIAG_EXTRA = 25
# The search trusts its guess of the way still to go this many times over, above 1 it is quicker and may leave a wire a little longer
GUESS_WEIGHT = 1.0
# The search first stays this many columns and rows around the box of the two ends, zero turns the window off
# It is off unless the fast mode is switched on from outside, because it can pick a slightly different path
WINDOW_COLUMNS = 8 if os.environ.get("BBOPT_FAST") == "1" else 0
WINDOW_ROWS = 4
CROSS_COST = 2000
OVERLAP_COST = 20000
# Leaving its own hole through the gap beside a plugged hole costs more than any detour but half a crossing
SQUEEZE_SHARE = 0.5
# A wire this long or shorter counts as a short wire, it never makes the gap beside it tight
SHORT_WIRE = 5
# Extra cost of passing a gap with a long wire on one side only, less than a zigzag round it
LIGHT_GAP_COST = 25
# Extra cost of each half step of a long squeeze, running between wires on both sides for more than five holes
SQUEEZE_COST = 300
LONG_SQUEEZE = 5


# One jumper wire
@dataclass
class Wire:
    a: Hole
    b: Hole
    # Holes the wire runs over, both ends included
    path: list[Hole]
    # Signal name, or VCC or GND
    net: str
    # Every point of the routed path before it was cut down to its corners, kept so a later move can reuse it
    steps: list[Hole] = field(default_factory=list, repr=False, compare=False)


# Every wire on the board, and how full each strip is
@dataclass
class Wiring:
    wires: list[Wire]
    # Holes used in each strip by pins, wire ends, switches and LEDs
    used: dict[Strip, int]
    # The hole each switch and LED lead plugs into
    io_hole: dict[str, Hole] = field(default_factory=dict)
    # How many wires could not be routed clear of the others and stay straight
    unrouted: int = 0
    # How many times one wire crosses over another
    crossings: int = 0
    # How many holes two wires share because there was no other way
    overlaps: int = 0


# Length of a wire in holes, crossing the centre gap counts 2
def wire_length(w: Wire) -> float:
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
        for h in holes_by_distance(s, target):
            if h not in self.taken:
                return h
        raise RuntimeError(f"strip {s} has no free hole")

    # The free hole farthest from the centre gap, where a switch or LED lead goes
    def outer_hole(self, s: Strip) -> Hole:
        col, half = s
        rows = TOP_ROWS if half == "top" else BOTTOM_ROWS[::-1]
        for r in rows:
            if (r, col) not in self.taken:
                return (r, col)
        raise RuntimeError(f"strip {s} has no room for a switch or LED")


# The holes of a strip from closest to farthest from a target, ties go by the hole itself
# The order never changes, so it is worked out once for each strip and target
@lru_cache(maxsize=None)
def holes_by_distance(s: Strip, target: Hole) -> tuple[Hole, ...]:
    return tuple(sorted(strip_holes(s), key=lambda h: (hole_distance(h, target), h)))


# The centre hole of a strip, used to measure how far apart strips are
@lru_cache(maxsize=None)
def strip_centre(s: Strip, near: Hole) -> Hole:
    if is_rail(s):
        rows = ("T+", "B+") if s == VCC_STRIP else ("T-", "B-")
        return min(((r, near[1]) for r in rows), key=lambda h: hole_distance(h, near))
    col, half = s
    return ("c", col) if half == "top" else ("h", col)


# Distance between two strips through their closest holes
@lru_cache(maxsize=None)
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


# Rows of the grid that lie over the body of a chip
CHIP_ROWS = ("d.5", "e", "e.5", "f", "f.5")


# True when a column lies over a chip or just beside it, spans are the first and last column of each chip
def over_chip(col: float, spans: tuple) -> bool:
    return any(lo - 0.5 <= col <= hi + 0.5 for lo, hi in spans)


# The points next to a point of the grid, the lattice never changes so each answer is kept
@lru_cache(maxsize=None)
def neighbours(h: Hole):
    row, col = h
    k = LATTICE_INDEX[row]
    steps = []
    if k > 0:
        steps.append((LATTICE_ROWS[k - 1], col))
    if k + 1 < len(LATTICE_ROWS):
        steps.append((LATTICE_ROWS[k + 1], col))
    if col > 1:
        steps.append((row, col - 0.5))
    if col < COLUMNS:
        steps.append((row, col + 0.5))
    return tuple(steps)


# The holes one diagonal step away from a hole, each with the point in the middle of the four holes
# A diagonal may squeeze between two plugged holes, but only between rows that are one step apart
@lru_cache(maxsize=None)
def diagonals(h: Hole) -> list[tuple[Hole, Hole]]:
    row, col = h
    if row not in ROW_Y or col != int(col):
        return []
    steps = []
    k = ROWS_IN_ORDER.index(row)
    for j in (k - 1, k + 1):
        if not 0 <= j < len(ROWS_IN_ORDER):
            continue
        other = ROWS_IN_ORDER[j]
        if abs(ROW_Y[other] - ROW_Y[row]) != 1:
            continue
        upper = row if j > k else other
        for dc in (-1, 1):
            if 1 <= col + dc <= COLUMNS:
                steps.append(((other, col + dc), (f"{upper}.5", col + dc / 2)))
    return tuple(steps)


# The points half a step away on both sides, each with its slant and the two corners of the other diagonal of that small square
# Two half diagonals of one square would cross, so the router checks those corners
@lru_cache(maxsize=None)
def half_diagonals(h: Hole) -> tuple:
    row, col = h
    k = LATTICE_INDEX[row]
    steps = []
    for j in (k - 1, k + 1):
        if not 0 <= j < len(LATTICE_ROWS):
            continue
        other = LATTICE_ROWS[j]
        if abs(row_y(other) - row_y(row)) != 0.5:
            continue
        for dc in (-0.5, 0.5):
            land_col = col + dc
            if not 1 <= land_col <= COLUMNS:
                continue
            land = (other, land_col if land_col != int(land_col) else int(land_col))
            first = (row, land[1])
            second = (other, col)
            steps.append((POINT_INDEX[land], step_axis(h, land), POINT_INDEX[first], POINT_INDEX[second]))
    return tuple(steps)


# The four points a wire could use to cross a diagonal, two beside each of its half steps
def diagonal_corners(h: Hole, middle: Hole, land: Hole) -> tuple:
    corners = [(h[0], middle[1]), (middle[0], h[1]), (middle[0], land[1]), (land[0], middle[1])]
    return tuple(POINT_INDEX[x] for x in corners)


# The way a step runs, H along a row, V across the rows and D for a diagonal
def step_axis(h: Hole, k: Hole) -> str:
    if h[0] == k[0]:
        return "H"
    if h[1] == k[1]:
        return "V"
    # D1 runs down to the right, D2 runs down to the left
    down = row_y(k[0]) > row_y(h[0])
    right = k[1] > h[1]
    return "D1" if down == right else "D2"


# The cost of turning from one way to another, going on in the same diagonal is no turn at all
# A turn into or out of a diagonal is only half a bend, a turn from one diagonal to the other is a whole one
def turn_cost(before: str, after: str) -> float:
    if not before or before == after:
        return 0
    if (before[0] == "D") != (after[0] == "D"):
        return BEND_COST / 2
    return BEND_COST


# The point after k when we keep going the way we went from h to k, none at the board edge
@lru_cache(maxsize=None)
def next_in_line(h: Hole, k: Hole) -> Hole | None:
    if h[0] == k[0]:
        col = 2 * k[1] - h[1]
        return (k[0], col) if 1 <= col <= COLUMNS else None
    m = 2 * LATTICE_INDEX[k[0]] - LATTICE_INDEX[h[0]]
    return (LATTICE_ROWS[m], k[1]) if 0 <= m < len(LATTICE_ROWS) else None


# The holes that sit right beside a hole or corner to corner, each with the gap point between the two
@lru_cache(maxsize=None)
def side_by_side(h: Hole) -> tuple:
    row, col = h
    pairs = []
    if col > 1:
        pairs.append(((row, col - 1), (row, col - 0.5)))
    if col < COLUMNS:
        pairs.append(((row, col + 1), (row, col + 0.5)))
    k = ROWS_IN_ORDER.index(row)
    # Rows on two sides of the centre gap are not side by side
    if k > 0 and ROW_Y[row] - ROW_Y[ROWS_IN_ORDER[k - 1]] == 1:
        above = ROWS_IN_ORDER[k - 1]
        pairs += line_and_corners(above, col, f"{above}.5")
    if k + 1 < len(ROWS_IN_ORDER) and ROW_Y[ROWS_IN_ORDER[k + 1]] - ROW_Y[row] == 1:
        pairs += line_and_corners(ROWS_IN_ORDER[k + 1], col, f"{row}.5")
    return tuple(pairs)


# The hole straight across in the next row and the two holes corner to corner, each with the gap point on the lane
def line_and_corners(other_row: str, col: int, lane: str) -> list[tuple[Hole, Hole]]:
    pairs = [((other_row, col), (lane, col))]
    # Two holes corner to corner leave no room for a wire between them either
    if col > 1:
        pairs.append(((other_row, col - 1), (lane, col - 0.5)))
    if col < COLUMNS:
        pairs.append(((other_row, col + 1), (lane, col + 0.5)))
    return pairs


# The gap points next to some holes, where a hole beside them is plugged too
def gaps_beside(holes, plugged: set[Hole]) -> set[Hole]:
    gaps = set()
    for h in holes:
        for other, gap in side_by_side(h):
            if other in plugged:
                gaps.add(gap)
    return gaps


# The points a wire keeps away from, a wire never runs through the gap between two plugged holes side by side
def near_points(holes) -> set[Hole]:
    holes = set(holes)
    return gaps_beside(holes, holes)


# The fewest bends a wire still needs to reach b from h when it now runs along axis
def bends_left(h: Hole, axis: str, b: Hole) -> int:
    if h == b:
        return 0
    if axis[:1] == "D":
        return 0
    if h[0] == b[0]:
        return 1 if axis == "V" else 0
    if h[1] == b[1]:
        return 1 if axis == "H" else 0
    return 1


# Distance between two points, kept since the same pairs come up again and again
dist = lru_cache(maxsize=1 << 20)(hole_distance)


# The A star guess of the cost left, it never guesses too high so the path stays the cheapest
def guess(h: Hole, axis: str, b: Hole) -> float:
    return STEP_COST * hole_distance(h, b) + BEND_COST * bends_left(h, axis, b)


# Walk back from the end of a search to the start, the points we crossed are put back in
def rebuild_path(came_from: dict, state: tuple) -> list[Hole]:
    path = []
    while state is not None:
        path.append(state[0])
        before = came_from[state]
        if before is None:
            break
        state, crossed = before
        path.extend(reversed(crossed))
    return path[::-1]


# A star search between two wire ends, it never bends on another wire and only runs along one when allowed
# It may cross a wire that runs the other way, but a crossing costs more than any detour
# Search inside a window around the two ends first, and over the whole board only when that finds nothing
def route_between(starts: list[Hole], goals: list[Hole], blocked: set[Hole], used: dict[Hole, str],
                  allow_overlap: bool = False, spans: tuple = (), history: dict[Hole, float] | None = None,
                  cross_cost: float = CROSS_COST, avoid: set[Hole] = frozenset(),
                  thin: set[Hole] = frozenset()) -> list[Hole] | None:
    if WINDOW_COLUMNS:
        cols = [h[1] for h in starts + goals]
        ys = [row_y(h[0]) for h in starts + goals]
        window = (min(cols) - WINDOW_COLUMNS, max(cols) + WINDOW_COLUMNS, min(ys) - WINDOW_ROWS, max(ys) + WINDOW_ROWS)
        found = search_points(starts, goals, blocked, used, allow_overlap, spans, history, cross_cost, avoid, thin, window)
        if found is not None:
            return found
    return search_points(starts, goals, blocked, used, allow_overlap, spans, history, cross_cost, avoid, thin)


def route_path(a: Hole, b: Hole, blocked: set[Hole], used: dict[Hole, str], allow_overlap: bool = False,
               spans: tuple = (), history: dict[Hole, float] | None = None, avoid: set[Hole] = frozenset(),
               thin: set[Hole] = frozenset()) -> list[Hole] | None:
    return route_between([a], [b], blocked, used, allow_overlap, spans, history, avoid=avoid, thin=thin)


# Every point of the routing grid gets a number, numbered in the order the points sort so that ties break the same way
POINTS = sorted((r, c if c != int(c) else int(c)) for r in LATTICE_ROWS for c in [k / 2 for k in range(2, 2 * COLUMNS + 1)])
POINT_INDEX = {h: k for k, h in enumerate(POINTS)}
# The column and height of every numbered point, kept in lists so the search can read them fast
POINT_COL = [h[1] for h in POINTS]
POINT_Y = [row_y(h[0]) for h in POINTS]
DIRECTIONS = 4
# Each way a step can run gets a small number in the order of the names, so the search keeps the same order of ties
AXES = ("", "D1", "D2", "H", "V")
WAY_ID = {name: k for k, name in enumerate(AXES)}


# The grid as plain lists, built once, for each point its straight steps, its next point in each direction and its diagonals
def build_grid() -> tuple:
    steps = []
    ahead = []
    diag = []
    half = []
    for h in POINTS:
        out = []
        for nxt in neighbours(h):
            plain = STEP_COST * hole_distance(h, nxt)
            out.append((POINT_INDEX[nxt], step_axis(h, nxt), plain, plain, direction(h, nxt), WAY_ID[step_axis(h, nxt)]))
        steps.append(tuple(out))
        row = [-1] * DIRECTIONS
        for nxt in neighbours(h):
            row[direction(h, nxt)] = POINT_INDEX[nxt]
        ahead.append(tuple(row))
        diag.append(tuple((POINT_INDEX[land], POINT_INDEX[middle], step_axis(h, land), diagonal_corners(h, middle, land), WAY_ID[step_axis(h, land)])
                          for land, middle in diagonals(h)))
        half.append(tuple((x[0], x[1], x[2], x[3], WAY_ID[x[1]]) for x in half_diagonals(h)))
    return tuple(steps), tuple(ahead), tuple(diag), tuple(half)


# Which way a straight step goes, left, right, up or down
def direction(h: Hole, k: Hole) -> int:
    if h[0] == k[0]:
        return 0 if k[1] < h[1] else 1
    return 2 if LATTICE_INDEX[k[0]] < LATTICE_INDEX[h[0]] else 3


GRID_STEPS, GRID_AHEAD, GRID_DIAG, GRID_HALF = build_grid()
# The cost of turning from one way to another, worked out once for every pair of numbered ways
TURNS = tuple(tuple(turn_cost(before, after) if after else 0 for after in AXES) for before in AXES)


# For each gap point the pairs of holes it lies between, as point numbers
def build_gap_sides() -> tuple:
    sides = [[] for _ in POINTS]
    for h in POINTS:
        if h[0] not in ROW_Y or h[1] != int(h[1]):
            continue
        for other, gap in side_by_side(h):
            if h < other and gap in POINT_INDEX:
                sides[POINT_INDEX[gap]].append((POINT_INDEX[h], POINT_INDEX[other]))
    return tuple(tuple(pairs) for pairs in sides)


GAP_SIDES = build_gap_sides()


# For each hole the gap points that lie beside it, the other way round from the gap sides
def build_hole_gaps() -> tuple:
    gaps = [[] for _ in POINTS]
    for k, pairs in enumerate(GAP_SIDES):
        for p, q in pairs:
            gaps[p].append(k)
            gaps[q].append(k)
    return tuple(tuple(x) for x in gaps)


HOLE_GAPS = build_hole_gaps()


# A star search from any of the start holes to any of the goal holes
# History is an extra cost on points where wires fought over the board before, so wires learn to leave them
# Avoid holds the gaps beside the end holes, a wire only squeezes out of its own hole there when it has no other way
# Light holds the gaps between plugged holes that are not both ends of long wires, a wire may pass there for a small cost
# The search runs on point numbers, which is several times faster than on row names, and gives the same paths
def search_points_uncached(starts: list[Hole], goals: list[Hole], blocked: set[Hole], used: dict[Hole, str],
                  allow_overlap: bool = False, spans: tuple = (), history: dict[Hole, float] | None = None,
                  cross_cost: float = CROSS_COST, avoid: set[Hole] = frozenset(),
                  thin: set[Hole] = frozenset(), window: tuple | None = None) -> list[Hole] | None:
    index = POINT_INDEX
    goal_set = {index[b] for b in goals}
    blocked_n = {index[h] for h in blocked if h in index}
    used_n = {index[h]: v for h, v in used.items() if h in index}
    hist_n = {index[h]: v for h, v in history.items() if h in index} if history else {}
    avoid_n = {index[h] for h in avoid if h in index}
    # Points outside the window are closed, so the search never wanders far from the two ends
    if window is not None:
        left, right, low, high = window
        blocked_n |= {k for k in range(len(POINTS)) if not (left <= POINT_COL[k] <= right and low <= POINT_Y[k] <= high)} - goal_set
    hist = hist_n.get
    # Points where a diagonal may not go, because a wire or a blocked hole is there
    closed = set(used_n) | blocked_n
    # A hole counts as filled when another long wire is plugged in it or runs over it
    filled = (set(used_n) | blocked_n) - goal_set - {index[a] for a in starts} - {index[h] for h in thin if h in index}
    gap_costs: dict = {}
    # Only the gaps beside a filled hole cost anything, and the tight ones have a filled hole on both sides
    touched = {k for p in filled for k in HOLE_GAPS[p]}
    tight_set = {k for k in touched if any(p in filled and q in filled for p, q in GAP_SIDES[k])}
    tight = tight_set.__contains__

    # How many half steps a tight stretch runs through this gap along the way the wire goes
    def stretch(k: int, way: str) -> int:
        count = 1
        for d in ((0, 1) if way == "H" else (2, 3)):
            j = GRID_AHEAD[k][d]
            while j >= 0 and tight(j) and count <= 2 * LONG_SQUEEZE:
                count += 1
                j = GRID_AHEAD[j][d]
        return count

    # Running along a tight stretch longer than five holes is a long squeeze, any other gap beside a wire costs a little
    def gap_cost(k: int, way: str) -> float:
        key = (k, way)
        value = gap_costs.get(key)
        if value is None:
            value = 0
            if way != "D" and tight(k) and stretch(k, way) > 2 * LONG_SQUEEZE:
                value = SQUEEZE_COST
            elif any(p in filled or q in filled for p, q in GAP_SIDES[k]):
                value = LIGHT_GAP_COST
            gap_costs[key] = value
        return value

    # The box around all goals, the guess is the distance to that box and one bend when it lies off both axes
    goal_cols = [b[1] for b in goals]
    goal_ys = [row_y(b[0]) for b in goals]
    lo, hi = min(goal_cols), max(goal_cols)
    top, bottom = min(goal_ys), max(goal_ys)
    single = POINTS[next(iter(goal_set))] if len(goal_set) == 1 else None
    guessed: dict = {}

    # With one goal the guess also counts the bend still needed, so it depends on the way we are heading
    def guess_one(k: int, way_id: int) -> float:
        key = k * 8 + way_id
        value = guessed.get(key)
        if value is None:
            h = POINTS[k]
            value = GUESS_WEIGHT * (STEP_COST * dist(h, single) + BEND_COST * bends_left(h, AXES[way_id], single))
            guessed[key] = value
        return value

    # With many goals the guess is the distance to their box, the same whichever way we are heading
    def guess_box(k: int, way_id: int) -> float:
        value = guessed.get(k)
        if value is None:
            col = POINT_COL[k]
            y = POINT_Y[k]
            dx = max(lo - col, 0, col - hi)
            dy = max(top - y, 0, y - bottom)
            bend = BEND_COST if dx > 0 and dy > 0 else 0
            value = GUESS_WEIGHT * (STEP_COST * (dx + dy) + bend)
            guessed[k] = value
        return value

    guess_any = guess_one if single is not None else guess_box
    chip = chip_points(spans)

    frontier = []
    came_from = {}
    best_g = {}
    push = heapq.heappush
    pop = heapq.heappop
    for a in starts:
        k = index[a]
        came_from[k * 8] = None
        best_g[k * 8] = 0
        push(frontier, (guess_any(k, 0), 0, k, 0))
    give_up = GIVE_UP_AT[0]
    pops = 0
    while frontier:
        _, g, h, aid = pop(frontier)
        if h in goal_set:
            state = h * 8 + aid
            path = []
            while state is not None:
                path.append(state >> 3)
                before = came_from[state]
                if before is None:
                    break
                state, crossed = before
                path.extend(reversed(crossed))
            return [POINTS[k] for k in path[::-1]]
        # Now and then look at the clock, a change that takes too long to route is dropped
        pops += 1
        if give_up and pops % 256 == 0 and time.perf_counter() > give_up:
            return None
        here = h * 8 + aid
        if g > best_g[here]:
            continue
        turns = TURNS[aid]
        for nxt, way, plain, cost, heading, wid in GRID_STEPS[h]:
            cost += turns[wid]
            # Keep going straight over any wire that runs the other way
            crossed = []
            land = nxt
            while land not in goal_set and land in used_n:
                other = "V" if way == "H" else "H"
                after = GRID_AHEAD[land][heading]
                # A crossing may not sit in the gap between two plugged holes either
                if used_n[land] != other or after < 0 or land in blocked_n:
                    break
                crossed.append(land)
                cost += cross_cost + hist(land, 0) + STEP_COST * dist(POINTS[land], POINTS[after])
                land = after
            if land not in goal_set and land in used_n:
                if not allow_overlap:
                    continue
                crossed = [nxt]
                land = nxt
                cost = plain + OVERLAP_COST
            if land not in goal_set and (land in blocked_n or land in chip):
                continue
            if hist_n:
                cost += hist(land, 0)
            if land in avoid_n:
                cost += SQUEEZE_SHARE * cross_cost
            if land in touched:
                cost += gap_cost(land, way)
            state = land * 8 + wid
            ng = g + cost
            if ng < best_g.get(state, ng + 1):
                best_g[state] = ng
                came_from[state] = (here, crossed)
                push(frontier, (ng + guess_any(land, wid), ng, land, wid))
        # A diagonal step to the next row, going on in the same diagonal costs no turn
        for land, middle, slant, corners, sid in GRID_DIAG[h]:
            if middle in closed or land in used_n:
                continue
            # A wire on both ends of a small diagonal beside this one would cross it
            if (corners[0] in closed and corners[1] in closed) or (corners[2] in closed and corners[3] in closed):
                continue
            if land not in goal_set and land in blocked_n:
                continue
            if (land in chip or middle in chip) and land not in goal_set:
                continue
            cost = 2 * STEP_COST + 2 * DIAG_EXTRA
            if hist_n:
                cost = cost + hist(middle, 0) + hist(land, 0)
            cost = cost + (gap_cost(middle, "D") if middle in touched else 0)
            cost += turns[sid]
            state = land * 8 + sid
            ng = g + cost
            if ng < best_g.get(state, ng + 1):
                best_g[state] = ng
                came_from[state] = (here, [middle])
                push(frontier, (ng + guess_any(land, sid), ng, land, sid))
        # A diagonal half step to the next lane or row, it never squeezes into a tight gap
        for land, slant, first, second, sid in GRID_HALF[h]:
            if land in used_n or (land not in goal_set and land in blocked_n):
                continue
            if land in chip and land not in goal_set:
                continue
            if first in closed and second in closed:
                continue
            if tight(land):
                continue
            cost = STEP_COST + DIAG_EXTRA
            if hist_n:
                cost = cost + hist(land, 0)
            cost = cost + (gap_cost(land, "D") if land in touched else 0) + turns[sid]
            state = land * 8 + sid
            ng = g + cost
            if ng < best_g.get(state, ng + 1):
                best_g[state] = ng
                came_from[state] = (here, [])
                push(frontier, (ng + guess_any(land, sid), ng, land, sid))
    return None


# The same search is asked again and again while wires are tried in turn, so every answer is kept
# The key holds everything the search reads, so a kept answer is exactly the answer a new search would give
# A search dropped by the clock is never kept, because a later try may have more time
SEARCH_CACHE: dict = {}
SEARCH_CACHE_LIMIT = 4000


def search_points(starts: list[Hole], goals: list[Hole], blocked: set[Hole], used: dict[Hole, str],
                  allow_overlap: bool = False, spans: tuple = (), history: dict[Hole, float] | None = None,
                  cross_cost: float = CROSS_COST, avoid: set[Hole] = frozenset(),
                  thin: set[Hole] = frozenset(), window: tuple | None = None) -> list[Hole] | None:
    key = (tuple(starts), tuple(goals), frozenset(blocked), frozenset(used.items()), allow_overlap, spans,
           frozenset(history.items()) if history else None, cross_cost, frozenset(avoid), frozenset(thin), window)
    found = SEARCH_CACHE.get(key)
    if found is not None:
        return list(found)
    found = search_points_uncached(starts, goals, blocked, used, allow_overlap, spans, history, cross_cost, avoid, thin, window)
    if found is not None:
        if len(SEARCH_CACHE) >= SEARCH_CACHE_LIMIT:
            SEARCH_CACHE.clear()
        SEARCH_CACHE[key] = tuple(found)
    return found


# The numbered points that lie over a chip body, worked out once for each layout of chips
@lru_cache(maxsize=256)
def chip_points(spans: tuple) -> frozenset:
    return frozenset(k for k, x in enumerate(POINTS) if x[0] in CHIP_ROWS and over_chip(x[1], spans))


# Walk back from the end of a numbered search to the start and give the holes
def rebuild_points(came_from: dict, state: tuple) -> list[Hole]:
    return [POINTS[k] for k in rebuild_path(came_from, state)]


# Remember which way a path runs over each of its holes, B means it bends there or is shared
# Returns the crossings and the holes shared in another way, which are overlaps
def mark_used(path: list[Hole], used: dict[Hole, str]) -> tuple[int, int]:
    crossings = 0
    overlaps = 0
    for i in range(1, len(path) - 1):
        before, here, after = path[i - 1], path[i], path[i + 1]
        if before[0] == here[0] == after[0]:
            kind = "H"
        elif before[1] == here[1] == after[1]:
            kind = "V"
        else:
            kind = "B"
        if here in used:
            if {used[here], kind} == {"H", "V"}:
                crossings += 1
            else:
                overlaps += 1
            used[here] = "B"
        else:
            used[here] = kind
    return crossings, overlaps


# Drop the holes that lie on a straight run, the wire still follows the same line
def simplify(path: list[Hole]) -> list[Hole]:
    kept = [path[0]]
    for before, here, after in zip(path, path[1:], path[2:]):
        if step_axis(before, here) != step_axis(here, after):
            kept.append(here)
    kept.append(path[-1])
    return kept


# What one attempt at routing gives
@dataclass
class Attempt:
    paths: dict[int, list[Hole]]
    failed: list[int]
    crossed: list[int]
    crossings: int
    overlaps: int
    length: float


# Route the wires one by one in the given order, every path then blocks the wires after it
# A wire only shares a hole with another wire when it has no other way
# Each wire has a strict block and a loose one that lets it squeeze out of its own holes
def route_in_order(wires: list[Wire], order: list[int], blocks: list[tuple], spans: tuple) -> Attempt:
    used: dict[Hole, str] = {}
    result = Attempt({}, [], [], 0, 0, 0)
    for i in order:
        w = wires[i]
        block, avoid, thin = blocks[i]
        path = route_path(w.a, w.b, block, used, False, spans, avoid=avoid, thin=thin)
        if path is None:
            path = route_path(w.a, w.b, block, used, True, spans, avoid=avoid, thin=thin)
        if path is None:
            result.failed.append(i)
            continue
        crossings, overlaps = mark_used(path, used)
        if crossings or overlaps:
            result.crossed.append(i)
        result.crossings += crossings
        result.overlaps += overlaps
        result.length += sum(hole_distance(x, y) for x, y in zip(path, path[1:]))
        result.paths[i] = path
    return result


# The gap points between a hole of one group and a hole of the other that sit side by side
def gaps_between(first, second) -> set[Hole]:
    second = set(second)
    return {gap for h in first for other, gap in side_by_side(h) if other in second}


# The holes a short wire plugs into or runs over, they never make a gap tight
def short_holes(wires: list[Wire]) -> set[Hole]:
    holes = set()
    for w in wires:
        if hole_distance(w.a, w.b) > SHORT_WIRE:
            continue
        holes.update((w.a, w.b))
        if w.a[0] == w.b[0]:
            lo, hi = sorted((w.a[1], w.b[1]))
            holes.update((w.a[0], col) for col in range(lo, hi + 1))
    return holes


# What a wire may not touch, every plugged hole
def block_for(w: Wire, taken: set[Hole], thin: set[Hole]) -> set[Hole]:
    return set(taken)


# The holes of short wires, a gap beside them stays open for this wire
def thin_for(w: Wire, taken: set[Hole], thin: set[Hole]) -> set[Hole]:
    return thin


# The gaps between the end holes of a wire and the plugged holes beside them
def own_gaps(a: Hole, b: Hole, taken: set[Hole]) -> set[Hole]:
    return gaps_beside({a, b}, taken - {a, b})


# What a wire may not touch, the gaps it should keep out of and the gaps it may pass for a small cost
def blocks_for(w: Wire, taken: set[Hole], thin: set[Hole]) -> tuple[set[Hole], set[Hole], set[Hole]]:
    return block_for(w, taken, thin), own_gaps(w.a, w.b, taken), thin_for(w, taken, thin)


# How many times a path squeezes out of its own hole beside a plugged hole
def squeezes(path: list[Hole], taken: set[Hole]) -> int:
    return len(own_gaps(path[0], path[-1], taken) & set(path[1:-1]))


# Length of a path in holes
def path_length(path: list[Hole]) -> float:
    return sum(hole_distance(x, y) for x, y in zip(path, path[1:]))


# What a path costs the router, bends and crossings count as extra length
def path_cost(path: list[Hole], used: dict[Hole, str]) -> float:
    crossings, overlaps = mark_used(path, dict(used))
    turns = sum(turn_cost(step_axis(x, y), step_axis(y, z)) for x, y, z in zip(path, path[1:], path[2:]))
    length = path_length(path)
    slanted = sum(hole_distance(x, y) for x, y in zip(path, path[1:]) if step_axis(x, y)[0] == "D")
    return STEP_COST * length + DIAG_EXTRA * slanted + turns + CROSS_COST * crossings + OVERLAP_COST * overlaps


# The marks of every path except the ones that are skipped
def used_without(paths: dict[int, list[Hole]], skip: set[int]) -> dict[Hole, str]:
    used: dict[Hole, str] = {}
    for j, path in paths.items():
        if j not in skip:
            mark_used(path, used)
    return used


# The cost of a wire if it ran straight between its ends
def ideal_cost(a: Hole, b: Hole) -> float:
    bend = BEND_COST if a[0] != b[0] and a[1] != b[1] else 0
    return STEP_COST * hole_distance(a, b) + bend


# The holes a wire may plug into in one strip, a hole is no good when another wire runs over it or beside it
def plug_holes(s: Strip, free: set[Hole], others: set[Hole]) -> list[Hole]:
    holes = []
    for h in strip_holes(s):
        if h in free or h in others:
            continue
        holes.append(h)
    return holes


# The strips on each side of a wire of a signal, when that wire is taken out its net falls in two parts
def net_sides(i: int, wires: list[Wire]) -> tuple[set[Strip], set[Strip]]:
    w = wires[i]
    dsu = DSU()
    strips = set()
    for j, other in enumerate(wires):
        if other.net != w.net:
            continue
        strips.update((strip_of(other.a), strip_of(other.b)))
        if j != i:
            dsu.union(strip_of(other.a), strip_of(other.b))
    side_a = {s for s in strips if dsu.find(s) == dsu.find(strip_of(w.a))}
    side_b = {s for s in strips if dsu.find(s) == dsu.find(strip_of(w.b))}
    return side_a, side_b


# Route one wire again against all the others
# It may plug into any free hole of any strip on its side of the net, so the net can change its shape too
# Careful means the wire only moves when the new way is better and not longer
def reroute(i: int, wires: list[Wire], taken: set[Hole], spans: tuple, paths: dict[int, list[Hole]],
            history: dict[Hole, float] | None = None, cross_cost: float = CROSS_COST, careful: bool = False) -> bool:
    w = wires[i]
    used = used_without(paths, {i})
    others = {h for j, path in paths.items() if j != i for h in path}
    free = taken - {w.a, w.b}
    side_a, side_b = net_sides(i, wires)
    starts = [h for s in sorted(side_a) for h in plug_holes(s, free, others)]
    goals = [h for s in sorted(side_b) for h in plug_holes(s, free, others)]
    if not starts or not goals:
        return False
    # The holes it may plug into close the gaps beside them, so it never runs out between its own end and another wire
    ends = set(starts) | set(goals)
    own = gaps_between(starts, goals)
    thin = short_holes([x for j, x in enumerate(wires) if j != i])
    blocked = free | (near_points(ends) - own)
    path = route_between(starts, goals, blocked, used, False, spans, history, cross_cost, thin=thin)
    if path is None:
        return False
    old = float("inf")
    # A wire whose old path now runs over a plug hole or between two plugged holes must move
    if i in paths and (careful or not blocked & set(paths[i][1:-1])):
        old = path_cost(paths[i], used) + SQUEEZE_SHARE * CROSS_COST * squeezes(paths[i], free)
    new = path_cost(path, used) + SQUEEZE_SHARE * CROSS_COST * squeezes(path, free)
    if new >= old - 1e-9 and history is None:
        return False
    if careful and path_length(path) > path_length(paths[i]) + 1e-9:
        return False
    # Plug holes always sit on a whole column
    path[0] = (path[0][0], int(path[0][1]))
    path[-1] = (path[-1][0], int(path[-1][1]))
    taken.discard(w.a)
    taken.discard(w.b)
    w.a, w.b = path[0], path[-1]
    taken.update((w.a, w.b))
    paths[i] = path
    return True


# The points of a straight line from one grid point to another on the same row or the same column
def line_points(a: Hole, b: Hole) -> list[Hole]:
    if a[0] == b[0]:
        step = 1 if b[1] > a[1] else -1
        count = int(round(abs(b[1] - a[1]) * 2))
        cols = [a[1] + step * k / 2 for k in range(count + 1)]
        return [(a[0], c if c != int(c) else int(c)) for c in cols]
    first, last = LATTICE_INDEX[a[0]], LATTICE_INDEX[b[0]]
    step = 1 if last > first else -1
    return [(LATTICE_ROWS[k], a[1]) for k in range(first, last + step, step)]


# The ways to join two grid points with one straight line or with one corner
def corner_ways(a: Hole, b: Hole) -> list[list[Hole]]:
    if a[0] == b[0] or a[1] == b[1]:
        return [line_points(a, b)]
    across = (a[0], b[1])
    down = (b[0], a[1])
    return [line_points(a, across) + line_points(across, b)[1:], line_points(a, down) + line_points(down, b)[1:]]


# Swap a bent piece of a wire for a straight one or a single corner when that is cheaper and the way is free
# This removes a slanted wire that cuts a corner for nothing, and a wire that dips aside and comes back
def flatten(wires: list[Wire], taken: set[Hole], spans: tuple, paths: dict[int, list[Hole]]) -> None:
    for i in sorted(paths):
        w = wires[i]
        used = used_without(paths, {i})
        free = taken - {w.a, w.b}

        def score(x: list[Hole]) -> float:
            return path_cost(x, used) + SQUEEZE_SHARE * CROSS_COST * squeezes(x, free)

        path = paths[i]
        best = score(path)
        changed = True
        while changed:
            changed = False
            corners = simplify(path)
            for a in range(len(corners) - 1):
                for b in range(a + 1, min(len(corners), a + 4)):
                    ia, ib = path.index(corners[a]), path.index(corners[b])
                    for way in corner_ways(corners[a], corners[b]):
                        if way == path[ia:ib + 1]:
                            continue
                        if any(h in free or (h[0] in CHIP_ROWS and over_chip(h[1], spans)) for h in way[1:-1]):
                            continue
                        new = path[:ia] + way + path[ib + 1:]
                        value = score(new)
                        if value < best - 1e-9:
                            path, best, changed = new, value, True
                            break
                    if changed:
                        break
                if changed:
                    break
        paths[i] = path


# Route every signal wire again until no wire gets any better
def straighten(wires: list[Wire], taken: set[Hole], spans: tuple, paths: dict[int, list[Hole]],
               careful: bool = False) -> None:
    signal = [i for i in sorted(paths) if wires[i].net not in ("VCC", "GND")]
    for _ in range(REFINE_PASSES):
        changed = False
        for i in signal:
            if reroute(i, wires, taken, spans, paths, careful=careful):
                changed = True
        if not changed:
            break


# True when a path comes close to the box around the two ends of a wire
def near_box(path: list[Hole], w: Wire) -> bool:
    lo, hi = sorted((w.a[1], w.b[1]))
    top, bottom = sorted((row_y(w.a[0]), row_y(w.b[0])))
    return any(lo - 1 <= h[1] <= hi + 1 and top - 1 <= row_y(h[0]) <= bottom + 1 for h in path)


# True when a wire runs over no plug hole and never between two plugged holes side by side
def is_clear(i: int, wires: list[Wire], taken: set[Hole], paths: dict[int, list[Hole]]) -> bool:
    w = wires[i]
    return not block_for(w, taken, short_holes(wires)) & set(paths[i][1:-1])


# Take out two wires and route them again in both orders, keep the order that makes the board better
def reroute_two(k: int, j: int, wires: list[Wire], taken: set[Hole], spans: tuple,
                paths: dict[int, list[Hole]]) -> bool:
    best_score = paths_score(paths, len(wires))
    start = snapshot(wires, paths, taken)
    best = None
    for first, second in ((k, j), (j, k)):
        del paths[second]
        moved = reroute(first, wires, taken, spans, paths)
        paths[second] = start[1][second]
        moved = reroute(second, wires, taken, spans, paths) or moved
        score = paths_score(paths, len(wires))
        if moved and score < best_score and is_clear(second, wires, taken, paths):
            best_score = score
            best = snapshot(wires, paths, taken)
        restore(start, wires, paths, taken)
    if best is None:
        return False
    restore(best, wires, paths, taken)
    return True


# Let a wire that bends or runs long make room by moving a wire next to it, both are routed again
def untangle(wires: list[Wire], taken: set[Hole], spans: tuple, paths: dict[int, list[Hole]]) -> None:
    signal = [i for i in sorted(paths) if wires[i].net not in ("VCC", "GND")]
    for _ in range(REFINE_PASSES):
        changed = False
        for k in signal:
            wk = wires[k]
            if path_cost(paths[k], used_without(paths, {k})) <= ideal_cost(wk.a, wk.b) + 1e-9:
                continue
            for j in signal:
                if j != k and near_box(paths[j], wk) and reroute_two(k, j, wires, taken, spans, paths):
                    changed = True
        if not changed:
            break


# The points where two wires cross or share a hole
def trouble_points(paths: dict[int, list[Hole]]) -> set[Hole]:
    used: dict[Hole, str] = {}
    points = set()
    for i in sorted(paths):
        for here in paths[i][1:-1]:
            if here in used:
                points.add(here)
        mark_used(paths[i], used)
    return points


# The plug holes and paths of every wire, so a good state can be put back later
def snapshot(wires: list[Wire], paths: dict[int, list[Hole]], taken: set[Hole]) -> tuple:
    return [(w.a, w.b) for w in wires], dict(paths), set(taken)


# Put back a state saved by snapshot
def restore(state: tuple, wires: list[Wire], paths: dict[int, list[Hole]], taken: set[Hole]) -> None:
    ends, saved_paths, saved_taken = state
    for w, (a, b) in zip(wires, ends):
        w.a, w.b = a, b
    paths.clear()
    paths.update(saved_paths)
    taken.clear()
    taken.update(saved_taken)


# Wires take turns to route again, and points where wires cross get dearer every round
# A wire that blocks another one learns to move out of its way, this is the PathFinder idea from chip routing
def negotiate(wires: list[Wire], taken: set[Hole], spans: tuple, paths: dict[int, list[Hole]], seed: int) -> None:
    signal = [i for i in sorted(paths) if wires[i].net not in ("VCC", "GND")]
    # Each try lets the wires take their turns in another order
    rng = random.Random(seed)
    history: dict[Hole, float] = {}
    best_score = paths_score(paths, len(wires))
    best = snapshot(wires, paths, taken)
    # Crossings start cheap so every wire first takes the way it likes, then they get dearer each round
    cross_cost = CROSS_COST * START_SHARE
    quiet = 0
    for _ in range(NEGOTIATE_ROUNDS):
        points = trouble_points(paths)
        # Stop when no wire crosses, or when many rounds found nothing better
        if not points or quiet > QUIET_ROUNDS:
            break
        for h in points:
            history[h] = history.get(h, 0) + HISTORY_COST
        rng.shuffle(signal)
        for i in signal:
            reroute(i, wires, taken, spans, paths, history, cross_cost)
        cross_cost = min(CROSS_COST, cross_cost * GROWTH)
        score = paths_score(paths, len(wires))
        quiet += 1
        if score < best_score:
            best_score = score
            best = snapshot(wires, paths, taken)
            quiet = 0
    restore(best, wires, paths, taken)


# How good a set of paths is, fewer unrouted wires first, then shared holes, crossings and the cost of bends and length
def paths_score(paths: dict[int, list[Hole]], count: int) -> tuple:
    used: dict[Hole, str] = {}
    crossings = overlaps = 0
    total = 0.0
    for i in sorted(paths):
        total += path_cost(paths[i], used)
        c, o = mark_used(paths[i], used)
        crossings += c
        overlaps += o
    return count - len(paths), overlaps, crossings, total


# Give every wire a path, first with no overlaps and no crossings, otherwise with as few as we can find
# Seed 0 is the usual order, another seed starts from a shaken order so a second try can find other ways round
def route_all(wires: list[Wire], taken: set[Hole], spans: tuple, fast: bool = False, seed: int = 0) -> tuple[int, int, int]:
    power = [i for i, w in enumerate(wires) if w.net in ("VCC", "GND")]
    signal = [i for i, w in enumerate(wires) if w.net not in ("VCC", "GND")]
    rng = random.Random(seed)
    # Short wires go first, because they have the fewest ways round
    shake = {i: (rng.random() * SHAKE if seed else 0.0) for i in signal}
    signal.sort(key=lambda i: (hole_distance(wires[i].a, wires[i].b) + shake[i], i))
    order = power + signal
    thin = short_holes(wires)
    blocks = [blocks_for(w, taken, thin) for w in wires]
    best = None
    for _ in range(2 if fast else ROUTE_TRIES):
        attempt = route_in_order(wires, order, blocks, spans)
        score = (len(attempt.failed), attempt.overlaps, attempt.crossings, attempt.length)
        if best is None or score < (len(best.failed), best.overlaps, best.crossings, best.length):
            best = attempt
        if score[:3] == (0, 0, 0):
            break
        # Wires that failed or share a hole go first next time and the rest are shuffled
        first = [i for i in attempt.failed + attempt.crossed if i in signal]
        rest = [i for i in signal if i not in first]
        rng.shuffle(rest)
        order = power + first + rest
    used: dict[Hole, str] = {}
    for path in best.paths.values():
        mark_used(path, used)
    failed = 0
    for i in best.failed:
        w = wires[i]
        # A wire boxed in at one end may plug into another free hole of the same strip
        path = None
        for a in [w.a] + [h for h in strip_holes(strip_of(w.a)) if h not in taken]:
            for b in [w.b] + [h for h in strip_holes(strip_of(w.b)) if h not in taken]:
                moved = (taken - {w.a, w.b}) | {a, b}
                # Another wire may not end up running between a new plug hole and the hole beside it
                if (a, b) != (w.a, w.b) and set(used) & gaps_beside({a, b}, moved):
                    continue
                blocked, avoid, thin = blocks_for(Wire(a, b, [a, b], w.net), moved, short_holes(wires))
                path = route_path(a, b, blocked, used, True, spans, avoid=avoid, thin=thin)
                if path is not None:
                    taken.discard(w.a)
                    taken.discard(w.b)
                    taken.update((a, b))
                    w.a, w.b = a, b
                    break
            if path is not None:
                break
        if path is None:
            failed += 1
            continue
        crossings, overlaps = mark_used(path, used)
        best.crossings += crossings
        best.overlaps += overlaps
        best.paths[i] = path
    straighten(wires, taken, spans, best.paths)
    # Start the settling again in another order while wires still cross, each try begins from the best so far
    for k in range(1 if fast else NEGOTIATE_TRIES):
        if not trouble_points(best.paths):
            break
        negotiate(wires, taken, spans, best.paths, seed * NEGOTIATE_TRIES + k)
        straighten(wires, taken, spans, best.paths)
    # The slow pair search only runs while wires still cross, the build step tidies the rest
    if trouble_points(best.paths) and not fast:
        untangle(wires, taken, spans, best.paths)
    flatten(wires, taken, spans, best.paths)
    used = {}
    best.crossings = best.overlaps = 0
    for i in sorted(best.paths):
        crossings, overlaps = mark_used(best.paths[i], used)
        best.crossings += crossings
        best.overlaps += overlaps
    for i, path in best.paths.items():
        wires[i].steps = list(path)
        wires[i].path = simplify(path)
    return failed, best.crossings, best.overlaps


# How two straight pieces of wire touch, cross means they cross each other and touch means they share a point
def contact(p: tuple, q: tuple, r: tuple, s: tuple) -> str:
    def turn(a, b, c):
        v = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        return (v > 0) - (v < 0)

    def on(a, b, c):
        return min(a[0], b[0]) <= c[0] <= max(a[0], b[0]) and min(a[1], b[1]) <= c[1] <= max(a[1], b[1])

    d1, d2, d3, d4 = turn(r, s, p), turn(r, s, q), turn(p, q, r), turn(p, q, s)
    if d1 * d2 < 0 and d3 * d4 < 0:
        return "cross"
    if (d1 == 0 and on(r, s, p)) or (d2 == 0 and on(r, s, q)) or (d3 == 0 and on(p, q, r)) or (d4 == 0 and on(p, q, s)):
        return "touch"
    return "none"


# Count the places where two wires touch or overlap, and the places where two wires cross, wires of one net may meet
def wire_overlaps(wires: list[Wire]) -> tuple[int, int]:
    pieces = []
    for k, w in enumerate(wires):
        for h, n in zip(w.path, w.path[1:]):
            pieces.append((k, (h[1], row_y(h[0])), (n[1], row_y(n[0]))))
    overlaps = 0
    crossings = 0
    for i, (k, p, q) in enumerate(pieces):
        for m, r, t in pieces[i + 1:]:
            if m == k or wires[m].net == wires[k].net:
                continue
            kind = contact(p, q, r, t)
            if kind == "cross":
                crossings += 1
            elif kind == "touch":
                overlaps += 1
    return overlaps, crossings


# Put every chip, switch and LED on a fresh board and pick the two end holes of every wire
def lay_out(c: Circuit, spec: Spec, p: Placement, cat: Catalog) -> tuple:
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
    return board, wires, io_hole


# Count the used holes of each strip again, wires may have moved to other holes of their net
def count_used(board: Board) -> None:
    board.used = {}
    for h in board.taken:
        if not is_rail(strip_of(h)):
            board.used[strip_of(h)] = board.used.get(strip_of(h), 0) + 1


# Wire the whole board
# Fast means less searching, good enough to compare many placements
def wire(c: Circuit, spec: Spec, p: Placement, cat: Catalog, route: bool = True, fast: bool = False,
         seed: int = 0) -> Wiring:
    board, wires, io_hole = lay_out(c, spec, p, cat)
    unrouted = 0
    crossings = 0
    overlaps = 0
    if route:
        spans = tuple((chip.col, chip.col + 6) for chip in p.chips)
        unrouted, crossings, overlaps = route_all(wires, board.taken, spans, fast, seed)
        count_used(board)
    return Wiring(wires, dict(board.used), io_hole, unrouted, crossings, overlaps)


# Wire a new placement by reusing the routed paths of an old wiring wherever they still fit
# A wire keeps its old path when it joins the same two strips of the same net and nothing now blocks the way
# Only the other wires are routed, so a small move costs only a small amount of work
def rewire(c: Circuit, spec: Spec, p: Placement, cat: Catalog, old: Wiring) -> Wiring:
    board, wires, io_hole = lay_out(c, spec, p, cat)
    taken = board.taken
    spans = tuple((chip.col, chip.col + 6) for chip in p.chips)
    # Old wires by their net and the two strips they join
    pool: dict[tuple, list[Wire]] = {}
    for w in old.wires:
        if w.steps:
            pool.setdefault((w.net, frozenset((strip_of(w.a), strip_of(w.b)))), []).append(w)
    # Start from the chip pins and switch and LED leads, the wire ends are picked again below
    ends = {h for w in wires for h in (w.a, w.b)}
    base = taken - ends
    claimed: set[Hole] = set()
    kept: dict[int, Wire] = {}
    for i, w in enumerate(wires):
        for o in pool.get((w.net, frozenset((strip_of(w.a), strip_of(w.b)))), []):
            if o.a in base or o.b in base or o.a in claimed or o.b in claimed:
                continue
            pool[(w.net, frozenset((strip_of(w.a), strip_of(w.b))))].remove(o)
            claimed.update((o.a, o.b))
            kept[i] = o
            break
    # Wires without an old path keep their own ends when free, or move to another free hole of the same strip
    taken.clear()
    taken.update(base | claimed)
    for i, w in enumerate(wires):
        if i in kept:
            continue
        w.a = free_hole(w.a, taken)
        w.b = free_hole(w.b, taken)
        taken.update((w.a, w.b))
    # An old path is kept only when nothing plugged now touches its way
    thin = short_holes(list(kept.values()) + [w for i, w in enumerate(wires) if i not in kept])
    paths: dict[int, list[Hole]] = {}
    for i, o in kept.items():
        if block_for(Wire(o.a, o.b, [o.a, o.b], o.net), taken, thin) & set(o.steps[1:-1]):
            continue
        wires[i].a, wires[i].b = o.a, o.b
        paths[i] = list(o.steps)
    for i, o in kept.items():
        if i not in paths:
            wires[i].a, wires[i].b = o.a, o.b
    # Route the wires that could not keep a path, short ones first, against the paths we kept
    new = [i for i in range(len(wires)) if i not in paths]
    new.sort(key=lambda i: (hole_distance(wires[i].a, wires[i].b), i))
    used = used_without(paths, set())
    unrouted = 0
    for i in new:
        w = wires[i]
        block, avoid, thin = blocks_for(w, taken, thin)
        path = route_path(w.a, w.b, block, used, False, spans, avoid=avoid, thin=thin)
        if path is None:
            path = route_path(w.a, w.b, block, used, True, spans, avoid=avoid, thin=thin)
        if path is None:
            unrouted += 1
            continue
        mark_used(path, used)
        paths[i] = path
    # The new wires and any wire that crosses get one chance to find a better way
    for i in sorted(set(new) | crossing_wires(paths)):
        if i in paths and wires[i].net not in ("VCC", "GND"):
            reroute(i, wires, taken, spans, paths)
    # Two wires that still cross are both taken out and routed again in each order
    for k, j in crossing_pairs(paths):
        if wires[k].net not in ("VCC", "GND") and wires[j].net not in ("VCC", "GND"):
            reroute_two(k, j, wires, taken, spans, paths)
    flatten(wires, taken, spans, paths)
    used = {}
    crossings = overlaps = 0
    for i in sorted(paths):
        x, y = mark_used(paths[i], used)
        crossings += x
        overlaps += y
    for i, path in paths.items():
        wires[i].steps = list(path)
        wires[i].path = simplify(path)
    for i in range(len(wires)):
        if i not in paths:
            wires[i].steps = []
    count_used(board)
    return Wiring(wires, dict(board.used), io_hole, unrouted, crossings, overlaps)


# Look at every signal wire once more on a finished board, so a wire end may slide to a closer hole of its strip
# The tidy stage keeps old paths and looks again only at the wires it changed, so this catches the rest
# Each wire is judged on its own, so one wire that finds nothing better never spoils the others
def polish(c: Circuit, spec: Spec, p: Placement, cat: Catalog, old: Wiring) -> Wiring:
    board, fresh, io_hole = lay_out(c, spec, p, cat)
    taken = board.taken
    # The pins and leads stay, the wire ends are the ones of the finished board
    taken.difference_update({h for w in fresh for h in (w.a, w.b)})
    wires = [Wire(w.a, w.b, list(w.path), w.net, list(w.steps)) for w in old.wires]
    taken.update(h for w in wires for h in (w.a, w.b))
    spans = tuple((chip.col, chip.col + 6) for chip in p.chips)
    paths = {i: list(w.steps) for i, w in enumerate(wires) if w.steps}
    straighten(wires, taken, spans, paths, careful=True)
    flatten(wires, taken, spans, paths)
    used: dict[Hole, str] = {}
    crossings = overlaps = 0
    for i in sorted(paths):
        x, y = mark_used(paths[i], used)
        crossings += x
        overlaps += y
    for i, path in paths.items():
        wires[i].steps = list(path)
        wires[i].path = simplify(path)
    count_used(board)
    return Wiring(wires, dict(board.used), io_hole, old.unrouted, crossings, overlaps)


# The hole itself when it is free, otherwise the first free hole of its strip
def free_hole(h: Hole, taken: set[Hole]) -> Hole:
    if h not in taken:
        return h
    for other in strip_holes(strip_of(h)):
        if other not in taken:
            return other
    return h


# The pairs of wires that cross or touch at some point
def crossing_pairs(paths: dict[int, list[Hole]]) -> list[tuple[int, int]]:
    points = trouble_points(paths)
    pairs = set()
    for h in points:
        here = sorted(i for i, path in paths.items() if h in path)
        pairs.update((a, b) for a in here for b in here if a < b)
    return sorted(pairs)


# The wires whose paths cross or touch another wire
def crossing_wires(paths: dict[int, list[Hole]]) -> set[int]:
    points = trouble_points(paths)
    return {i for i, path in paths.items() if points & set(path)}

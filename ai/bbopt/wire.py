import heapq
import random
from dataclasses import dataclass, field

from .board import (
    BOTTOM_ROWS, COLUMNS, GND_STRIP, TOP_ROWS, VCC_STRIP,
    LATTICE_INDEX, LATTICE_ROWS, Hole, Strip, ROW_Y, hole_distance, is_rail, row_y, pin_hole, strip_holes, strip_of,
)
from .dsu import DSU
from .model import CONST0, CONST1, Catalog, Circuit, Spec
from .place import Placement, pin_nets

# Holes in one strip
STRIP_SIZE = 5

# How many times every wire gets to pick a better plug hole
REFINE_PASSES = 6

# How many different wire orders we try before we accept the best one
ROUTE_TRIES = 30

# Routing cost of one hole of wire, of a bend, of one crossing and of sharing a hole with another wire
STEP_COST = 10
BEND_COST = 8
CROSS_COST = 60
OVERLAP_COST = 400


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


# Rows of the grid that lie over the body of a chip
CHIP_ROWS = ("d.5", "e", "e.5", "f", "f.5")


# True when a column lies over a chip or just beside it, spans are the first and last column of each chip
def over_chip(col: float, spans: tuple) -> bool:
    return any(lo - 0.5 <= col <= hi + 0.5 for lo, hi in spans)


# The points next to a point of the grid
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
    return steps


# The way a step runs, H along a row and V across the rows
def step_axis(h: Hole, k: Hole) -> str:
    return "H" if h[0] == k[0] else "V"


# The point after k when we keep going the way we went from h to k, none at the board edge
def next_in_line(h: Hole, k: Hole) -> Hole | None:
    if h[0] == k[0]:
        col = 2 * k[1] - h[1]
        return (k[0], col) if 1 <= col <= COLUMNS else None
    m = 2 * LATTICE_INDEX[k[0]] - LATTICE_INDEX[h[0]]
    return (LATTICE_ROWS[m], k[1]) if 0 <= m < len(LATTICE_ROWS) else None


# The points a wire keeps away from, a wire is thinner than half a hole so only the plugged hole itself is blocked
def near_points(holes) -> set[Hole]:
    return set()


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
# It may cross a wire that runs the other way, but a crossing costs as much as a long detour
def route_path(a: Hole, b: Hole, blocked: set[Hole], used: dict[Hole, str], allow_overlap: bool = False,
               spans: tuple = ()) -> list[Hole] | None:
    start = (a, "")
    frontier = [(STEP_COST * hole_distance(a, b), 0, a, "")]
    came_from = {start: None}
    best_g = {start: 0}
    while frontier:
        _, g, h, axis = heapq.heappop(frontier)
        if h == b:
            return rebuild_path(came_from, (h, axis))
        if g > best_g[(h, axis)]:
            continue
        for nxt in neighbours(h):
            way = step_axis(h, nxt)
            cost = STEP_COST * hole_distance(h, nxt)
            if axis and axis != way:
                cost += BEND_COST
            # Keep going straight over any wire that runs the other way
            crossed = []
            before, land = h, nxt
            while land != b and land in used:
                other = "V" if way == "H" else "H"
                after = next_in_line(before, land)
                if used[land] != other or after is None:
                    break
                crossed.append(land)
                cost += CROSS_COST + STEP_COST * hole_distance(land, after)
                before, land = land, after
            if land != b and land in used:
                if not allow_overlap:
                    continue
                crossed = [nxt]
                land = nxt
                cost = STEP_COST * hole_distance(h, nxt) + OVERLAP_COST
            if land != b and (land in blocked or (land[0] in CHIP_ROWS and over_chip(land[1], spans))):
                continue
            state = (land, way)
            ng = g + cost
            if ng < best_g.get(state, ng + 1):
                best_g[state] = ng
                came_from[state] = ((h, axis), crossed)
                heapq.heappush(frontier, (ng + STEP_COST * hole_distance(land, b), ng, land, way))
    return None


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
def route_in_order(wires: list[Wire], order: list[int], blocks: list[set[Hole]], spans: tuple) -> Attempt:
    used: dict[Hole, str] = {}
    result = Attempt({}, [], [], 0, 0, 0)
    for i in order:
        w = wires[i]
        path = route_path(w.a, w.b, blocks[i], used, False, spans) or route_path(w.a, w.b, blocks[i], used, True, spans)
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


# What a wire may not touch, every plugged hole and the points right beside the holes of other wires
def block_for(w: Wire, taken: set[Hole]) -> set[Hole]:
    return taken | near_points(taken - {w.a, w.b})


# What a path costs the router, bends and crossings count as extra length
def path_cost(path: list[Hole], used: dict[Hole, str]) -> float:
    crossings, overlaps = mark_used(path, dict(used))
    bends = sum(1 for x, y, z in zip(path, path[1:], path[2:]) if step_axis(x, y) != step_axis(y, z))
    length = sum(hole_distance(x, y) for x, y in zip(path, path[1:]))
    return STEP_COST * length + BEND_COST * bends + CROSS_COST * crossings + OVERLAP_COST * overlaps


# Let each wire plug into a better hole of its two strips, one that lets it run straighter or shorter
def refine_ends(wires: list[Wire], taken: set[Hole], spans: tuple, paths: dict[int, list[Hole]]) -> None:
    for _ in range(REFINE_PASSES):
        changed = False
        for i in sorted(paths):
            w = wires[i]
            if w.net in ("VCC", "GND"):
                continue
            used: dict[Hole, str] = {}
            for j, other in paths.items():
                if j != i:
                    mark_used(other, used)
            others = {h for j, other in paths.items() if j != i for h in other}
            best = (path_cost(paths[i], used), w.a, w.b, paths[i])
            for a in [w.a] + [h for h in strip_holes(strip_of(w.a)) if h not in taken]:
                for b in [w.b] + [h for h in strip_holes(strip_of(w.b)) if h not in taken]:
                    if (a, b) == (w.a, w.b):
                        continue
                    if others & (near_points({a, b}) | {a, b}):
                        continue
                    blocked = block_for(Wire(a, b, [a, b], w.net), (taken - {w.a, w.b}) | {a, b})
                    path = route_path(a, b, blocked, used, False, spans)
                    if path is not None and path_cost(path, used) < best[0] - 1e-9:
                        best = (path_cost(path, used), a, b, path)
            _, a, b, path = best
            if (a, b) != (w.a, w.b):
                taken.discard(w.a)
                taken.discard(w.b)
                taken.update((a, b))
                w.a, w.b = a, b
                paths[i] = path
                changed = True
        if not changed:
            break


# The marks of every path except the ones that are skipped
def used_without(paths: dict[int, list[Hole]], skip: set[int]) -> dict[Hole, str]:
    used: dict[Hole, str] = {}
    for j, path in paths.items():
        if j not in skip:
            mark_used(path, used)
    return used


# The plug holes a wire could move to, one end or both ends at a time
def end_options(w: Wire, taken: set[Hole]) -> list[tuple[Hole, Hole]]:
    ha = [h for h in strip_holes(strip_of(w.a)) if h not in taken]
    hb = [h for h in strip_holes(strip_of(w.b)) if h not in taken]
    return [(a, w.b) for a in ha] + [(w.a, b) for b in hb]


# When a wire has to bend round the plug hole of another wire, see if moving that other wire gives a cheaper pair
def refine_pairs(wires: list[Wire], taken: set[Hole], spans: tuple, paths: dict[int, list[Hole]]) -> bool:
    changed = False
    for k in sorted(paths):
        wk = wires[k]
        if wk.net in ("VCC", "GND"):
            continue
        ideal = STEP_COST * hole_distance(wk.a, wk.b)
        if wk.a[0] != wk.b[0] and wk.a[1] != wk.b[1]:
            ideal += BEND_COST
        if path_cost(paths[k], used_without(paths, {k})) <= ideal + 1e-9:
            continue
        lo, hi = sorted((wk.a[1], wk.b[1]))
        top, bottom = sorted((row_y(wk.a[0]), row_y(wk.b[0])))
        for j in sorted(paths):
            wj = wires[j]
            if j == k or wj.net in ("VCC", "GND") or wj.net == wk.net:
                continue
            if not any(lo <= t[1] <= hi and top - 1 <= row_y(t[0]) <= bottom + 1 for t in (wj.a, wj.b)):
                continue
            used = used_without(paths, {k, j})
            others = {h for m, path in paths.items() if m not in (k, j) for h in path}
            old_used = dict(used)
            mark_used(paths[j], old_used)
            old = path_cost(paths[k], old_used) + path_cost(paths[j], used)
            for a, b in end_options(wj, taken):
                if others & (near_points({a, b}) | {a, b}):
                    continue
                moved = (taken - {wj.a, wj.b}) | {a, b}
                path_j = route_path(a, b, block_for(Wire(a, b, [a, b], wj.net), moved), used, False, spans)
                if path_j is None:
                    continue
                new_used = dict(used)
                mark_used(path_j, new_used)
                path_k = route_path(wk.a, wk.b, block_for(wk, moved), new_used, False, spans)
                if path_k is None:
                    continue
                if path_cost(path_j, used) + path_cost(path_k, new_used) < old - 1e-9:
                    taken.clear()
                    taken.update(moved)
                    wj.a, wj.b = a, b
                    paths[j], paths[k] = path_j, path_k
                    changed = True
                    break
            if paths[k] is not None and changed and (wj.a, wj.b) == (a, b):
                break
    return changed


# The cost of a wire if it ran straight between its ends
def ideal_cost(a: Hole, b: Hole) -> float:
    bend = BEND_COST if a[0] != b[0] and a[1] != b[1] else 0
    return STEP_COST * hole_distance(a, b) + bend


# Every plug hole choice of a wire, the current one first, then one end moved
def plug_choices(w: Wire, taken: set[Hole]) -> list[tuple[Hole, Hole]]:
    return [(w.a, w.b)] + end_options(w, taken)


# Move the plug holes of two wires together, so that one can go up while the other goes down and they stop crossing
def refine_joint(wires: list[Wire], taken: set[Hole], spans: tuple, paths: dict[int, list[Hole]]) -> bool:
    changed = False
    signal = [i for i in sorted(paths) if wires[i].net not in ("VCC", "GND")]
    for x, k in enumerate(signal):
        for j in signal[x + 1:]:
            wk, wj = wires[k], wires[j]
            if wk.net == wj.net:
                continue
            base = used_without(paths, {k, j})
            others = {h for m, path in paths.items() if m not in (k, j) for h in path}
            used_j = dict(base)
            mark_used(paths[j], used_j)
            old = path_cost(paths[j], base) + path_cost(paths[k], used_j)
            if old <= ideal_cost(wk.a, wk.b) + ideal_cost(wj.a, wj.b) + 1e-9:
                continue
            best = (old, None)
            free = taken - {wk.a, wk.b, wj.a, wj.b}
            for ak, bk in plug_choices(wk, taken):
                if others & (near_points({ak, bk}) | {ak, bk}):
                    continue
                for aj, bj in plug_choices(wj, taken):
                    if {ak, bk} & {aj, bj} or others & (near_points({aj, bj}) | {aj, bj}):
                        continue
                    if near_points({ak, bk}) & {aj, bj}:
                        continue
                    moved = free | {ak, bk, aj, bj}
                    path_j = route_path(aj, bj, block_for(Wire(aj, bj, [aj, bj], wj.net), moved), base, False, spans)
                    if path_j is None:
                        continue
                    new_used = dict(base)
                    mark_used(path_j, new_used)
                    path_k = route_path(ak, bk, block_for(Wire(ak, bk, [ak, bk], wk.net), moved), new_used, False, spans)
                    if path_k is None:
                        continue
                    cost = path_cost(path_j, base) + path_cost(path_k, new_used)
                    if cost < best[0] - 1e-9:
                        best = (cost, (ak, bk, aj, bj, path_k, path_j, moved))
            if best[1] is not None:
                ak, bk, aj, bj, path_k, path_j, moved = best[1]
                taken.clear()
                taken.update(moved)
                wk.a, wk.b, wj.a, wj.b = ak, bk, aj, bj
                paths[k], paths[j] = path_k, path_j
                changed = True
    return changed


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
def route_all(wires: list[Wire], taken: set[Hole], spans: tuple) -> tuple[int, int, int]:
    power = [i for i, w in enumerate(wires) if w.net in ("VCC", "GND")]
    signal = [i for i, w in enumerate(wires) if w.net not in ("VCC", "GND")]
    # Short wires go first, because they have the fewest ways round
    signal.sort(key=lambda i: (hole_distance(wires[i].a, wires[i].b), i))
    rng = random.Random(0)
    order = power + signal
    blocks = [block_for(w, taken) for w in wires]
    best = None
    for _ in range(ROUTE_TRIES):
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
                blocked = block_for(Wire(a, b, [a, b], w.net), (taken - {w.a, w.b}) | {a, b})
                path = route_path(a, b, blocked, used, True, spans)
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
    for _ in range(REFINE_PASSES):
        refine_ends(wires, taken, spans, best.paths)
        moved_one = refine_pairs(wires, taken, spans, best.paths)
        moved_two = refine_joint(wires, taken, spans, best.paths)
        if not (moved_one or moved_two):
            break
    used = {}
    best.crossings = best.overlaps = 0
    for i in sorted(best.paths):
        crossings, overlaps = mark_used(best.paths[i], used)
        best.crossings += crossings
        best.overlaps += overlaps
    for i, path in best.paths.items():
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
    unrouted = 0
    crossings = 0
    overlaps = 0
    if route:
        spans = tuple((chip.col, chip.col + 6) for chip in p.chips)
        unrouted, crossings, overlaps = route_all(wires, board.taken, spans)
    return Wiring(wires, dict(board.used), io_hole, unrouted, crossings, overlaps)

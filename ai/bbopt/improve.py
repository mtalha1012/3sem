import math
import random
import time
from typing import Literal

from .board import Strip, pin_hole, strip_of
from .cost import CostMode, cost
from .model import CONST0, CONST1, Catalog, Circuit, Spec
from .netlist import MORPH_KINDS
from .place import PlacedChip, Placement, default_io, pin_nets
from .verify import verify
from .wire import rewire, wire

Method = Literal["hc", "sa", "tabu"]

# Random moves looked at in each step of hill climbing and tabu search
SAMPLE = 30
# Steps a moved gate, chip, switch or LED stays tabu
TENURE = 15
# Annealing starts at this share of the starting cost and cools by this factor each step
START_TEMP_SHARE = 0.10
COOLING = 0.995
# Tabu search and annealing stop after this many steps in a row with no new best, so the result does not hang on how fast the computer is
STALL = 150


# A copy of a placement that moves can change freely
def copy_placement(p: Placement) -> Placement:
    chips = [PlacedChip(ch.part, ch.col) for ch in p.chips]
    return Placement(chips, dict(p.slot_of), set(p.morphed), dict(p.io_strip), set(p.swapped))


# The net key that each switch or LED belongs to
def io_net(c: Circuit, spec: Spec, name: str) -> object:
    if name in spec.inputs:
        return spec.inputs.index(name)
    sid = c.outputs[name]
    if sid == CONST0:
        return "GND"
    if sid == CONST1:
        return "VCC"
    return sid


# Strips where a switch or LED may plug in, its default strip or a pin strip on its own signal
def legal_io_strips(c: Circuit, spec: Spec, p: Placement, cat: Catalog, strip_aware: bool) -> dict[str, list[Strip]]:
    defaults = default_io(spec)
    by_net: dict[object, list[Strip]] = {}
    if strip_aware:
        for (ci, pin), net in pin_nets(c, p, cat).items():
            if net not in ("VCC", "GND"):
                by_net.setdefault(net, []).append(strip_of(pin_hole(p.chips[ci].col, pin)))
    legal = {}
    for name in spec.inputs + spec.outputs:
        legal[name] = [defaults[name]] + sorted(set(by_net.get(io_net(c, spec, name), [])))
    return legal


# After a move, put any switch or LED whose strip no longer carries its signal back on a legal strip
def repair_io(c: Circuit, spec: Spec, p: Placement, cat: Catalog, strip_aware: bool) -> None:
    legal = legal_io_strips(c, spec, p, cat, strip_aware)
    for name, strips in legal.items():
        if p.io_strip[name] not in strips:
            p.io_strip[name] = strips[-1] if strip_aware else strips[0]


# Mark which NOT gates now sit on a NAND, NOR or XOR slot
def refresh_morphed(c: Circuit, p: Placement, cat: Catalog) -> None:
    p.morphed = {gi for gi, (ci, _) in p.slot_of.items() if cat.chips[p.chips[ci].part].kind != c.gates[gi].kind}


# Every slot a gate may use
def compatible_slots(c: Circuit, p: Placement, cat: Catalog, gi: int, morph: bool) -> list[tuple[int, int]]:
    kind = c.gates[gi].kind
    slots = []
    for ci, chip in enumerate(p.chips):
        ct = cat.chips[chip.part]
        if ct.kind == kind or (kind == "NOT" and morph and ct.kind in MORPH_KINDS):
            slots.extend((ci, si) for si in range(len(ct.slots)))
    return slots


# Make one random move, return the new placement and what it moved, or None if the move was not possible
def random_move(c: Circuit, spec: Spec, p: Placement, cat: Catalog, rng: random.Random,
                morph: bool, strip_aware: bool):
    kinds = []
    if len(p.chips) >= 2:
        kinds.append("swap_chips")
    if c.gates:
        kinds += ["move_gate", "swap_gates"]
    if strip_aware:
        kinds.append("move_io")
    if not kinds:
        return None
    move = rng.choice(kinds)
    q = copy_placement(p)
    if move == "swap_chips":
        a, b = rng.sample(range(len(q.chips)), 2)
        q.chips[a].col, q.chips[b].col = q.chips[b].col, q.chips[a].col
        touched = ("chip", min(a, b))
    elif move == "move_gate":
        gi = rng.randrange(len(c.gates))
        taken = set(q.slot_of.values())
        free = [s for s in compatible_slots(c, q, cat, gi, morph) if s not in taken]
        if not free:
            return None
        q.slot_of[gi] = rng.choice(free)
        touched = ("gate", gi)
    elif move == "swap_gates":
        gi = rng.randrange(len(c.gates))
        same = [gj for gj in range(len(c.gates)) if gj != gi and c.gates[gj].kind == c.gates[gi].kind]
        if not same:
            return None
        gj = rng.choice(same)
        q.slot_of[gi], q.slot_of[gj] = q.slot_of[gj], q.slot_of[gi]
        touched = ("gate", gi)
    else:
        name = rng.choice(spec.inputs + spec.outputs)
        options = [s for s in legal_io_strips(c, spec, q, cat, strip_aware)[name] if s != q.io_strip[name]]
        if not options:
            return None
        q.io_strip[name] = rng.choice(options)
        touched = ("io", name)
    refresh_morphed(c, q, cat)
    repair_io(c, spec, q, cat, strip_aware)
    return q, touched


# Total cost of a placement wired with straight wires, infinite if it cannot be wired
def objective(c: Circuit, spec: Spec, p: Placement, cat: Catalog, mode: CostMode) -> float:
    try:
        return cost(p, wire(c, spec, p, cat, route=False), cat, mode).total
    except RuntimeError:
        return math.inf


# Look at several random moves and return them with their costs
def sample_moves(c, spec, p, cat, rng, morph, strip_aware, mode, count):
    moves = []
    for _ in range(count):
        result = random_move(c, spec, p, cat, rng, morph, strip_aware)
        if result is not None:
            q, touched = result
            moves.append((objective(c, spec, q, cat, mode), q, touched))
    return moves


# Improve the placement so the wires get cheaper, return the best placement and the cost after each step
def improve(c: Circuit, spec: Spec, p: Placement, cat: Catalog, method: Method, *, iters: int = 2000,
            seed: int = 0, mode: CostMode = "price", morph: bool = True, strip_aware: bool = True,
            time_limit: float | None = None) -> tuple[Placement, list[float]]:
    if method not in ("hc", "sa", "tabu"):
        raise ValueError(f"unknown improvement method {method}")
    began = time.perf_counter()
    rng = random.Random(seed)
    current = copy_placement(p)
    current_cost = objective(c, spec, current, cat, mode)
    best, best_cost = current, current_cost
    history = [current_cost]
    temp = START_TEMP_SHARE * current_cost
    tabu_until: dict = {}
    best_step = 0
    for step in range(iters):
        if time_limit is not None and time.perf_counter() - began > time_limit:
            break
        if step - best_step > STALL:
            break
        if method == "hc":
            # Take the best improving move, or stop at a local optimum
            moves = sample_moves(c, spec, current, cat, rng, morph, strip_aware, mode, SAMPLE)
            better = [m for m in moves if m[0] < current_cost - 1e-9]
            if not better:
                break
            current_cost, current, _ = min(better, key=lambda m: m[0])
        elif method == "sa":
            # Accept a worse move with a chance that shrinks as the temperature falls
            result = random_move(c, spec, current, cat, rng, morph, strip_aware)
            if result is not None:
                q, _ = result
                q_cost = objective(c, spec, q, cat, mode)
                delta = q_cost - current_cost
                if delta <= 0 or (temp > 0 and rng.random() < math.exp(-delta / temp)):
                    current, current_cost = q, q_cost
            temp *= COOLING
        else:
            # Take the best move that is not tabu, unless a tabu move beats the best so far
            moves = sample_moves(c, spec, current, cat, rng, morph, strip_aware, mode, SAMPLE)
            allowed = [m for m in moves if tabu_until.get(m[2], -1) < step or m[0] < best_cost - 1e-9]
            if allowed:
                current_cost, current, touched = min(allowed, key=lambda m: m[0])
                tabu_until[touched] = step + TENURE
        if current_cost < best_cost - 1e-9:
            best, best_cost = current, current_cost
            best_step = step
        history.append(current_cost)
    return best, history


# How the routed wires of a placement rank, wires that are missing or share a hole matter most, then crossings
def route_key(p: Placement, w, cat: Catalog, mode: CostMode) -> tuple:
    return (w.unrouted + w.overlaps, w.crossings, cost(p, w, cat, mode).total)


# Every small change PCB tools try when they untangle wires, in a fixed order
# Pin swaps first, then gate swaps, then moving a gate to a free slot, then moving a switch or LED
def swap_moves(c: Circuit, spec: Spec, p: Placement, cat: Catalog, morph: bool, strip_aware: bool):
    gates = sorted(p.slot_of)
    for gi in gates:
        # A NOT on a XOR slot has its input and VCC on two pins that may swap too
        on_xor = gi in p.morphed and cat.chips[p.chips[p.slot_of[gi][0]].part].kind == "XOR"
        if c.gates[gi].b is not None or on_xor:
            q = copy_placement(p)
            q.swapped ^= {gi}
            # A switch or LED may sit on one of the swapped pin strips, so it moves when its signal leaves
            yield settle(c, spec, q, cat, strip_aware)
    for gi in gates:
        for gj in gates:
            if gi < gj and c.gates[gi].kind == c.gates[gj].kind:
                q = copy_placement(p)
                q.slot_of[gi], q.slot_of[gj] = q.slot_of[gj], q.slot_of[gi]
                yield settle(c, spec, q, cat, strip_aware)
    for gi in gates:
        taken = set(p.slot_of.values())
        for slot in compatible_slots(c, p, cat, gi, morph):
            if slot not in taken:
                q = copy_placement(p)
                q.slot_of[gi] = slot
                yield settle(c, spec, q, cat, strip_aware)
    if strip_aware:
        legal = legal_io_strips(c, spec, p, cat, strip_aware)
        for name in spec.inputs + spec.outputs:
            for strip in legal[name]:
                if strip != p.io_strip[name]:
                    q = copy_placement(p)
                    q.io_strip[name] = strip
                    yield q


# Bring the morphed gates and the switch and LED strips up to date after a gate moved
def settle(c: Circuit, spec: Spec, q: Placement, cat: Catalog, strip_aware: bool) -> Placement:
    refresh_morphed(c, q, cat)
    repair_io(c, spec, q, cat, strip_aware)
    return q


# Untangle the wires the way PCB tools do, by swapping pins and gates and moving gates and switches
# Every change is tried in turn and judged by real routing, only the wires it disturbs are routed again
# A change is kept when the board gets cleaner or cheaper, and the sweeps go on until no change helps or time runs out
def swap_search(c: Circuit, spec: Spec, p: Placement, w, cat: Catalog, *, mode: CostMode = "price",
                morph: bool = True, strip_aware: bool = True, until: float | None = None,
                seconds: float = 25.0):
    end = time.perf_counter() + seconds if until is None else until
    best, best_wiring = p, w
    best_key = route_key(p, w, cat, mode)
    improved = True
    while improved and time.perf_counter() < end:
        improved = False
        for q in swap_moves(c, spec, best, cat, morph, strip_aware):
            if time.perf_counter() > end:
                break
            try:
                q_wiring = rewire(c, spec, q, cat, best_wiring)
            except RuntimeError:
                continue
            key = route_key(q, q_wiring, cat, mode)
            # The board is simulated before a change is kept, so a change can never break the circuit
            if key < best_key and verify(spec, q, q_wiring, cat)[0]:
                best, best_wiring, best_key = q, q_wiring, key
                improved = True
                break
    return best, best_wiring

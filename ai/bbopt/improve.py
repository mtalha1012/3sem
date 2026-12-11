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
from .wire import GIVE_UP_AT, rewire, wire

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


# The signals a gate reads and drives, the wires of these signals are the ones a move of the gate changes
def gate_signals(c: Circuit, gi: int) -> tuple:
    gate = c.gates[gi]
    return tuple(x for x in (gate.a, gate.b, c.n_inputs + gi) if x is not None and x >= 0)


# The signal a switch or LED is wired to
def io_signals(c: Circuit, spec: Spec, name: str) -> tuple:
    if name in spec.inputs:
        return (spec.inputs.index(name),)
    return (c.outputs[name],)


# Wires shorter than this many holes in total are left alone when the board is clean, a change there cannot gain much
MIN_FOCUS = 10


# Keep the changes that touch long wires and try those first, a change may only shorten the wires it touches
# While wires still cross every change stays, because any of them may untangle the board
def focus_moves(c: Circuit, spec: Spec, moves: list, w) -> list:
    from .wire import hole_distance, signal_names
    names = signal_names(c, spec)
    length: dict[str, float] = {}
    for x in w.wires:
        length[x.net] = length.get(x.net, 0.0) + sum(hole_distance(a, b) for a, b in zip(x.path, x.path[1:]))
    ranked = []
    for kind, signals, make in moves:
        reach = sum(length.get(names.get(sid, ""), 0.0) for sid in set(signals))
        if w.crossings + w.overlaps + w.unrouted == 0 and reach < MIN_FOCUS:
            continue
        ranked.append((kind, -reach, len(ranked), make))
    ranked.sort()
    return [m[3] for m in ranked]


# Every small change PCB tools try when they untangle wires, in a fixed order, each one made only when it is called
# Pin swaps first, then moving a switch or LED, then gate swaps, and last moving a gate to a free slot, which disturbs the most wires
def swap_moves(c: Circuit, spec: Spec, p: Placement, cat: Catalog, morph: bool, strip_aware: bool) -> list:
    moves = []
    gates = sorted(p.slot_of)

    # Swap the input pins of one gate, a switch or LED on a swapped pin strip moves when its signal leaves
    def pin_swap(gi):
        q = copy_placement(p)
        q.swapped ^= {gi}
        return settle(c, spec, q, cat, strip_aware)

    # Swap the slots of two gates of the same kind
    def gate_swap(gi, gj):
        q = copy_placement(p)
        q.slot_of[gi], q.slot_of[gj] = q.slot_of[gj], q.slot_of[gi]
        return settle(c, spec, q, cat, strip_aware)

    # Move one gate to a free slot
    def gate_move(gi, slot):
        q = copy_placement(p)
        q.slot_of[gi] = slot
        return settle(c, spec, q, cat, strip_aware)

    # Move one switch or LED to another strip
    def io_move(name, strip):
        q = copy_placement(p)
        q.io_strip[name] = strip
        return q

    for gi in gates:
        # A NOT on a XOR slot has its input and VCC on two pins that may swap too
        on_xor = gi in p.morphed and cat.chips[p.chips[p.slot_of[gi][0]].part].kind == "XOR"
        if c.gates[gi].b is not None or on_xor:
            moves.append((0, gate_signals(c, gi), lambda gi=gi: pin_swap(gi)))
    # Switches and LEDs are cheap to move, so they come before the gates
    if strip_aware:
        legal = legal_io_strips(c, spec, p, cat, strip_aware)
        for name in spec.inputs + spec.outputs:
            for strip in legal[name]:
                if strip != p.io_strip[name]:
                    moves.append((1, io_signals(c, spec, name), lambda name=name, strip=strip: io_move(name, strip)))
    for gi in gates:
        for gj in gates:
            if gi < gj and c.gates[gi].kind == c.gates[gj].kind:
                moves.append((2, gate_signals(c, gi) + gate_signals(c, gj), lambda gi=gi, gj=gj: gate_swap(gi, gj)))
    taken = set(p.slot_of.values())
    for gi in gates:
        for slot in compatible_slots(c, p, cat, gi, morph):
            if slot not in taken:
                moves.append((3, gate_signals(c, gi), lambda gi=gi, slot=slot: gate_move(gi, slot)))
    return moves


# Bring the morphed gates and the switch and LED strips up to date after a gate moved
def settle(c: Circuit, spec: Spec, q: Placement, cat: Catalog, strip_aware: bool) -> Placement:
    refresh_morphed(c, q, cat)
    repair_io(c, spec, q, cat, strip_aware)
    return q


# Seconds the tidy search spends routing one change before it gives that change up
MOVE_SECONDS = 1.0


# Untangle the wires the way PCB tools do, by swapping pins and gates and moving gates and switches
# Every change is tried in turn and judged by real routing, only the wires it disturbs are routed again
# A change is kept when the board gets cleaner or cheaper, then the search goes on from the next change instead of starting over
# It stops after a whole round of changes without a gain, or when time runs out
# A change that takes more than the move seconds to route is given up
def swap_search(c: Circuit, spec: Spec, p: Placement, w, cat: Catalog, *, mode: CostMode = "price",
                morph: bool = True, strip_aware: bool = True, until: float | None = None,
                seconds: float = 30.0, tries: int | None = None):
    # The tidying stops after this many tried changes, the seconds are only a safety stop
    end = time.perf_counter() + seconds
    if until is not None:
        end = min(end, until)
    best, best_wiring = p, w
    best_key = route_key(p, w, cat, mode)
    moves = focus_moves(c, spec, swap_moves(c, spec, best, cat, morph, strip_aware), best_wiring)
    place = 0
    since_gain = 0
    spent = 0
    while moves and since_gain < len(moves) and time.perf_counter() < end and (tries is None or spent < tries):
        spent += 1
        make = moves[place % len(moves)]
        place += 1
        since_gain += 1
        q = make()
        # A change that takes too long to route is dropped, the good ones are quick
        GIVE_UP_AT[0] = time.perf_counter() + MOVE_SECONDS
        try:
            q_wiring = rewire(c, spec, q, cat, best_wiring)
        except RuntimeError:
            continue
        finally:
            GIVE_UP_AT[0] = 0.0
        key = route_key(q, q_wiring, cat, mode)
        # The board is simulated before a change is kept, so a change can never break the circuit
        if key < best_key and verify(spec, q, q_wiring, cat)[0]:
            best, best_wiring, best_key = q, q_wiring, key
            moves = focus_moves(c, spec, swap_moves(c, spec, best, cat, morph, strip_aware), best_wiring)
            place = place % max(len(moves), 1)
            since_gain = 0
    return best, best_wiring

import heapq
import time
from dataclasses import dataclass, field
from typing import Literal

from .model import CONST0, CONST1, KINDS, Catalog, Circuit, Gate, Spec
from .netlist import bill_from_counts, gate_value, prune
from .truth import full_mask, popcount, var_mask

Strategy = Literal["astar", "ucs", "greedy"]

# Most gates any chip holds, a 7404 holds six
MAX_SLOTS_PER_CHIP = 6


# What the gate search returns
@dataclass
class SynthResult:
    # Best first, at most k
    circuits: list[Circuit]
    # True if the search finished, so the first circuit has the lowest chip cost
    proven: bool
    # Expanded, generated, max frontier and seconds
    stats: dict[str, float] = field(default_factory=dict)


# One search state, the gates so far and facts about them
class Node:
    __slots__ = ("gates", "masks", "counts", "used", "present", "g")

    def __init__(self, gates, masks, counts, used, present, g):
        # Gates added so far
        self.gates = gates
        # Truth table of every signal, inputs first
        self.masks = masks
        # Gates of each kind, in the order of KINDS
        self.counts = counts
        # Bit i is set when signal i feeds a later gate
        self.used = used
        # Bit j is set when output j already has a signal
        self.present = present
        # Chip cost so far
        self.g = g


# Search over circuits that adds one gate at a time
class GateSearch:
    def __init__(self, spec: Spec, cat: Catalog, strategy: str, max_gates: int, morph: bool):
        self.spec = spec
        self.cat = cat
        self.strategy = strategy
        self.max_gates = max_gates
        self.morph = morph
        self.n = spec.n
        self.full = full_mask(self.n)
        self.targets = [(spec.on[o], self.full & ~spec.dc[o]) for o in spec.outputs]
        self.min_price = min(c.price for c in cat.chips.values())
        self.cost_cache: dict[tuple, tuple[float, int]] = {}

    # Chip cost and number of chip slots for a count of gate kinds
    def bill_info(self, counts: tuple) -> tuple[float, int]:
        if counts not in self.cost_cache:
            bill = bill_from_counts(dict(zip(KINDS, counts)), self.cat, self.morph)
            price = sum(self.cat.chips[p].price * k for p, k in bill.items())
            slots = sum(len(self.cat.chips[p].slots) * k for p, k in bill.items())
            self.cost_cache[counts] = (price, slots)
        return self.cost_cache[counts]

    # Bit mask of the outputs that this truth table gives correctly
    def outputs_matched(self, mask: int) -> int:
        bits = 0
        for j, (on, care) in enumerate(self.targets):
            if (mask ^ on) & care == 0:
                bits |= 1 << j
        return bits

    # The starting state, outputs that are constant or equal to an input are already present
    def start(self) -> Node:
        masks = tuple(var_mask(i, self.n) for i in range(self.n))
        present = self.outputs_matched(0) | self.outputs_matched(self.full)
        for m in masks:
            present |= self.outputs_matched(m)
        return Node((), masks, (0,) * len(KINDS), 0, present, 0.0)

    # Gates still needed at least, from missing outputs and gates nobody uses yet
    def gates_needed(self, node: Node) -> int:
        missing = len(self.targets) - popcount(node.present)
        dangling = 0
        for sid in range(self.n, len(node.masks)):
            if not node.used >> sid & 1 and not self.outputs_matched(node.masks[sid]):
                dangling += 1
        return max(missing, dangling - missing)

    # Admissible estimate of the extra chip cost to finish
    def heuristic(self, node: Node, needed: int) -> float:
        _, slots = self.bill_info(node.counts)
        free = slots - len(node.gates)
        if needed <= free:
            return 0.0
        extra_chips = -(-(needed - free) // MAX_SLOTS_PER_CHIP)
        return extra_chips * self.min_price

    # How many output rows are still wrong, used only to break ties
    def wrong_rows(self, node: Node) -> int:
        total = 0
        for j, (on, care) in enumerate(self.targets):
            if node.present >> j & 1:
                continue
            best = None
            for m in node.masks:
                diff = (m ^ on) & care
                d = min(popcount(diff), popcount(care & ~diff))
                if best is None or d < best:
                    best = d
            total += best
        return total

    # Heap key for a node, depends on the strategy
    def priority(self, node: Node, h: float) -> tuple:
        if self.strategy == "astar":
            return (node.g + h, self.wrong_rows(node), len(node.gates))
        if self.strategy == "ucs":
            return (node.g, len(node.gates))
        return (h, self.wrong_rows(node), node.g)

    # Every state one gate away
    def children(self, node: Node):
        masks = node.masks
        existing = set(masks)
        count = len(masks)
        for ki, kind in enumerate(KINDS):
            if kind == "NOT":
                pairs = ((a, None) for a in range(count))
            else:
                pairs = ((a, b) for a in range(count) for b in range(a + 1, count))
            for a, b in pairs:
                y = masks[b] if b is not None else 0
                mask = gate_value(kind, masks[a], y, self.full)
                if mask == 0 or mask == self.full or mask in existing:
                    continue
                counts = list(node.counts)
                counts[ki] += 1
                counts = tuple(counts)
                used = node.used | (1 << a)
                if b is not None:
                    used |= 1 << b
                g, _ = self.bill_info(counts)
                present = node.present | self.outputs_matched(mask)
                yield Node(node.gates + (Gate(kind, a, b),), masks + (mask,), counts, used, present, g)

    # Turn a goal state into a circuit
    def to_circuit(self, node: Node) -> Circuit:
        outputs = {}
        for j, name in enumerate(self.spec.outputs):
            on, care = self.targets[j]
            if on & care == 0:
                outputs[name] = CONST0
            elif (on | ~care) & self.full == self.full:
                outputs[name] = CONST1
            else:
                outputs[name] = next(sid for sid, m in enumerate(node.masks) if (m ^ on) & care == 0)
        return prune(Circuit(self.n, list(node.gates), outputs))


# Find cheap circuits with A star, uniform cost or greedy best first search
def synthesize(spec: Spec, cat: Catalog, *, strategy: Strategy = "astar", k: int = 3, max_gates: int = 12,
               time_limit: float = 20.0, upper_bound: float | None = None, morph: bool = True) -> SynthResult:
    if strategy not in ("astar", "ucs", "greedy"):
        raise ValueError(f"unknown strategy {strategy}")
    began = time.perf_counter()
    search = GateSearch(spec, cat, strategy, max_gates, morph)
    root = search.start()
    tie = 0
    frontier = []
    root_h = search.heuristic(root, search.gates_needed(root))
    heapq.heappush(frontier, (search.priority(root, root_h), tie, root))
    best_g: dict = {}
    found: list[Circuit] = []
    found_keys = set()
    best_cost = None
    proven = False
    expanded = 0
    generated = 0
    max_frontier = 1
    timed_out = False
    while frontier:
        if expanded % 128 == 0 and time.perf_counter() - began > time_limit:
            timed_out = True
            break
        _, _, node = heapq.heappop(frontier)
        needed = search.gates_needed(node)
        f = node.g + search.heuristic(node, needed)
        # Only collect other circuits that are as cheap as the best one
        if best_cost is not None and f > best_cost + 1e-9:
            if strategy != "greedy":
                break
            continue
        if needed == 0:
            key = frozenset(node.masks)
            if key in found_keys:
                continue
            found_keys.add(key)
            found.append(search.to_circuit(node))
            if best_cost is None or node.g < best_cost:
                best_cost = node.g
            if strategy != "greedy" and len(found) == 1:
                proven = True
            if len(found) >= k:
                break
            continue
        expanded += 1
        for child in search.children(node):
            generated += 1
            child_needed = search.gates_needed(child)
            if len(child.gates) + child_needed > max_gates:
                continue
            h = search.heuristic(child, child_needed)
            f = child.g + h
            if upper_bound is not None and f >= upper_bound - 1e-9:
                continue
            if best_cost is not None and f > best_cost + 1e-9:
                continue
            key = (frozenset(child.masks[search.n:]), child.counts)
            if best_g.get(key, float("inf")) <= child.g:
                continue
            best_g[key] = child.g
            tie += 1
            heapq.heappush(frontier, (search.priority(child, h), tie, child))
        max_frontier = max(max_frontier, len(frontier))
    if not frontier and not timed_out:
        proven = True
    # Greedy finds circuits in no cost order, so sort them
    found.sort(key=lambda c: search.bill_info(tuple(sum(1 for g in c.gates if g.kind == kd) for kd in KINDS))[0])
    # The gate limit can hide a cheaper circuit unless no cheaper bill has more slots than the limit
    if proven:
        limit_cost = best_cost if best_cost is not None else upper_bound
        if limit_cost is None or int(limit_cost / search.min_price) * MAX_SLOTS_PER_CHIP > max_gates:
            proven = False
    stats = {
        "expanded": expanded,
        "generated": generated,
        "max_frontier": max_frontier,
        "seconds": time.perf_counter() - began,
    }
    return SynthResult(found[:k], proven, stats)

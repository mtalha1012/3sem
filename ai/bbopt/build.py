import time
from dataclasses import dataclass, field
from pathlib import Path

from .cost import CostBreakdown, CostMode, cost
from .model import Catalog, Circuit, Spec
from .netlist import prune
from .parallel import lanes, run_jobs
from .place import Placement, place
from .verify import verify
from .wire import Wiring, polish, wire, wire_length, wire_overlaps

# Wire improvement methods, none skips the step
IMPROVE_METHODS = ("none", "hc", "sa", "tabu")
# Share of the build time the placement search may use, the rest goes to routing
SEARCH_SHARE = 0.3
# Wire orders tried on every placement
ROUTE_SEEDS = 2
# Tidy rounds, each keeps this many of the best boards and the weaker boards are dropped after a round
TIDY_ROUNDS = (3, 2)
# Share of the time limit the tidy stage may use
TIDY_SHARE = 0.4
# Seconds a build without a time limit may spend, mostly on routing
UNTIMED_SECONDS = 15.0


# One finished build with everything we know about it
@dataclass
class Build:
    spec: Spec
    circuit: Circuit
    placement: Placement
    wiring: Wiring
    cost: CostBreakdown
    verified: bool
    problems: list[str]
    proven_cheapest: bool
    stats: dict[str, float] = field(default_factory=dict)
    # Cost after each improvement step, empty when there was no improvement
    history: list[float] = field(default_factory=list)
    # The cost mode, price or expected
    mode: str = "price"


# Route one placement with one wire order, this is a job for a separate process
def route_job(c: Circuit, spec: Spec, q: Placement, cat: Catalog, seed: int):
    return q, wire(c, spec, q, cat, route=True, seed=seed)


# Untangle one routed board by swapping pins and gates for some seconds, also a job for a separate process
def tidy_job(c: Circuit, spec: Spec, q: Placement, w: Wiring, cat: Catalog, mode: CostMode, morph: bool, strip_aware: bool,
             seconds: float):
    from .improve import swap_search
    return swap_search(c, spec, q, w, cat, mode=mode, morph=morph, strip_aware=strip_aware, seconds=seconds)


# Route every placement with every wire order at the same time, keep the best few and tidy only those
# The tidy stage has a time limit, and it also stops when a whole sweep of changes gives nothing better
def route_choices(c: Circuit, spec: Spec, choices: list[Placement], cat: Catalog, mode: CostMode,
                  seconds: float, morph: bool, strip_aware: bool) -> tuple[Placement, Wiring]:
    from .improve import route_key
    starts = [(q, seed) for seed in range(ROUTE_SEEDS) for q in choices]
    routed = run_jobs([(route_job, c, spec, q, cat, seed) for q, seed in starts])
    boards = routed
    for keep in TIDY_ROUNDS:
        boards.sort(key=lambda r: route_key(r[0], r[1], cat, mode))
        chosen = boards[:keep]
        # Boards that are tidied one after another each get a smaller part of the time of the round
        each = max(1.0, TIDY_SHARE * seconds / len(TIDY_ROUNDS) * lanes(len(chosen)) / len(chosen))
        boards = run_jobs([(tidy_job, c, spec, q, w, cat, mode, morph, strip_aware, each) for q, w in chosen])
    best = min(boards, key=lambda r: route_key(r[0], r[1], cat, mode))
    return best[0], best[1]


# Place, wire, improve, verify and cost one logic circuit
def build_circuit(c: Circuit, spec: Spec, cat: Catalog, *, morph: bool = True, strip_aware: bool = True,
                  route: bool = True, improve: str = "none", mode: CostMode = "price", seed: int = 0,
                  iters: int = 300, time_limit: float | None = None) -> Build:
    if improve not in IMPROVE_METHODS:
        raise ValueError(f"unknown improvement method {improve}")
    start = time.perf_counter()
    # A build without a time limit still gets a fixed time for routing, so it never runs on and on
    seconds = UNTIMED_SECONDS if time_limit is None else time_limit
    c = prune(c)
    place_stats: dict = {}
    p = place(c, spec, cat, morph=morph, strip_aware=strip_aware, stats=place_stats)
    history: list[float] = []
    # Placements to route, best first
    choices = [p]
    if improve != "none":
        # Imported here because improve itself uses this pipeline
        from .improve import improve as improve_placement
        # The search gets part of the time, the rest goes to routing
        search_limit = None
        better, history = improve_placement(c, spec, p, cat, improve, iters=iters, seed=seed, mode=mode,
                                            morph=morph, strip_aware=strip_aware, time_limit=search_limit)
        # Improvement scores straight wires, so the start placement stays as the second choice if the improved one routes badly
        if route:
            choices = [better, p] if min(history) < history[0] - 1e-9 else [p]
        elif cost(better, wire(c, spec, better, cat, route=False), cat, mode).total < cost(p, wire(c, spec, p, cat, route=False), cat, mode).total:
            choices = [better]
    if route:
        p, w = route_choices(c, spec, choices, cat, mode, seconds, morph, strip_aware)
        # A last look at every wire, kept only when the board stays correct and does not get worse
        from .improve import route_key
        looked = polish(c, spec, p, cat, w)
        if verify(spec, p, looked, cat)[0] and route_key(p, looked, cat, mode) <= route_key(p, w, cat, mode):
            w = looked
    else:
        p = choices[0]
        w = wire(c, spec, p, cat, route=False)
    ok, problems = verify(spec, p, w, cat)
    breakdown = cost(p, w, cat, mode)
    stats = {
        "gates": len(c.gates),
        "chips": len(p.chips),
        "wires": len(w.wires),
        "wire_length": sum(wire_length(x) for x in w.wires),
        "wire_overlaps": w.overlaps,
        "wire_crossings": w.crossings,
        "unrouted": w.unrouted,
        "place_nodes": place_stats.get("nodes", 0),
        "place_backtracks": place_stats.get("backtracks", 0),
        "seconds": time.perf_counter() - start,
    }
    return Build(spec, c, p, w, breakdown, ok, problems, False, stats, history, mode)


# Write the statistics file, one key and value per line
def write_stats(b: Build, path: Path) -> None:
    path.write_text(stats_text(b), encoding="utf-8")


# The statistics file as text
def stats_text(b: Build) -> str:
    lines = [
        f"circuit={b.spec.name}",
        f"verified={'true' if b.verified else 'false'}",
        f"proven_cheapest={'true' if b.proven_cheapest else 'false'}",
        f"mode={b.mode}",
        f"chip_bill={placed_bill_text(b.placement)}",
        f"cost_chips={b.cost.chips:.2f}",
        f"cost_wires={b.cost.wires:.2f}",
        f"cost_risk={b.cost.risk:.2f}",
        f"cost_total={b.cost.total:.2f}",
    ]
    for key, value in b.stats.items():
        if isinstance(value, float):
            lines.append(f"{key}={value:.4f}")
        else:
            lines.append(f"{key}={value}")
    for problem in b.problems:
        lines.append(f"problem={problem}")
    lines.append("note=Failure probabilities and repair cost are our own assumptions, not measured values.")
    return "\n".join(lines) + "\n"


# Short text for the chips on the board, like 1 x 7400, 1 x 7486
def placed_bill_text(p: Placement) -> str:
    bill: dict[str, int] = {}
    for chip in p.chips:
        bill[chip.part] = bill.get(chip.part, 0) + 1
    if not bill:
        return "no chips"
    return ", ".join(f"{count} x {part}" for part, count in sorted(bill.items()))

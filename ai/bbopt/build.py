import time
from dataclasses import dataclass, field
from pathlib import Path

from .cost import CostBreakdown, CostMode, cost
from .model import Catalog, Circuit, Spec
from .netlist import prune
from .place import Placement, place
from .verify import verify
from .wire import Wiring, wire, wire_length, wire_overlaps

# Wire improvement methods, none skips the step
IMPROVE_METHODS = ("none", "hc", "sa", "tabu")
# Share of the build time the placement search may use, the rest goes to routing
SEARCH_SHARE = 0.3
# Wire orders tried on one placement while wires still cross
ROUTE_SEEDS = 4
# Seconds a build without a time limit may spend, mostly on routing
UNTIMED_SECONDS = 15.0
# Seconds a board with crossings may go past the time limit
OVERRUN = 10.0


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


# Route a placement, then untangle it by swapping pins and gates, and keep the cleanest and cheapest result
# The other placement is tried too, and while wires still cross and there is time, other wire orders as well
def route_choices(c: Circuit, spec: Spec, choices: list[Placement], cat: Catalog, mode: CostMode,
                  deadline: float | None, overrun: float, morph: bool, strip_aware: bool) -> tuple[Placement, Wiring]:
    from .improve import route_key, swap_search
    starts = [(q, seed) for seed in range(ROUTE_SEEDS) for q in choices]
    best = None
    last = 0.0
    for q, seed in starts:
        # Once a board is clean only the first wire order of the other placement is still tried
        if best is not None and best[0][:2] == (0, 0) and seed > 0:
            break
        began = time.perf_counter()
        end = None if deadline is None else deadline + (overrun if best is None or best[0][:2] != (0, 0) else 0.0)
        if best is not None and end is not None and began + last > end:
            break
        w = wire(c, spec, q, cat, route=True, seed=seed)
        last = time.perf_counter() - began
        # A clean board only searches until the time limit, one with crossings may use the extra time
        clean = w.unrouted + w.overlaps + w.crossings == 0
        until = None if deadline is None else deadline + (0.0 if clean else overrun)
        q, w = swap_search(c, spec, q, w, cat, mode=mode, morph=morph, strip_aware=strip_aware, until=until)
        key = route_key(q, w, cat, mode)
        if best is None or key < best[0]:
            best = (key, q, w)
    return best[1], best[2]


# Place, wire, improve, verify and cost one logic circuit
def build_circuit(c: Circuit, spec: Spec, cat: Catalog, *, morph: bool = True, strip_aware: bool = True,
                  route: bool = True, improve: str = "none", mode: CostMode = "price", seed: int = 0,
                  iters: int = 300, time_limit: float | None = None) -> Build:
    if improve not in IMPROVE_METHODS:
        raise ValueError(f"unknown improvement method {improve}")
    start = time.perf_counter()
    # A build without a time limit still gets a fixed time for routing, so it never runs on and on
    deadline = start + (UNTIMED_SECONDS if time_limit is None else time_limit)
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
        search_limit = None if time_limit is None else SEARCH_SHARE * time_limit
        better, history = improve_placement(c, spec, p, cat, improve, iters=iters, seed=seed, mode=mode,
                                            morph=morph, strip_aware=strip_aware, time_limit=search_limit)
        # Improvement scores straight wires, so the start placement stays as the second choice if the improved one routes badly
        if route:
            choices = [better, p] if min(history) < history[0] - 1e-9 else [p]
        elif cost(better, wire(c, spec, better, cat, route=False), cat, mode).total < cost(p, wire(c, spec, p, cat, route=False), cat, mode).total:
            choices = [better]
    if route:
        p, w = route_choices(c, spec, choices, cat, mode, deadline, OVERRUN, morph, strip_aware)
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

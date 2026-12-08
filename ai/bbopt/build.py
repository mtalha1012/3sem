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


# Place, wire, improve, verify and cost one logic circuit
def build_circuit(c: Circuit, spec: Spec, cat: Catalog, *, morph: bool = True, strip_aware: bool = True,
                  route: bool = True, improve: str = "none", mode: CostMode = "price", seed: int = 0,
                  iters: int = 300, time_limit: float | None = None) -> Build:
    if improve not in IMPROVE_METHODS:
        raise ValueError(f"unknown improvement method {improve}")
    start = time.perf_counter()
    c = prune(c)
    place_stats: dict = {}
    p = place(c, spec, cat, morph=morph, strip_aware=strip_aware, stats=place_stats)
    history: list[float] = []
    w = wire(c, spec, p, cat, route=route)
    if improve != "none":
        # Imported here because improve itself uses this pipeline
        from .improve import improve as improve_placement
        better, history = improve_placement(c, spec, p, cat, improve, iters=iters, seed=seed, mode=mode,
                                            morph=morph, strip_aware=strip_aware, time_limit=time_limit)
        # Improvement scores straight wires, so keep it only if it is also cheaper with routed wires
        better_wiring = wire(c, spec, better, cat, route=route)
        if cost(better, better_wiring, cat, mode).total < cost(p, w, cat, mode).total:
            p, w = better, better_wiring
    if route and w.unrouted + w.overlaps + w.crossings > 0:
        # Imported here because improve itself uses this pipeline
        from .improve import polish_routing
        p, w = polish_routing(c, spec, p, w, cat, seed=seed, mode=mode, morph=morph, strip_aware=strip_aware)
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

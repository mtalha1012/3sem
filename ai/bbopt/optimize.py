import time

from .build import Build, build_circuit
from .cgp import cgp_optimize
from .cost import CostMode
from .minimize import formula_circuit, sop_circuit
from .model import Catalog, Circuit, Spec
from .netlist import chip_bill, chip_cost, prune
from .place import BoardFullError, board_capacity
from .synth import synthesize

# Share of the time limit for each stage, what is left goes to placing and routing
SYNTH_SHARE = 0.15
CGP_SHARE = 0.2


# A key that is the same for two circuits with the same gates and outputs
def circuit_key(c: Circuit) -> tuple:
    return (tuple(c.gates), tuple(sorted(c.outputs.items())))


# Find the cheapest verified build by comparing several candidate circuits
def solve(spec: Spec, cat: Catalog, *, time_limit: float = 60.0, mode: CostMode = "price", morph: bool = True,
          strip_aware: bool = True, improve: str = "tabu", seed: int = 0, trace: dict | None = None) -> Build:
    began = time.perf_counter()
    stats: dict[str, float] = {}
    # Which method made each candidate, in the same order as the candidates
    sources = ["sop"]

    # Step 1, the minimized circuit and the formulas as written give first answers and a cost to beat
    starts = [prune(sop_circuit(spec))]
    if spec.exprs:
        starts.append(prune(formula_circuit(spec)))
        sources.append("formula")
    start_cost = min(chip_cost(c.gates, cat, morph) for c in starts)

    # Step 2, A star gate search with part of the time
    t = time.perf_counter()
    found = synthesize(spec, cat, strategy="astar", k=3, time_limit=SYNTH_SHARE * time_limit,
                       upper_bound=start_cost, morph=morph)
    stats["seconds_astar"] = time.perf_counter() - t
    stats["astar_expanded"] = found.stats["expanded"]
    stats["astar_proven"] = int(found.proven)
    candidates = starts + found.circuits
    sources += ["astar"] * len(found.circuits)

    # Step 3, genetic programming from the best circuit so far
    t = time.perf_counter()
    start = min(candidates, key=lambda c: (chip_cost(c.gates, cat, morph), len(c.gates)))
    cgp_time = CGP_SHARE * time_limit
    # When nothing fits on the board yet, genetic programming gets most of the time that is left
    if sum(chip_bill(start.gates, cat, morph).values()) > board_capacity(spec):
        cgp_time = max(cgp_time, 0.85 * time_limit - (time.perf_counter() - began))
    stats["seconds_cgp_budget"] = cgp_time
    evolved, cgp_history = cgp_optimize(spec, cat, start, time_limit=cgp_time, rng_seed=seed, morph=morph)
    candidates.append(evolved)
    sources.append("cgp")
    stats["seconds_cgp"] = time.perf_counter() - t

    # Step 4, drop repeated circuits but remember every method that made each one
    unique = {}
    made_by: dict[tuple, list[str]] = {}
    for c, source in zip(candidates, sources):
        c = prune(c)
        key = circuit_key(c)
        unique.setdefault(key, c)
        if source not in made_by.setdefault(key, []):
            made_by[key].append(source)
    ordered = sorted(unique.values(), key=lambda c: (chip_cost(c.gates, cat, morph), len(c.gates)))
    outcomes = ["skipped"] * len(ordered)
    stats["candidates"] = len(ordered)

    # Step 5, build candidates from cheapest chips up, and skip any whose chips alone cost more than the best build
    t = time.perf_counter()
    best: Build | None = None
    best_k = -1
    tried = skipped = too_big = 0
    for k, c in enumerate(ordered):
        chips_only = chip_cost(c.gates, cat, morph)
        if best is not None and chips_only >= best.cost.total - 1e-9:
            skipped += 1
            continue
        left = max(1.0, time_limit - (time.perf_counter() - began))
        # Dearer candidates are almost always skipped, so the time is split only with the ones as cheap as this one
        rivals = sum(1 for x in ordered[k + 1:] if chip_cost(x.gates, cat, morph) <= chips_only + 1e-9)
        per_candidate = left / (1 + rivals)
        try:
            b = build_circuit(c, spec, cat, morph=morph, strip_aware=strip_aware, improve=improve,
                              mode=mode, seed=seed, iters=2000, time_limit=per_candidate)
        except BoardFullError:
            too_big += 1
            outcomes[k] = "too_big"
            continue
        tried += 1
        outcomes[k] = "built" if b.verified else "failed"
        if b.verified and (best is None or b.cost.total < best.cost.total - 1e-9):
            best = b
            best_k = k
    stats["tried"] = tried
    stats["skipped"] = skipped
    stats["too_big"] = too_big
    stats["seconds_build"] = time.perf_counter() - t
    if best is None:
        raise BoardFullError("no candidate circuit fits on one board and verifies")

    # Step 6, the chip cost is proven lowest only if A star finished and we kept a circuit that cheap
    proven_cost = chip_cost(found.circuits[0].gates, cat, morph) if found.circuits else start_cost
    best_chips = chip_cost(best.circuit.gates, cat, morph)
    best.proven_cheapest = found.proven and mode == "price" and best_chips <= proven_cost + 1e-9
    stats["seconds"] = time.perf_counter() - began
    best.stats.update(stats)
    if trace is not None:
        outcomes[best_k] = "best"
        trace["candidates"] = [
            {"sources": made_by[circuit_key(c)], "gates": len(c.gates), "bill": chip_bill(c.gates, cat, morph),
             "chip_cost": chip_cost(c.gates, cat, morph), "outcome": outcomes[k]}
            for k, c in enumerate(ordered)
        ]
        trace["astar"] = {**found.stats, "proven": found.proven}
        trace["cgp_history"] = cgp_history["best_cost"]
    return best

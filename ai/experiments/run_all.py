import argparse
import csv
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from bbopt.build import build_circuit, placed_bill_text
from bbopt.catalog import load_catalog
from bbopt.cgp import HISTORY_STEP, cgp_optimize
from bbopt.cost import cost
from bbopt.minimize import canonical_circuit, formula_circuit, sop_circuit
from bbopt.netlist import chip_bill
from bbopt.optimize import solve
from bbopt.place import BoardFullError
from bbopt.spec_io import load_spec
from bbopt.synth import synthesize

AI_DIR = Path(__file__).resolve().parent.parent
CIRCUITS = AI_DIR / "data" / "circuits"
TEN = [
    "half_adder", "full_adder", "half_subtractor", "comparator_2bit", "decoder_2to4",
    "mux_2to1", "majority_3", "parity_even_4", "dice", "gray_to_binary",
]
FIELDS = [
    "circuit", "group", "method", "seed", "chips", "wires", "wire_length", "price_total",
    "expected_total", "seconds", "expanded", "verified", "proven", "bill", "note",
]
# Methods that give the same answer for every seed, so they run once
DETERMINISTIC = {"canonical", "sop", "formula", "astar", "ucs", "greedy"}


# One CSV row for a finished build
def build_row(name, group, method, seed, b, cat, seconds, expanded="", proven=None):
    return {
        "circuit": name, "group": group, "method": method, "seed": seed,
        "chips": len(b.placement.chips),
        "wires": len(b.wiring.wires),
        "wire_length": b.stats["wire_length"],
        "price_total": round(cost(b.placement, b.wiring, cat, "price").total, 2),
        "expected_total": round(cost(b.placement, b.wiring, cat, "expected").total, 2),
        "seconds": round(seconds, 3),
        "expanded": expanded,
        "verified": str(b.verified).lower(),
        "proven": str(b.proven_cheapest if proven is None else proven).lower(),
        "bill": placed_bill_text(b.placement),
        "note": "",
    }


# One CSV row for a circuit that could not be built
def failed_row(name, group, method, seed, cat, seconds, circuit=None, note="", expanded="", proven=False):
    chips = sum(chip_bill(circuit.gates, cat).values()) if circuit is not None else ""
    return {
        "circuit": name, "group": group, "method": method, "seed": seed, "chips": chips,
        "wires": "", "wire_length": "", "price_total": "", "expected_total": "",
        "seconds": round(seconds, 3), "expanded": expanded, "verified": "false",
        "proven": str(proven).lower(), "bill": "", "note": note,
    }


# Build a logic circuit and give its row, or a failed row if it does not fit
def try_build(name, group, method, seed, c, spec, cat, began, **kwargs):
    extra = {k: kwargs.pop(k) for k in ("expanded", "proven") if k in kwargs}
    try:
        b = build_circuit(c, spec, cat, seed=seed, **kwargs)
    except BoardFullError:
        return failed_row(name, group, method, seed, cat, time.perf_counter() - began, c,
                          "does not fit on one board", **extra), None
    return build_row(name, group, method, seed, b, cat, time.perf_counter() - began, **extra), b


# Run one experiment and return its CSV rows and any convergence data
def run_task(task):
    group, name, method, seed, limit, iters = task
    cat = load_catalog()
    spec = load_spec(CIRCUITS / f"{name}.txt")
    out = {"rows": [], "wire_history": [], "cgp_history": []}
    began = time.perf_counter()
    if group == "baseline" and method in ("canonical", "sop", "formula"):
        makers = {"canonical": canonical_circuit, "sop": sop_circuit, "formula": formula_circuit}
        c = makers[method](spec)
        row, _ = try_build(name, group, method, seed, c, spec, cat, began)
        out["rows"].append(row)
    elif method == "best" or group in ("ablation", "uncertainty"):
        options = {
            "best": {}, "no_morph": {"morph": False}, "no_strip_aware": {"strip_aware": False},
            "both_off": {"morph": False, "strip_aware": False}, "price": {"mode": "price"},
            "expected": {"mode": "expected"},
        }[method]
        try:
            b = solve(spec, cat, time_limit=limit, seed=seed, **options)
            out["rows"].append(build_row(name, group, method, seed, b, cat, time.perf_counter() - began,
                                         expanded=b.stats.get("astar_expanded", "")))
        except BoardFullError as err:
            out["rows"].append(failed_row(name, group, method, seed, cat, time.perf_counter() - began, note=str(err)))
    elif method in ("astar", "ucs", "greedy"):
        r = synthesize(spec, cat, strategy=method, time_limit=limit)
        expanded = r.stats["expanded"]
        if r.circuits:
            row, _ = try_build(name, group, method, seed, r.circuits[0], spec, cat, began,
                               expanded=expanded, proven=r.proven)
            row["seconds"] = round(r.stats["seconds"], 3)
        else:
            row = failed_row(name, group, method, seed, cat, r.stats["seconds"], note="no circuit found in time",
                             expanded=expanded, proven=r.proven)
        out["rows"].append(row)
    elif method == "cgp":
        best, hist = cgp_optimize(spec, cat, sop_circuit(spec), time_limit=limit, rng_seed=seed)
        searched = time.perf_counter() - began
        row, _ = try_build(name, group, method, seed, best, spec, cat, began)
        row["seconds"] = round(searched, 3)
        out["rows"].append(row)
        for k, value in enumerate(hist["best_cost"]):
            out["cgp_history"].append({"circuit": name, "seed": seed, "generation": k * HISTORY_STEP,
                                       "best_cost": value})
    elif group == "wire":
        row, b = try_build(name, group, method, seed, sop_circuit(spec), spec, cat, began,
                           improve=method, iters=iters)
        out["rows"].append(row)
        if b is not None:
            for step, value in enumerate(b.history):
                out["wire_history"].append({"circuit": name, "method": method, "seed": seed,
                                            "step": step, "cost": round(value, 3)})
    else:
        raise ValueError(f"unknown task {task}")
    return out


# Every experiment from the plan, as a list of tasks
def all_tasks(seeds, limit, iters):
    plan = [
        ("baseline", ["canonical", "sop", "formula", "best"]),
        ("gate_search", ["astar", "ucs", "greedy", "cgp"]),
        ("wire", ["hc", "sa", "tabu"]),
        ("ablation", ["no_morph", "no_strip_aware", "both_off"]),
        ("uncertainty", ["price", "expected"]),
    ]
    tasks = []
    for group, methods in plan:
        for name in TEN:
            for method in methods:
                for seed in ([0] if method in DETERMINISTIC else seeds):
                    tasks.append((group, name, method, seed, limit, iters))
    return tasks


# Write a list of dicts as a CSV file
def write_csv(path, rows, fields):
    with open(path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)


# Read the command line, run everything and write the CSV files
def main():
    parser = argparse.ArgumentParser(description="Run every AI project experiment")
    parser.add_argument("--quick", action="store_true", help="one seed and five seconds per run")
    parser.add_argument("--seeds", type=int, default=5)
    parser.add_argument("--time", type=float, default=60.0)
    parser.add_argument("--iters", type=int, default=1000)
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--out", type=Path, default=AI_DIR / "results")
    args = parser.parse_args()
    if args.quick:
        args.seeds, args.time, args.iters = 1, 5.0, 100
    tasks = all_tasks(list(range(args.seeds)), args.time, args.iters)
    print(f"{len(tasks)} runs, {args.time} seconds per search, {args.jobs} at a time", flush=True)
    rows, wire_history, cgp_history = [], [], []
    began = time.perf_counter()
    with ProcessPoolExecutor(max_workers=args.jobs) as pool:
        for k, out in enumerate(pool.map(run_task, tasks), 1):
            rows += out["rows"]
            wire_history += out["wire_history"]
            cgp_history += out["cgp_history"]
            r = out["rows"][0]
            print(f"[{k}/{len(tasks)} {time.perf_counter() - began:7.1f}s] {r['group']:12} {r['circuit']:16} "
                  f"{r['method']:15} seed={r['seed']} chips={r['chips']} verified={r['verified']} {r['note']}",
                  flush=True)
    args.out.mkdir(parents=True, exist_ok=True)
    write_csv(args.out / "results.csv", rows, FIELDS)
    write_csv(args.out / "wire_convergence.csv", wire_history, ["circuit", "method", "seed", "step", "cost"])
    write_csv(args.out / "cgp_convergence.csv", cgp_history, ["circuit", "seed", "generation", "best_cost"])
    print(f"wrote results to {args.out}")


if __name__ == "__main__":
    main()

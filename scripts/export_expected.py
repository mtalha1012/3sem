import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "ai"))

from bbopt.catalog import load_catalog
from bbopt.cgp import cgp_optimize
from bbopt.cost import cost
from bbopt.improve import improve, objective
from bbopt.minimize import canonical_circuit, formula_circuit, sop_circuit
from bbopt.netlist import chip_bill, chip_cost, prune
from bbopt.place import BoardFullError, place
from bbopt.spec_io import load_spec
from bbopt.synth import synthesize
from bbopt.wire import wire

# The ten circuits, in the same order as the C version tests
TEN = [
    "half_adder", "full_adder", "half_subtractor", "comparator_2bit", "decoder_2to4",
    "mux_2to1", "majority_3", "parity_even_4", "dice", "gray_to_binary",
]
# Time limit for the A star search in seconds
ASTAR_TIME = 60
# Fixed amounts of work for the random searches, so a slow computer gives the same answer
IMPROVE_STEPS = 40
CGP_GENERATIONS = 2000
RANDOM_SEED = 1
# Circuits that are worked out at the same time
WORKERS = 4


# One line of the file, the cost and crossings are dashes when there is no board
def line(name, method, c, cat, total="-", crossings="-", proven=False):
    chips = sum(chip_bill(c.gates, cat).values())
    price = chip_cost(c.gates, cat)
    return f"{name} {method} {chips} {len(c.gates)} {price:.2f} {total} {crossings} {'true' if proven else 'false'}"


# A circuit made without search, placed and routed once when it fits
def fixed_line(name, method, c, spec, cat):
    try:
        p = place(c, spec, cat)
    except BoardFullError:
        return line(name, method, c, cat)
    w = wire(c, spec, p, cat)
    return line(name, method, c, cat, f"{cost(p, w, cat).total:.2f}", w.crossings)


# The cost with straight wires after a fixed number of improvement steps
def improve_lines(name, c, spec, cat):
    try:
        p = place(c, spec, cat)
    except BoardFullError:
        return []
    lines = []
    for method in ("hc", "sa", "tabu"):
        better, _ = improve(c, spec, p, cat, method, iters=IMPROVE_STEPS, seed=RANDOM_SEED)
        lines.append(line(name, method, c, cat, f"{objective(c, spec, better, cat, 'price'):.2f}"))
    return lines


# Every line for one circuit
def circuit_lines(name):
    cat = load_catalog(ROOT / "ai" / "data" / "chips.txt")
    spec = load_spec(ROOT / "ai" / "data" / "circuits" / f"{name}.txt")
    makers = {"canonical": canonical_circuit, "sop": sop_circuit, "formula": formula_circuit}
    lines = [fixed_line(name, method, prune(make(spec)), spec, cat) for method, make in makers.items()]
    start = prune(sop_circuit(spec))
    lines += improve_lines(name, start, spec, cat)
    evolved, _ = cgp_optimize(spec, cat, start, generations=CGP_GENERATIONS, time_limit=600, rng_seed=RANDOM_SEED)
    lines.append(line(name, "cgp", prune(evolved), cat))
    r = synthesize(spec, cat, strategy="astar", time_limit=ASTAR_TIME)
    if r.circuits:
        lines.append(line(name, "astar", r.circuits[0], cat, proven=r.proven))
    return lines


# Write one line per circuit and method that the C version parity test checks
def main():
    lines = [
        "# Expected results from the Python optimizer, made by scripts/export_expected.py",
        "# Columns are circuit, method, chips, gates, chip cost, cost with wires, crossings, proven",
    ]
    with ProcessPoolExecutor(max_workers=WORKERS) as pool:
        for found in pool.map(circuit_lines, TEN):
            lines += found
            print(found[-1], flush=True)
    out = ROOT / "dsa" / "tests" / "expected.txt"
    out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()

import csv
import sys
import time
from pathlib import Path

# Let the script import bbopt when run from any folder
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from bbopt.board import hole_distance
from bbopt.catalog import load_catalog
from bbopt.minimize import formula_circuit, sop_circuit
from bbopt.place import BoardFullError, place
from bbopt.spec_io import load_spec
from bbopt.wire import wire, wire_length, wire_overlaps

AI_DIR = Path(__file__).resolve().parent.parent
CIRCUITS = AI_DIR / "data" / "circuits"
NAMES = [
    "half_adder", "full_adder", "half_subtractor", "comparator_2bit", "decoder_2to4",
    "mux_2to1", "majority_3", "parity_even_4", "dice", "gray_to_binary",
]
FIELDS = [
    "circuit", "build", "wires", "length", "best_length", "bends", "least_bends", "worst_bends",
    "crossings", "overlaps", "unrouted", "seconds",
]


# Wire one placed circuit and measure the wires
def measure(name, build, spec, circuit, cat):
    p = place(circuit, spec, cat)
    start = time.time()
    w = wire(circuit, spec, p, cat)
    seconds = time.time() - start
    bends = [len(x.path) - 2 for x in w.wires]
    # A wire whose ends are not in one row or one column needs at least one bend
    least = sum(1 for x in w.wires if x.a[0] != x.b[0] and x.a[1] != x.b[1])
    overlaps, crossings = wire_overlaps(w.wires)
    return {
        "circuit": name,
        "build": build,
        "wires": len(w.wires),
        "length": sum(wire_length(x) for x in w.wires),
        "best_length": sum(hole_distance(x.a, x.b) for x in w.wires),
        "bends": sum(bends),
        "least_bends": least,
        "worst_bends": max(bends, default=0),
        "crossings": crossings,
        "overlaps": overlaps + w.overlaps,
        "unrouted": w.unrouted,
        "seconds": round(seconds, 1),
    }


# Wire every circuit as a formula and as a sum of products, print a table and save it
def main():
    cat = load_catalog(AI_DIR / "data" / "chips.txt")
    only = sys.argv[1].split(",") if len(sys.argv) > 1 else NAMES
    rows = []
    print(" ".join(FIELDS))
    for name in only:
        spec = load_spec(CIRCUITS / f"{name}.txt")
        for build, make in (("formula", formula_circuit), ("sop", sop_circuit)):
            try:
                row = measure(name, build, spec, make(spec), cat)
            except BoardFullError:
                continue
            rows.append(row)
            print(" ".join(str(row[f]) for f in FIELDS), flush=True)
    totals = {f: sum(r[f] for r in rows) for f in FIELDS[2:]}
    print("total", " ".join(f"{f}={round(v, 1)}" for f, v in totals.items()))
    out = AI_DIR / "results" / "wire_bench.csv"
    with open(out, "w", newline="") as f:
        writer = csv.DictWriter(f, FIELDS)
        writer.writeheader()
        writer.writerows(rows)


if __name__ == "__main__":
    main()

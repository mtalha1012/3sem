import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "ai"))

from bbopt.build import build_circuit
from bbopt.catalog import load_catalog
from bbopt.minimize import canonical_circuit, formula_circuit, sop_circuit
from bbopt.netlist import chip_bill, chip_cost, prune
from bbopt.place import BoardFullError
from bbopt.spec_io import load_spec
from bbopt.synth import synthesize

# The ten circuits, in the same order as the C version tests
TEN = [
    "half_adder", "full_adder", "half_subtractor", "comparator_2bit", "decoder_2to4",
    "mux_2to1", "majority_3", "parity_even_4", "kmap_1", "kmap_2",
]
# Time limit for the A star search in seconds
ASTAR_TIME = 60


# One line for a circuit made without search, with the full build cost when it fits
def fixed_line(name, method, c, spec, cat):
    c = prune(c)
    chips = sum(chip_bill(c.gates, cat).values())
    price = chip_cost(c.gates, cat)
    try:
        total = f"{build_circuit(c, spec, cat).cost.total:.2f}"
    except BoardFullError:
        total = "-"
    return f"{name} {method} {chips} {price:.2f} {total} false"


# Write one line per circuit and method that the C version parity test checks
def main():
    cat = load_catalog(ROOT / "ai" / "data" / "chips.txt")
    lines = [
        "# Expected results from the Python optimizer, made by scripts/export_expected.py",
        "# Columns are circuit, method, chips, chip cost, full cost or a dash, proven",
    ]
    makers = {"canonical": canonical_circuit, "sop": sop_circuit, "formula": formula_circuit}
    for name in TEN:
        spec = load_spec(ROOT / "ai" / "data" / "circuits" / f"{name}.txt")
        for method, make in makers.items():
            lines.append(fixed_line(name, method, make(spec), spec, cat))
        r = synthesize(spec, cat, strategy="astar", time_limit=ASTAR_TIME)
        if r.circuits:
            best = r.circuits[0]
            chips = sum(chip_bill(best.gates, cat).values())
            price = chip_cost(best.gates, cat)
            lines.append(f"{name} astar {chips} {price:.2f} - {'true' if r.proven else 'false'}")
        print(lines[-1], flush=True)
    out = ROOT / "dsa" / "tests" / "expected.txt"
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()

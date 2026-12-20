import argparse
import csv
from collections import defaultdict
from pathlib import Path
from statistics import mean

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

from bbopt.catalog import load_catalog

AI_DIR = Path(__file__).resolve().parent.parent
TEN = [
    "half_adder", "full_adder", "half_subtractor", "comparator_2bit", "decoder_2to4",
    "mux_2to1", "majority_3", "parity_even_4", "dice", "gray_to_binary",
]
# Categorical colours in a fixed order that stays readable for colour blind readers
SERIES = ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"]
INK = "#191919"
INK_SOFT = "#666666"
GRID = "#e7e7e7"
AXIS = "#c2c2c2"


# Read a CSV file into a list of dicts
def read_csv(path):
    with open(path, encoding="utf-8") as f:
        return list(csv.DictReader(f))


# Quiet axes with a light grid behind the data
def style_axes(ax):
    ax.set_facecolor("white")
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(AXIS)
    ax.tick_params(colors=INK_SOFT, labelsize=9)
    ax.yaxis.grid(True, color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)


# Short circuit names for the x axis
def short(name):
    return name.replace("_", " ").replace("comparator 2bit", "comparator").replace("decoder 2to4", "decoder")


# Mean of one numeric column for each circuit and method, ignoring empty cells
def mean_by(rows, column, group=None):
    values = defaultdict(list)
    for r in rows:
        if group and r["group"] != group:
            continue
        if r[column] != "":
            values[(r["circuit"], r["method"])].append(float(r[column]))
    return {key: mean(v) for key, v in values.items()}


# Grouped bars, one group per circuit and one bar per method
def grouped_bars(ax, data, methods, labels, hatched=frozenset()):
    width = 0.8 / len(methods)
    for k, method in enumerate(methods):
        xs, ys, hatch_xs, hatch_ys = [], [], [], []
        for i, name in enumerate(TEN):
            if (name, method) not in data:
                continue
            x = i - 0.4 + width * (k + 0.5)
            if (name, method) in hatched:
                hatch_xs.append(x)
                hatch_ys.append(data[(name, method)])
            else:
                xs.append(x)
                ys.append(data[(name, method)])
        ax.bar(xs, ys, width, color=SERIES[k], edgecolor="white", linewidth=1, label=labels[k])
        ax.bar(hatch_xs, hatch_ys, width, color="white", edgecolor=SERIES[k], hatch="////", linewidth=1)
    ax.set_xticks(range(len(TEN)))
    ax.set_xticklabels([short(n) for n in TEN], rotation=25, ha="right", color=INK)


# Chips per circuit for each way of choosing gates
def plot_chips(rows, out):
    methods = ["canonical", "sop", "formula", "astar", "cgp", "best"]
    labels = ["Canonical AND OR NOT", "Minimized SOP", "Formula as written", "A star", "CGP from SOP",
              "Whole build search"]
    data = mean_by([r for r in rows if r["group"] in ("baseline", "gate_search")], "chips")
    too_big = {(r["circuit"], r["method"]) for r in rows if r["note"] == "does not fit on one board"}
    fig, ax = plt.subplots(figsize=(12, 4.6), dpi=150)
    style_axes(ax)
    grouped_bars(ax, data, methods, labels, hatched=too_big)
    ax.set_ylabel("Chips", color=INK_SOFT)
    ax.set_title("Chips needed per circuit", loc="left", color=INK, fontsize=12, pad=18)
    ax.text(0, 1.01, "Hatched bars do not fit on one 830 point board, a missing bar means no circuit was found in time",
            transform=ax.transAxes, color=INK_SOFT, fontsize=8, va="bottom")
    ax.legend(frameon=False, fontsize=9, ncol=6, loc="upper center", bbox_to_anchor=(0.5, -0.28), labelcolor=INK)
    fig.tight_layout()
    fig.savefig(out / "chips_per_circuit.png")
    plt.close(fig)


# Price of the chips in a bill written like 1 x 7400, 1 x 7486
def bill_price(bill, cat):
    total = 0.0
    for item in bill.split(", "):
        count, part = item.split(" x ")
        total += int(count) * cat.chips[part].price
    return total


# Best wire cost so far relative to the start, for hill climbing, annealing and tabu search
def plot_wire_convergence(history, rows, out):
    cat = load_catalog()
    methods = ["hc", "sa", "tabu"]
    labels = {"hc": "Hill climbing", "sa": "Simulated annealing", "tabu": "Tabu search"}
    # Moves never change the chips, so the wire cost is the total minus the chip prices
    chip_part = {(r["circuit"], r["method"], r["seed"]): bill_price(r["bill"], cat)
                 for r in rows if r["group"] == "wire" and r["bill"]}
    series = defaultdict(list)
    for r in history:
        series[(r["circuit"], r["method"], r["seed"])].append((int(r["step"]), float(r["cost"])))
    longest = max((len(v) for v in series.values()), default=0)
    fig, ax = plt.subplots(figsize=(8, 4.4), dpi=150)
    style_axes(ax)
    for k, method in enumerate(methods):
        runs = []
        for key, points in series.items():
            if key[1] != method or key not in chip_part:
                continue
            wires = [cost - chip_part[key] for _, cost in sorted(points)]
            best = []
            for value in wires:
                best.append(min(value, best[-1]) if best else value)
            runs.append([value / best[0] for value in best])
        if not runs:
            continue
        curve = []
        for step in range(longest):
            # A run that stopped early keeps its last cost
            curve.append(100 * (mean(run[min(step, len(run) - 1)] for run in runs) - 1))
        ax.plot(range(longest), curve, color=SERIES[k], linewidth=2, label=labels[method])
        ax.annotate(labels[method], (longest - 1, curve[-1]), xytext=(4, 0), textcoords="offset points",
                    color=INK, fontsize=8, va="center")
    ax.set_xlabel("Step", color=INK_SOFT)
    ax.set_ylabel("Best wire cost so far, percent change", color=INK_SOFT)
    ax.set_title("Wire improvement, average over circuits and seeds", loc="left", color=INK, fontsize=12, pad=18)
    ax.text(0, 1.01, "Wire cost is the total cost minus the chips, straight wire lengths as used by the search",
            transform=ax.transAxes, color=INK_SOFT, fontsize=8, va="bottom")
    ax.set_xlim(0, longest * 1.18)
    ax.legend(frameon=False, fontsize=9, labelcolor=INK, loc="upper right")
    fig.tight_layout()
    fig.savefig(out / "wire_convergence.png")
    plt.close(fig)


# Best chip cost over generations of genetic programming, seed 0
def plot_cgp(history, out):
    picks = ["full_adder", "comparator_2bit", "parity_even_4", "dice"]
    fig, ax = plt.subplots(figsize=(8, 4.4), dpi=150)
    style_axes(ax)
    for k, name in enumerate(picks):
        points = sorted((int(r["generation"]), float(r["best_cost"])) for r in history
                        if r["circuit"] == name and r["seed"] == "0")
        if not points:
            continue
        xs, ys = zip(*points)
        ax.step(xs, ys, where="post", color=SERIES[k], linewidth=2, label=short(name))
    ax.set_xlabel("Generation", color=INK_SOFT)
    ax.set_ylabel("Chip cost of the best circuit, PKR", color=INK_SOFT)
    ax.set_title("Genetic programming from the SOP circuit, seed 0", loc="left", color=INK, fontsize=12)
    ax.legend(frameon=False, fontsize=9, labelcolor=INK)
    fig.tight_layout()
    fig.savefig(out / "cgp_convergence.png")
    plt.close(fig)


# Extra cost when gate morphing or strip aware placement is turned off
def plot_ablation(rows, out):
    base = mean_by([r for r in rows if r["group"] == "baseline" and r["method"] == "best"], "price_total")
    other = mean_by([r for r in rows if r["group"] == "ablation"], "price_total")
    methods = ["no_morph", "no_strip_aware", "both_off"]
    labels = ["No gate morphing", "No strip aware placement", "Both off"]
    data = {}
    for (name, method), value in other.items():
        if (name, "best") in base:
            data[(name, method)] = value - base[(name, "best")]
    fig, ax = plt.subplots(figsize=(12, 4.6), dpi=150)
    style_axes(ax)
    grouped_bars(ax, data, methods, labels)
    ax.axhline(0, color=AXIS, linewidth=1)
    ax.set_ylabel("Extra cost over the full method, PKR", color=INK_SOFT)
    ax.set_title("What each idea saves", loc="left", color=INK, fontsize=12, pad=18)
    ax.text(0, 1.01, "Extra cost when the idea is turned off, a missing bar means no difference",
            transform=ax.transAxes, color=INK_SOFT, fontsize=8, va="bottom")
    ax.legend(frameon=False, fontsize=9, ncol=3, loc="upper center", bbox_to_anchor=(0.5, -0.28), labelcolor=INK)
    fig.tight_layout()
    fig.savefig(out / "ablation.png")
    plt.close(fig)


# Markdown table of the three tree searches
def search_table(rows, out):
    lines = ["| Circuit | Method | Chips | Nodes expanded | Seconds | Proven |", "|---|---|---|---|---|---|"]
    for name in TEN:
        for method in ("astar", "ucs", "greedy"):
            for r in rows:
                if r["group"] == "gate_search" and r["circuit"] == name and r["method"] == method:
                    chips = r["chips"] or "none found"
                    lines.append(f"| {name} | {method} | {chips} | {r['expanded']} | {r['seconds']} | {r['proven']} |")
    (out / "search_table.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


# Markdown table comparing the canonical, SOP and best builds
def baseline_table(rows, out):
    chips = mean_by([r for r in rows if r["group"] == "baseline"], "chips")
    totals = mean_by([r for r in rows if r["group"] == "baseline"], "price_total")
    lines = ["| Circuit | Canonical chips | SOP chips | Formula chips | Best chips | SOP total PKR | Best total PKR |",
             "|---|---|---|---|---|---|---|"]
    for name in TEN:
        cells = []
        for method in ("canonical", "sop", "formula", "best"):
            value = chips.get((name, method))
            cells.append("" if value is None else f"{value:g}")
        sop_total = totals.get((name, "sop"))
        best_total = totals.get((name, "best"))
        cells.append("does not fit" if sop_total is None else f"{sop_total:.2f}")
        cells.append("" if best_total is None else f"{best_total:.2f}")
        lines.append(f"| {name} | " + " | ".join(cells) + " |")
    (out / "baseline_table.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


# Markdown table that shows whether expected cost mode picks a different build
def uncertainty_table(rows, out):
    by = defaultdict(dict)
    for r in rows:
        if r["group"] == "uncertainty":
            by[(r["circuit"], r["seed"])][r["method"]] = r
    lines = ["| Circuit | Seed | Price mode bill | Expected mode bill | Same build | Expected total PKR |",
             "|---|---|---|---|---|---|"]
    for (name, seed), pair in sorted(by.items(), key=lambda item: (TEN.index(item[0][0]), item[0][1])):
        price = pair.get("price", {})
        expected = pair.get("expected", {})
        same = price.get("bill") == expected.get("bill") and price.get("wires") == expected.get("wires")
        lines.append(f"| {name} | {seed} | {price.get('bill', '')} | {expected.get('bill', '')} | "
                     f"{'yes' if same else 'no'} | {expected.get('expected_total', '')} |")
    lines.append("")
    lines.append("Failure probabilities and repair cost are our own assumptions, not measured values.")
    (out / "uncertainty_table.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


# Read the results and write every chart and table
def main():
    parser = argparse.ArgumentParser(description="Make charts from the experiment results")
    parser.add_argument("--dir", type=Path, default=AI_DIR / "results" / "final")
    args = parser.parse_args()
    rows = read_csv(args.dir / "results.csv")
    plot_chips(rows, args.dir)
    plot_wire_convergence(read_csv(args.dir / "wire_convergence.csv"), rows, args.dir)
    plot_cgp(read_csv(args.dir / "cgp_convergence.csv"), args.dir)
    plot_ablation(rows, args.dir)
    search_table(rows, args.dir)
    baseline_table(rows, args.dir)
    uncertainty_table(rows, args.dir)
    print(f"wrote charts and tables to {args.dir}")


if __name__ == "__main__":
    main()

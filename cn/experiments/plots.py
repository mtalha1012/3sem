import argparse
import csv
from collections import defaultdict
from pathlib import Path
from statistics import mean, stdev

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

CN_DIR = Path(__file__).resolve().parent.parent
SOLVERS = ["nrm_rank", "grc_rank", "rw_rank", "ts_meta", "bt_only", "csp_only", "csp_tabu"]
TOPOLOGIES = ["waxman100", "geant"]
TOPOLOGY_NAMES = {"waxman100": "Waxman, 100 nodes", "geant": "GEANT, 40 nodes"}
# Categorical colours in the same fixed order as the AI charts
SERIES = ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647"]
INK = "#191919"
INK_SOFT = "#666666"
GRID = "#e7e7e7"
AXIS = "#c2c2c2"


# Read the results file, keeping only rows that finished
def read_rows(path):
    with open(path, encoding="utf-8") as f:
        return [r for r in csv.DictReader(f) if not r["note"] and r["acceptance_rate"]]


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


# Mean and standard deviation of one column for each solver and topology in the main group
def stats_by(rows, column):
    values = defaultdict(list)
    for r in rows:
        if r["group"] == "main":
            values[(r["solver"], r["topology"])].append(float(r[column]))
    return {key: (mean(v), stdev(v) if len(v) > 1 else 0.0, len(v)) for key, v in values.items()}


# Grouped bars, one group per topology and one bar per solver, with error bars across seeds
def grouped_bars(rows, column, title, ylabel, path, log=False):
    data = stats_by(rows, column)
    solvers = [s for s in SOLVERS if any((s, t) in data for t in TOPOLOGIES)]
    fig, ax = plt.subplots(figsize=(9, 4.6))
    width = 0.8 / max(1, len(solvers))
    for k, solver in enumerate(solvers):
        xs, ys, errs = [], [], []
        for i, topology in enumerate(TOPOLOGIES):
            if (solver, topology) in data:
                m, s, _ = data[(solver, topology)]
                xs.append(i + (k - (len(solvers) - 1) / 2) * width)
                ys.append(m)
                errs.append(s)
        ax.bar(xs, ys, width * 0.92, yerr=errs, color=SERIES[k % len(SERIES)], label=solver,
               error_kw={"ecolor": INK_SOFT, "elinewidth": 1, "capsize": 2})
    ax.set_xticks(range(len(TOPOLOGIES)))
    ax.set_xticklabels([TOPOLOGY_NAMES[t] for t in TOPOLOGIES], color=INK)
    ax.set_ylabel(ylabel, color=INK)
    if log:
        ax.set_yscale("log")
    style_axes(ax)
    ax.set_title(title, color=INK, loc="left", fontsize=12, pad=18)
    ax.text(0, 1.01, "Mean over seeds, bars show one standard deviation", transform=ax.transAxes,
            color=INK_SOFT, fontsize=9)
    ax.legend(frameon=False, fontsize=8, ncol=7, loc="upper center", bbox_to_anchor=(0.5, -0.1))
    fig.tight_layout()
    fig.savefig(path, dpi=160, bbox_inches="tight")
    plt.close(fig)
    print(f"wrote {path}")


# Acceptance against arrival rate on the Waxman network, the default rate comes from the main group
def load_chart(rows, path):
    values = defaultdict(list)
    for r in rows:
        if r["topology"] != "waxman100":
            continue
        if r["group"] == "load" or float(r["rate"]) == 0.04:
            values[(r["solver"], float(r["rate"]))].append(float(r["acceptance_rate"]))
    solvers = [s for s in ["nrm_rank", "ts_meta", "csp_tabu"] if any(k[0] == s for k in values)]
    if not solvers:
        return
    fig, ax = plt.subplots(figsize=(7, 4.4))
    for solver in solvers:
        rates = sorted(rate for s, rate in values if s == solver)
        ax.plot(rates, [mean(values[(solver, r)]) for r in rates], marker="o", linewidth=2,
                color=SERIES[SOLVERS.index(solver) % len(SERIES)], label=solver)
    ax.set_xlabel("Arrival rate, requests per time unit", color=INK)
    ax.set_ylabel("Acceptance rate", color=INK)
    style_axes(ax)
    ax.set_title("Acceptance as the load grows", color=INK, loc="left", fontsize=12, pad=18)
    ax.text(0, 1.01, "Waxman network, mean over seeds", transform=ax.transAxes, color=INK_SOFT, fontsize=9)
    ax.legend(frameon=False, fontsize=9)
    fig.tight_layout()
    fig.savefig(path, dpi=160, bbox_inches="tight")
    plt.close(fig)
    print(f"wrote {path}")


# Markdown table of means and standard deviations for the report
def write_table(rows, path):
    columns = [("acceptance_rate", "Acceptance", 3), ("long_term_time_r2c_ratio", "Long term R/C", 3),
               ("avg_r2c_ratio", "Average R/C", 3), ("seconds_per_request", "Seconds per request", 4)]
    stats = {c: stats_by(rows, c) for c, _, _ in columns}
    lines = ["| Topology | Solver | Runs | " + " | ".join(name for _, name, _ in columns) + " |",
             "|---|---|---|" + "---|" * len(columns)]
    for topology in TOPOLOGIES:
        for solver in SOLVERS:
            key = (solver, topology)
            if key not in stats["acceptance_rate"]:
                continue
            cells = []
            for column, _, digits in columns:
                m, s, _ = stats[column][key]
                cells.append(f"{m:.{digits}f} ± {s:.{digits}f}")
            runs = stats["acceptance_rate"][key][2]
            lines.append(f"| {TOPOLOGY_NAMES[topology]} | {solver} | {runs} | " + " | ".join(cells) + " |")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"wrote {path}")


# Read the results and write every chart and table next to them
def main():
    parser = argparse.ArgumentParser(description="Charts and tables for the CN experiments")
    parser.add_argument("--dir", type=Path, default=CN_DIR / "results" / "final")
    args = parser.parse_args()
    rows = read_rows(args.dir / "results.csv")
    grouped_bars(rows, "acceptance_rate", "Share of requests accepted", "Acceptance rate", args.dir / "acceptance.png")
    grouped_bars(rows, "long_term_time_r2c_ratio", "Revenue to cost over the whole run", "Long term revenue to cost",
                 args.dir / "r2c.png")
    grouped_bars(rows, "seconds_per_request", "Time to solve one request", "Seconds, log scale",
                 args.dir / "time.png", log=True)
    load_chart(rows, args.dir / "load.png")
    write_table(rows, args.dir / "table.md")


if __name__ == "__main__":
    main()

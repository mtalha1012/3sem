import argparse
import csv
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

CN_DIR = Path(__file__).resolve().parent.parent
VIRNE_MAIN = CN_DIR / "virne" / "main.py"
GEANT = CN_DIR / "virne" / "datasets" / "topology" / "Geant.gml"

# Virne solvers from the design, Virne tabu search, then our three
BASELINES = ["nrm_rank", "grc_rank", "rw_rank", "ts_meta"]
OURS = ["bt_only", "csp_only", "csp_tabu"]
TOPOLOGIES = ["waxman100", "geant"]
# Arrival rates for the load sweep, above the default rate
LOAD_RATES = [0.06, 0.08]
LOAD_SOLVERS = ["nrm_rank", "ts_meta", "csp_tabu"]
SUMMARY_COLUMNS = ["acceptance_rate", "avg_r2c_ratio", "long_term_time_r2c_ratio", "long_term_r2c_ratio",
                   "total_revenue", "total_cost", "clock_running_time"]
FIELDS = ["group", "solver", "topology", "rate", "seed", "requests"] + SUMMARY_COLUMNS + ["seconds_per_request", "note"]


# Every run as a tuple of group, solver, topology, arrival rate and seed
def all_tasks(solvers, seeds, load):
    tasks = []
    for solver in solvers:
        for topology in TOPOLOGIES:
            for seed in seeds:
                tasks.append(("main", solver, topology, 0.04, seed))
    if load:
        for solver in LOAD_SOLVERS:
            for rate in LOAD_RATES:
                for seed in seeds:
                    tasks.append(("load", solver, "waxman100", rate, seed))
    return tasks


# The keys of runs that finished cleanly in an earlier results file
def finished_keys(path):
    done = set()
    if not path.exists():
        return done
    with open(path, encoding="utf-8") as f:
        for row in csv.DictReader(f):
            if row["note"] or not row["acceptance_rate"]:
                continue
            done.add((row["group"], row["solver"], row["topology"], float(row["rate"]), int(row["seed"])))
    return done


# The tasks that are not finished yet
def remaining_tasks(tasks, path):
    done = finished_keys(path)
    return [t for t in tasks if t not in done]


# Start a new results file, or keep the old rows when resuming
def prepare_results(path, resume):
    if resume and path.exists():
        return
    with open(path, "w", newline="", encoding="utf-8") as f:
        csv.DictWriter(f, fieldnames=FIELDS).writeheader()


# The Hydra overrides for one run
def overrides(task, requests, out):
    group, solver, topology, rate, seed = task
    run_id = f"{group}-{topology}-r{rate}-s{seed}"
    args = [
        f"solver.solver_name={solver}",
        f"experiment.seed={seed}",
        f"experiment.run_id={run_id}",
        f"experiment.save_root_dir={(out / 'virne').as_posix()}",
        f"v_sim_setting.num_v_nets={requests}",
        f"v_sim_setting.arrival_rate.rate={rate}",
        "training.use_cuda=false",
        "logger.backends=[console]",
    ]
    if topology == "geant":
        args.append(f"+p_net_setting.topology.file_path={GEANT.as_posix()}")
    return run_id, args


# Run Virne once and return its summary as one CSV row
def run_task(task, requests, out):
    group, solver, topology, rate, seed = task
    run_id, args = overrides(task, requests, out)
    work = out / "work" / f"{solver}-{run_id}"
    work.mkdir(parents=True, exist_ok=True)
    row = {"group": group, "solver": solver, "topology": topology, "rate": rate, "seed": seed,
           "requests": requests, "note": ""}
    log = work / "virne.log"
    with open(log, "w", encoding="utf-8") as f:
        done = subprocess.run([sys.executable, str(VIRNE_MAIN), *args], cwd=work, stdout=f, stderr=subprocess.STDOUT,
                              env={**os.environ, "PYTHONIOENCODING": "utf-8"})
    summary = out / "virne" / solver / run_id / "summary.csv"
    if done.returncode != 0 or not summary.exists():
        row["note"] = f"failed with code {done.returncode}, see {log}"
        return row
    # Virne quietly makes a random topology when the file fails to load, so check that it really loaded
    if topology == "geant" and "Loaded topology from GML file" not in log.read_text(encoding="utf-8"):
        row["note"] = f"GEANT did not load, see {log}"
        return row
    with open(summary, encoding="utf-8") as f:
        values = next(csv.DictReader(f))
    for column in SUMMARY_COLUMNS:
        row[column] = values.get(column, "")
    row["seconds_per_request"] = round(float(values["clock_running_time"]) / requests, 4)
    return row


# Read the command line, run every task and append each result as it finishes
def main():
    parser = argparse.ArgumentParser(description="Run every CN experiment through Virne")
    parser.add_argument("--quick", action="store_true", help="one seed, 50 requests, baselines and ours")
    parser.add_argument("--seeds", type=int, default=5)
    parser.add_argument("--requests", type=int, default=1000)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--solvers", nargs="*", default=BASELINES + OURS)
    parser.add_argument("--no-load", action="store_true", help="skip the arrival rate sweep")
    parser.add_argument("--resume", action="store_true", help="keep finished rows in results.csv and run only the rest")
    parser.add_argument("--out", type=Path, default=CN_DIR / "results" / "run")
    args = parser.parse_args()
    if args.quick:
        args.seeds, args.requests, args.no_load = 1, 50, True
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=True)
    tasks = all_tasks(args.solvers, list(range(args.seeds)), not args.no_load)
    results = args.out / "results.csv"
    if args.resume:
        tasks = remaining_tasks(tasks, results)
    print(f"{len(tasks)} runs of {args.requests} requests, {args.jobs} at a time", flush=True)
    prepare_results(results, args.resume)
    began = time.perf_counter()
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = [pool.submit(run_task, t, args.requests, args.out) for t in tasks]
        for k, future in enumerate(futures, 1):
            row = future.result()
            with open(results, "a", newline="", encoding="utf-8") as f:
                csv.DictWriter(f, fieldnames=FIELDS).writerow(row)
            print(f"[{k}/{len(tasks)} {time.perf_counter() - began:7.0f}s] {row['group']:5} {row['solver']:9} "
                  f"{row['topology']:9} rate={row['rate']} seed={row['seed']} "
                  f"accept={row.get('acceptance_rate', '')} r2c={row.get('long_term_time_r2c_ratio', '')} "
                  f"{row['note']}", flush=True)
    print(f"wrote {results}")


if __name__ == "__main__":
    main()

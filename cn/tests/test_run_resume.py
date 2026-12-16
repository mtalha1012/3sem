import csv
import importlib.util
from pathlib import Path

# Load the experiment script by its path, it is a script and not a package
RUN_PATH = Path(__file__).resolve().parent.parent / "experiments" / "run.py"
spec = importlib.util.spec_from_file_location("run_script", RUN_PATH)
run = importlib.util.module_from_spec(spec)
spec.loader.exec_module(run)


# Write a results file from a list of row dictionaries
def write_rows(path, rows):
    with open(path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=run.FIELDS)
        writer.writeheader()
        for row in rows:
            writer.writerow(row)


# One result row, finished unless a note is given
def row(solver, seed, note="", accept="0.9"):
    return {"group": "main", "solver": solver, "topology": "waxman100", "rate": 0.04, "seed": seed,
            "requests": 1000, "acceptance_rate": accept, "note": note}


def test_missing_file_means_nothing_is_done(tmp_path):
    assert run.finished_keys(tmp_path / "none.csv") == set()


def test_only_clean_rows_count_as_finished(tmp_path):
    path = tmp_path / "results.csv"
    write_rows(path, [row("nrm_rank", 0), row("nrm_rank", 1, note="failed with code 1"), row("nrm_rank", 2, accept="")])
    assert run.finished_keys(path) == {("main", "nrm_rank", "waxman100", 0.04, 0)}


def test_finished_tasks_are_skipped(tmp_path):
    path = tmp_path / "results.csv"
    write_rows(path, [row("nrm_rank", 0)])
    tasks = [("main", "nrm_rank", "waxman100", 0.04, 0), ("main", "nrm_rank", "waxman100", 0.04, 1)]
    assert run.remaining_tasks(tasks, path) == [tasks[1]]


def test_resume_keeps_old_rows_and_header(tmp_path):
    path = tmp_path / "results.csv"
    write_rows(path, [row("nrm_rank", 0)])
    run.prepare_results(path, resume=True)
    with open(path, encoding="utf-8") as f:
        assert len(list(csv.DictReader(f))) == 1


def test_fresh_start_wipes_old_rows(tmp_path):
    path = tmp_path / "results.csv"
    write_rows(path, [row("nrm_rank", 0)])
    run.prepare_results(path, resume=False)
    with open(path, encoding="utf-8") as f:
        assert list(csv.DictReader(f)) == []

import multiprocessing
import os
from concurrent.futures import ProcessPoolExecutor


# How many of the jobs run at the same moment, one when they run one after another
def lanes(count: int) -> int:
    if os.environ.get("BBOPT_PARALLEL") != "1" or count < 2 or (os.cpu_count() or 1) < 2:
        return 1
    return min(count, os.cpu_count() or 1)


# Run each job in its own process and give the answers in the same order as the jobs
# A job is a function followed by its arguments, the function must sit at the top of a module
# When processes cannot start, the jobs run one after another instead
def run_jobs(jobs: list[tuple]) -> list:
    # Separate processes only start when asked for, a small server may not allow them
    if os.environ.get("BBOPT_PARALLEL") != "1" or len(jobs) < 2 or (os.cpu_count() or 1) < 2:
        return [job[0](*job[1:]) for job in jobs]
    # Fixed hash seed so every process orders its sets the same way
    old = os.environ.get("PYTHONHASHSEED")
    os.environ["PYTHONHASHSEED"] = "0"
    try:
        workers = min(len(jobs), os.cpu_count() or 1)
        with ProcessPoolExecutor(max_workers=workers, mp_context=multiprocessing.get_context("spawn")) as pool:
            futures = [pool.submit(job[0], *job[1:]) for job in jobs]
            return [f.result() for f in futures]
    except Exception:
        return [job[0](*job[1:]) for job in jobs]
    finally:
        if old is None:
            os.environ.pop("PYTHONHASHSEED", None)
        else:
            os.environ["PYTHONHASHSEED"] = old

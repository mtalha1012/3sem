import threading
import time

# The studio module comes first, it makes sure Virne can be imported
from . import vne
from virne.core.environment import SolutionStepEnvironment
from virne.system.base_system import BaseSystem


# One short online simulation through the Virne environment, run in a background thread
class Simulation:
    def __init__(self, solvers, requests, seed, topology):
        self.solvers = list(solvers)
        self.requests = requests
        self.seed = seed
        self.topology = topology
        self.lock = threading.Lock()
        self.stop_asked = False
        self.running = False
        self.error = ""
        self.began = 0.0
        self.seconds = 0.0
        self.series = {name: [] for name in self.solvers}
        self.thread = None

    # Start the background thread
    def start(self):
        self.running = True
        self.began = time.perf_counter()
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()

    # Ask the thread to stop after the request it is on
    def stop(self):
        self.stop_asked = True

    # Build an environment and a solver for each solver, all with the same requests
    def build(self):
        runs = []
        for name in self.solvers:
            config = vne.make_config(solver=name, seed=self.seed, topology=self.topology, requests=self.requests)
            tools = vne.Toolkit(config)
            p_net, simulator = BaseSystem.load_dataset(tools.logger, config)
            env = SolutionStepEnvironment(p_net, simulator, tools.controller, tools.recorder, tools.counter,
                                          tools.logger, config)
            solver = vne.SolverRegistry.get(name)(tools.controller, tools.recorder, tools.counter, tools.logger,
                                                  config)
            instance = env.reset(self.seed)
            runs.append({"name": name, "env": env, "solver": solver, "instance": instance, "done": False})
        return runs

    # Take turns, one request per solver, so both charts grow together
    def run(self):
        try:
            runs = self.build()
            while not self.stop_asked and not all(r["done"] for r in runs):
                for r in runs:
                    if not r["done"]:
                        self.step(r)
        except Exception as error:
            self.error = f"{type(error).__name__}: {error}"
        finally:
            self.seconds = time.perf_counter() - self.began
            self.running = False

    # Solve one request with one solver and record the running numbers
    def step(self, r):
        began = time.perf_counter()
        solution = r["solver"].solve(r["instance"])
        seconds = time.perf_counter() - began
        r["instance"], _, r["done"], info = r["env"].step(solution)
        count = int(info["v_net_count"])
        point = {
            "n": count,
            "accepted": bool(solution["result"]),
            "acceptance": round(info["success_count"] / count, 4) if count else 0.0,
            "r2c": round(float(info["long_term_r2c_ratio"]), 4),
            "seconds": round(seconds, 4),
        }
        with self.lock:
            self.series[r["name"]].append(point)

    # The progress as JSON
    def progress(self):
        with self.lock:
            series = {name: list(points) for name, points in self.series.items()}
        seconds = self.seconds if not self.running else time.perf_counter() - self.began
        return {
            "running": self.running,
            "stopped": self.stop_asked,
            "error": self.error,
            "solvers": self.solvers,
            "requests": self.requests,
            "seed": self.seed,
            "topology": self.topology,
            "seconds": round(seconds, 2),
            "series": series,
        }

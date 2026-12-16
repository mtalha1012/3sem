import threading
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

from . import manual, vne
from .sim import Simulation

# Where the saved experiment results are read from, the command line can change it
RESULTS_DIR = vne.CN_DIR / "results" / "final"
# Titles for the charts that the plots script makes
CHART_TITLES = {
    "acceptance.png": "Share of requests accepted",
    "r2c.png": "Long term revenue to cost",
    "time.png": "Seconds per request",
    "load.png": "Acceptance as the load grows",
}
# Limits on what the page may ask for
MAX_REQUESTS = 1000
MAX_SEED = 10**6


# A bad request from the page, answered with status 400
class BadInput(Exception):
    pass


# A path with no route, answered with status 404
class NotFound(Exception):
    pass


# The network, the open request and the solves on it, shared by every page request
class Studio:
    def __init__(self):
        self.lock = threading.Lock()
        self.simulation = None
        self.reset("waxman100", 0)

    # Start again with a fresh network
    def reset(self, topology, seed):
        self.topology = topology
        self.seed = seed
        self.config = vne.make_config(seed=seed, topology=topology)
        self.tools = vne.Toolkit(self.config)
        self.p_net = vne.PhysicalNetwork.from_setting(self.config.p_net_setting, seed=seed)
        self.points = vne.positions(self.p_net)
        self.version = 0
        self.next_id = 1
        self.request = None
        self.request_seed = None
        self.solutions = {}
        self.deployed = {}
        self.history = []

    # Make a new request, which drops the solves of the old one
    def new_request(self, seed):
        self.request = vne.new_request(self.config, seed, self.next_id)
        self.request_seed = seed
        self.next_id += 1
        self.solutions = {}
        return vne.request_json(self.request, seed)

    # Make a request from numbers typed by hand, which drops the solves of the old one
    def manual_request(self, cpus, links):
        self.request = vne.manual_request(self.config, self.next_id, cpus, links)
        self.request_seed = None
        self.next_id += 1
        self.solutions = {}
        return vne.request_json(self.request, None)

    # Solve the open request on the current network
    def solve(self, solver):
        if self.request is None:
            raise BadInput("Make a request first")
        solution, seconds, stats, trace = vne.solve(self.config, self.tools, self.p_net, self.request, solver,
                                                    self.seed)
        self.solutions[solver] = (solution, self.version)
        result = vne.result_json(solver, self.request, solution, seconds, stats, trace)
        result["request"] = int(self.request.id)
        return result

    # Deploy the open request with the answer of one solver, or record a rejection when that answer failed
    def deploy(self, solver):
        if self.request is None or solver not in self.solutions:
            raise BadInput("Solve the request with this solver first")
        solution, version = self.solutions[solver]
        if version != self.version:
            raise BadInput("The network changed after this solve, solve again")
        entry = {"id": int(self.request.id), "solver": solver, "nodes": self.request.num_nodes}
        if solution["result"]:
            if not self.tools.controller.deploy(self.request, self.p_net, solution):
                raise BadInput("Virne refused to deploy this answer")
            self.deployed[entry["id"]] = (self.request, solution)
            entry.update(status="accepted", revenue=float(solution["v_net_revenue"]),
                         cost=float(solution["v_net_cost"]))
        else:
            entry.update(status="rejected", revenue=0.0, cost=0.0)
        self.history.append(entry)
        self.version += 1
        self.request = None
        self.solutions = {}
        return entry

    # Give back the resources of one deployed request
    def release(self, request_id):
        if request_id not in self.deployed:
            raise BadInput(f"Request {request_id} is not deployed")
        v_net, solution = self.deployed.pop(request_id)
        self.tools.controller.release(v_net, self.p_net, solution)
        for entry in self.history:
            if entry["id"] == request_id and entry["status"] == "accepted":
                entry["status"] = "released"
        self.version += 1

    # The network with everything deployed on it
    def network(self):
        data = vne.network_json(self.p_net, self.points)
        deployed = []
        for request_id, (v_net, solution) in self.deployed.items():
            slots = [[int(v), int(p)] for v, p in solution["node_slots"].items()]
            deployed.append({"id": request_id, "slots": slots})
        cpu_free = sum(n["cpu"] for n in data["nodes"])
        cpu_max = sum(n["cpuMax"] for n in data["nodes"])
        bw_free = sum(link["bw"] for link in data["links"])
        bw_max = sum(link["bwMax"] for link in data["links"])
        accepted = [e for e in self.history if e["status"] != "rejected"]
        revenue = sum(e["revenue"] for e in accepted)
        cost = sum(e["cost"] for e in accepted)
        data.update({
            "topology": self.topology,
            "seed": self.seed,
            "version": self.version,
            "deployed": deployed,
            "history": list(self.history),
            "totals": {
                "accepted": len(accepted),
                "rejected": len(self.history) - len(accepted),
                "revenue": revenue,
                "cost": cost,
                "r2c": round(revenue / cost, 4) if cost else None,
                "cpuUsed": round(1 - cpu_free / cpu_max, 4) if cpu_max else 0.0,
                "bwUsed": round(1 - bw_free / bw_max, 4) if bw_max else 0.0,
            },
        })
        return data


# The one studio of this process, made on first use because building it loads a network
STUDIO = None
STUDIO_LOCK = threading.Lock()


# The shared studio, built on first use
def studio():
    global STUDIO
    with STUDIO_LOCK:
        if STUDIO is None:
            STUDIO = Studio()
        return STUDIO


# Read one whole number from the query
def read_int(query, name, default, low, high):
    text = query.get(name, [str(default)])[0]
    try:
        value = int(text)
    except ValueError:
        raise BadInput(f"{name} must be a whole number")
    if not low <= value <= high:
        raise BadInput(f"{name} must be between {low} and {high}")
    return value


# Read one name from the query and check it is allowed
def read_name(query, name, default, allowed):
    value = query.get(name, [default])[0]
    if value not in allowed:
        raise BadInput(f"Unknown {name} {value}")
    return value


# Saved charts and table, or an empty list when the experiment has not finished
def results():
    charts = []
    if RESULTS_DIR.is_dir():
        names = sorted(p.name for p in RESULTS_DIR.glob("*.png"))
        known = [n for n in CHART_TITLES if n in names] + [n for n in names if n not in CHART_TITLES]
        for name in known:
            charts.append({"file": name, "title": CHART_TITLES.get(name, name), "url": f"/results/{name}"})
    table_path = RESULTS_DIR / "table.md"
    table = table_path.read_text(encoding="utf-8") if table_path.is_file() else ""
    return {"available": bool(charts or table), "dir": str(RESULTS_DIR), "charts": charts, "table": table}


# One results file for the server, None unless it is a chart in the results folder
def result_file(name):
    path = (RESULTS_DIR / name).resolve()
    if path.parent != RESULTS_DIR.resolve() or path.suffix != ".png" or not path.is_file():
        return None
    return path


# Start a simulation unless one is already running
def start_simulation(query):
    s = studio()
    if s.simulation is not None and s.simulation.running:
        raise BadInput("A simulation is already running, stop it first")
    names = [n for n in query.get("solvers", ["csp_tabu,nrm_rank"])[0].split(",") if n]
    if not 1 <= len(names) <= 2 or any(n not in vne.SOLVER_NAMES for n in names):
        raise BadInput("Pick one or two known solvers")
    if len(names) == 2 and names[0] == names[1]:
        names = names[:1]
    requests = read_int(query, "requests", 200, 10, MAX_REQUESTS)
    seed = read_int(query, "seed", 0, 0, MAX_SEED)
    topology = read_name(query, "topology", s.topology, vne.TOPOLOGY_NAMES)
    s.simulation = Simulation(names, requests, seed, topology)
    s.simulation.start()
    return s.simulation.progress()


# The progress of the last simulation, or an idle answer when there was none
def simulation_progress():
    s = studio()
    if s.simulation is None:
        return {"running": False, "stopped": False, "error": "", "solvers": [], "requests": 0, "seed": 0,
                "topology": s.topology, "seconds": 0, "series": {}}
    return s.simulation.progress()


# Answer one API request with a status and a JSON value
def handle(method, path, body=""):
    parts = urlsplit(path)
    route = parts.path.rstrip("/")
    query = parse_qs(parts.query)
    try:
        return 200, dispatch(method, route, query, body)
    except (BadInput, manual.ManualError) as error:
        return 400, {"error": str(error)}
    except NotFound:
        return 404, {"error": f"No route {method} {route}"}
    except Exception as error:
        return 500, {"error": f"{type(error).__name__}: {error}"}


# Pick the route, every change to the shared studio holds its lock
def dispatch(method, route, query, body=""):
    if method == "GET" and route == "/api/info":
        return {"solvers": vne.SOLVERS, "topologies": vne.TOPOLOGIES, "virne": str(Path(vne.virne.__file__).parent),
                "results": results()["available"]}
    if method == "GET" and route == "/api/results":
        return results()
    if method == "GET" and route == "/api/simulate":
        return simulation_progress()
    if method == "POST" and route == "/api/simulate":
        return start_simulation(query)
    if method == "POST" and route == "/api/simulate/stop":
        s = studio()
        if s.simulation is not None:
            s.simulation.stop()
        return simulation_progress()
    s = studio()
    with s.lock:
        if method == "GET" and route == "/api/network":
            return s.network()
        if method == "POST" and route == "/api/network":
            topology = read_name(query, "topology", s.topology, vne.TOPOLOGY_NAMES)
            s.reset(topology, read_int(query, "seed", s.seed, 0, MAX_SEED))
            return s.network()
        if method == "GET" and route == "/api/request":
            if s.request is None:
                return {"request": None}
            return {"request": vne.request_json(s.request, s.request_seed)}
        if method == "POST" and route == "/api/request/manual":
            cpus, links = manual.parse_manual(body)
            return {"request": s.manual_request(cpus, links)}
        if method == "POST" and route == "/api/request":
            return {"request": s.new_request(read_int(query, "seed", s.next_id, 0, MAX_SEED))}
        if method == "POST" and route == "/api/solve":
            return s.solve(read_name(query, "solver", "csp_tabu", vne.SOLVER_NAMES))
        if method == "POST" and route == "/api/deploy":
            entry = s.deploy(read_name(query, "solver", "csp_tabu", vne.SOLVER_NAMES))
            return {"entry": entry, "network": s.network()}
        if method == "POST" and route == "/api/release":
            s.release(read_int(query, "id", 0, 0, 10**9))
            return {"network": s.network()}
    raise NotFound(route)

import copy
import math
import sys
import tempfile
import threading
import time
from pathlib import Path

# The cn folder, found from this file so the studio runs from any folder
CN_DIR = Path(__file__).resolve().parent.parent

# Put the Virne copy next to this folder first, so the cn virne folder itself is never taken for the package
VIRNE_COPY = str(CN_DIR / "virne")
if VIRNE_COPY not in sys.path:
    sys.path.insert(0, VIRNE_COPY)

import networkx as nx
from hydra import compose, initialize_config_dir
from omegaconf import open_dict

import virne
from virne.core import Controller, Counter, Logger, Recorder
from virne.network import PhysicalNetwork, VirtualNetworkRequestSimulator
from virne.solver.base_solver import SolverRegistry
from virne.utils.config import add_simulation_into_config
from virne.utils.dataset import set_seed

CONFIG_DIR = Path(virne.__file__).resolve().parent / "configs"
GEANT = Path(virne.__file__).resolve().parent.parent / "datasets" / "topology" / "Geant.gml"

# Every solver the studio offers, our three first
SOLVERS = [
    {"name": "csp_tabu", "label": "CSP and tabu", "ours": True},
    {"name": "csp_only", "label": "CSP only", "ours": True},
    {"name": "bt_only", "label": "Backtracking only", "ours": True},
    {"name": "nrm_rank", "label": "NRM rank", "ours": False},
    {"name": "grc_rank", "label": "GRC rank", "ours": False},
    {"name": "rw_rank", "label": "Random walk rank", "ours": False},
    {"name": "ts_meta", "label": "Virne tabu search", "ours": False},
]
SOLVER_NAMES = [s["name"] for s in SOLVERS]
OURS = [s["name"] for s in SOLVERS if s["ours"]]

TOPOLOGIES = [
    {"name": "waxman100", "label": "Waxman, 100 nodes"},
    {"name": "geant", "label": "GEANT, 40 nodes"},
]
TOPOLOGY_NAMES = [t["name"] for t in TOPOLOGIES]

# A trace longer than this is cut so the page stays quick
MAX_EVENTS = 3000

# Hydra keeps global state, so only one thread builds a config at a time
CONFIG_LOCK = threading.Lock()
# Virne writes logs and records under this folder, nothing in it is kept
WORK_DIR = Path(tempfile.mkdtemp(prefix="vne-studio-"))


# Turn numpy numbers, tuples and sets into plain JSON values
def plain(value):
    if isinstance(value, dict):
        return {str(plain(k)): plain(v) for k, v in value.items()}
    if isinstance(value, (list, tuple, set)):
        return [plain(v) for v in value]
    if hasattr(value, "item"):
        value = value.item()
    if isinstance(value, float) and not math.isfinite(value):
        return None
    return value


# Build the same config the virne command builds, with our overrides
def make_config(solver="csp_tabu", seed=0, topology="waxman100", requests=1):
    overrides = [
        f"solver.solver_name={solver}",
        f"experiment.seed={seed}",
        f"experiment.save_root_dir={WORK_DIR.as_posix()}",
        "experiment.if_save_config=false",
        f"v_sim_setting.num_v_nets={requests}",
        "training.use_cuda=false",
        "logger.backends=[console]",
        "logger.level=ERROR",
        "recorder.if_temp_save_records=false",
    ]
    if topology == "geant":
        overrides.append(f"+p_net_setting.topology.file_path={GEANT.as_posix()}")
    with CONFIG_LOCK:
        with initialize_config_dir(config_dir=str(CONFIG_DIR), version_base="1.3"):
            config = compose("main", overrides=overrides)
    add_simulation_into_config(config)
    return config


# A copy of the config that names another solver
def config_for(config, solver):
    config = copy.deepcopy(config)
    with open_dict(config):
        config.solver.solver_name = solver
    return config


# Map positions between 0 and 1, GEANT from its coordinates and Waxman from its generated positions
def positions(p_net):
    points = {}
    for i in p_net.nodes:
        data = p_net.nodes[i]
        if "Longitude" in data and "Latitude" in data:
            points[i] = (float(data["Longitude"]), -float(data["Latitude"]))
        elif "pos" in data:
            points[i] = (float(data["pos"][0]), float(data["pos"][1]))
    # A few GEANT nodes have no coordinates, put them near their neighbours
    missing = [i for i in p_net.nodes if i not in points]
    if len(missing) == len(p_net.nodes):
        points = {i: tuple(p) for i, p in nx.spring_layout(p_net, seed=0).items()}
        missing = []
    for k, i in enumerate(missing):
        near = [points[j] for j in p_net.adj[i] if j in points] or list(points.values())
        x = sum(p[0] for p in near) / len(near)
        y = sum(p[1] for p in near) / len(near)
        points[i] = (x + 0.6 * math.cos(k * 2.1), y + 0.6 * math.sin(k * 2.1))
    return scale(points)


# Stretch points into the box from 0 to 1 and keep their shape
def scale(points):
    xs = [p[0] for p in points.values()]
    ys = [p[1] for p in points.values()]
    span = max(max(xs) - min(xs), max(ys) - min(ys)) or 1.0
    return {i: ((x - min(xs)) / span, (y - min(ys)) / span) for i, (x, y) in points.items()}


# The physical network as JSON, with free and total resources
def network_json(p_net, points):
    nodes = []
    for i in p_net.nodes:
        data = p_net.nodes[i]
        x, y = points[i]
        nodes.append({"id": int(i), "x": round(x, 4), "y": round(y, 4), "label": str(data.get("label", i)),
                      "cpu": float(data["cpu"]), "cpuMax": float(data["max_cpu"])})
    links = []
    for a, b in p_net.links:
        data = p_net.links[(a, b)]
        links.append({"a": int(a), "b": int(b), "bw": float(data["bw"]), "bwMax": float(data["max_bw"])})
    return {"nodes": nodes, "links": links}


# Generate one request with the Virne generator and the given seed
def new_request(config, seed, request_id):
    simulator = VirtualNetworkRequestSimulator.from_setting(config.v_sim_setting, seed=seed)
    simulator.renew(v_nets=True, events=False, seed=seed)
    v_net = simulator.v_nets[0]
    v_net.id = request_id
    return v_net


# Build a request from numbers typed by hand, on top of a generated one so every Virne attribute exists
def manual_request(config, request_id, cpus, links):
    v_net = new_request(config, 0, request_id)
    node_data = dict(v_net.nodes[next(iter(v_net.nodes))])
    first = next(iter(v_net.edges))
    link_data = dict(v_net.edges[first])
    v_net.clear_edges()
    v_net.remove_nodes_from(list(v_net.nodes))
    for i, cpu in enumerate(cpus):
        v_net.add_node(i, **{**node_data, "cpu": float(cpu)})
    for a, b, bw in links:
        v_net.add_edge(a, b, **{**link_data, "bw": float(bw)})
    # The totals are cached on first use, so drop the old ones
    v_net.__dict__.pop("total_resource_demand", None)
    return v_net


# The request as JSON
def request_json(v_net, seed):
    nodes = [{"id": int(v), "cpu": float(v_net.nodes[v]["cpu"])} for v in v_net.nodes]
    links = [{"a": int(a), "b": int(b), "bw": float(v_net.links[(a, b)]["bw"])} for a, b in v_net.links]
    revenue = sum(n["cpu"] for n in nodes) + sum(link["bw"] for link in links)
    return {"id": int(v_net.id), "seed": seed, "nodes": nodes, "links": links, "revenue": revenue}


# The objects every Virne solver is built from
class Toolkit:
    def __init__(self, config):
        node_attrs = config.v_sim_setting["node_attrs_setting"]
        link_attrs = config.v_sim_setting["link_attrs_setting"]
        graph_attrs = config.v_sim_setting.get("graph_attrs_setting", {}) or {}
        self.counter = Counter(node_attrs, link_attrs, graph_attrs, config)
        self.controller = Controller(node_attrs, link_attrs, graph_attrs, config)
        self.recorder = Recorder(self.counter, config)
        self.logger = Logger(config=config)


# Solve one request on copies, so neither the network nor the request changes
def solve(config, tools, p_net, v_net, solver_name, seed):
    solver_config = config_for(config, solver_name)
    solver = SolverRegistry.get(solver_name)(tools.controller, tools.recorder, tools.counter, tools.logger,
                                             solver_config)
    trace = None
    if solver_name in OURS:
        trace = []
        solver.trace = trace
    p_copy = copy.deepcopy(p_net)
    v_copy = copy.deepcopy(v_net)
    set_seed(seed)
    began = time.perf_counter()
    solution = solver.solve({"v_net": v_copy, "p_net": p_copy})
    seconds = time.perf_counter() - began
    tools.counter.count_solution(v_net, solution)
    stats = dict(solver.stats) if solver_name in OURS else None
    return solution, seconds, stats, trace


# Follow the physical links of one virtual link from its first end to its last
def path_nodes(start, p_links):
    nodes = [start]
    for a, b in p_links:
        nodes.append(b if nodes[-1] == a else a)
    return nodes


# One solve as JSON for the page
def result_json(solver_name, v_net, solution, seconds, stats, trace):
    ok = bool(solution["result"])
    slots = {int(v): int(p) for v, p in solution["node_slots"].items()} if ok else {}
    paths = []
    if ok:
        for (a, b), p_links in solution["link_paths"].items():
            p_links = [(int(x), int(y)) for x, y in p_links]
            paths.append({"a": int(a), "b": int(b), "bw": float(v_net.links[(a, b)]["bw"]),
                          "nodes": path_nodes(slots[int(a)], p_links)})
    events = None
    truncated = False
    if trace is not None:
        truncated = len(trace) > MAX_EVENTS
        # Keep the last event when cutting, it says how the search ended
        events = plain(trace[:MAX_EVENTS - 1] + trace[-1:] if truncated else trace)
    failure = ""
    if not ok:
        failure = "No feasible embedding found"
        if not solution["place_result"]:
            failure = "Could not place every virtual node"
        elif not solution["route_result"]:
            failure = "Could not route every virtual link"
    return {
        "solver": solver_name,
        "ours": solver_name in OURS,
        "result": ok,
        "failure": failure,
        "slots": [[v, p] for v, p in sorted(slots.items())],
        "paths": paths,
        "cost": plain(solution["v_net_cost"]) if ok else None,
        "revenue": plain(solution["v_net_revenue"]) if ok else None,
        "r2c": plain(solution["v_net_r2c_ratio"]) if ok else None,
        "seconds": round(seconds, 4),
        "stats": plain(stats),
        "trace": events,
        "truncated": truncated,
    }

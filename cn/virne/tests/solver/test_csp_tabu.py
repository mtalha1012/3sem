# Added by our team for the CN course project, tests for our constraint search solvers
from unittest.mock import Mock

from omegaconf import OmegaConf

from virne.core import Counter
from virne.core.controller.controller import Controller
from virne.network import PhysicalNetwork, VirtualNetwork
from virne.solver.base_solver import SolverRegistry
from virne.solver.heuristic.csp_tabu import BacktrackSolver, CspSolver, CspTabuSolver
from virne.solver.heuristic.node_rank import GRCRankSolver

NODE_ATTRS = [{"name": "cpu", "type": "resource", "owner": "node", "generative": False}]
LINK_ATTRS = [{"name": "bw", "type": "resource", "owner": "link", "generative": False}]


# Solver settings like the ones Hydra builds from the main config
def make_config(name="csp_tabu", seed=0):
    return OmegaConf.create({
        "experiment": {"seed": seed, "run_id": "test", "save_root_dir": "unused"},
        "solver": {
            "solver_name": name, "reusable": False, "node_ranking_method": "order",
            "link_ranking_method": "order", "matching_mathod": "greedy", "shortest_method": "k_shortest",
            "k_shortest": 10, "allow_rejection": False, "allow_revocable": False,
        },
    })


# A solver of the given class with a real controller and counter
def make_solver(cls, seed=0):
    config = make_config(seed=seed)
    controller = Controller(NODE_ATTRS, LINK_ATTRS, [], {"reusable": False, "matching_mathod": "greedy",
                                                         "shortest_method": "k_shortest"})
    counter = Counter(NODE_ATTRS, LINK_ATTRS, [], {"metrics": {"schema_version": 2}})
    return cls(controller, Mock(), counter, Mock(), config)


# A physical network from node and link lists
def make_p_net(nodes, edges):
    p_net = PhysicalNetwork(config={"node_attrs_setting": NODE_ATTRS, "link_attrs_setting": LINK_ATTRS})
    p_net.add_nodes_from((i, {"cpu": float(cpu)}) for i, cpu in nodes)
    p_net.add_edges_from((u, v, {"bw": float(bw)}) for u, v, bw in edges)
    return p_net


# A virtual network request from node and link lists
def make_v_net(nodes, edges):
    v_net = VirtualNetwork(config={"node_attrs_setting": NODE_ATTRS, "link_attrs_setting": LINK_ATTRS},
                           id=1, arrival_time=0.0, lifetime=1.0)
    v_net.add_nodes_from((i, {"cpu": float(cpu)}) for i, cpu in nodes)
    v_net.add_edges_from((u, v, {"bw": float(bw)}) for u, v, bw in edges)
    return v_net


# Every free resource on the physical network, to check nothing changed
def snapshot(p_net):
    return ({i: dict(p_net.nodes[i]) for i in p_net.nodes}, {tuple(e): dict(p_net.links[e]) for e in p_net.links})


# Node 0 has the most CPU but only a thin link to node 2, which has the next most CPU
# A greedy rank solver puts the request on nodes 0 and 2 and then cannot route it
def trap():
    p_net = make_p_net([(0, 100), (1, 10), (2, 90), (3, 10)], [(0, 1, 30), (0, 2, 5), (2, 3, 30)])
    v_net = make_v_net([(0, 5), (1, 5)], [(0, 1, 20)])
    return p_net, v_net


# Node 0 reaches everything through one link of 10, so a star request can only sit around node 1
def shared_link():
    p_net = make_p_net([(0, 100), (1, 50), (2, 50), (3, 50), (4, 1)],
                       [(0, 1, 10), (0, 4, 1), (1, 2, 20), (1, 3, 20)])
    v_net = make_v_net([(0, 2), (1, 2), (2, 2)], [(0, 1, 6), (0, 2, 6)])
    return p_net, v_net


# A line of five nodes with the most CPU at one end, a star request does best in the middle
# Node 5 is a tiny spur that gives node 0 a second link, so node 0 may hold the centre of the star
def long_line():
    p_net = make_p_net([(0, 100), (1, 20), (2, 20), (3, 20), (4, 20), (5, 1)],
                       [(0, 1, 50), (1, 2, 50), (2, 3, 50), (3, 4, 50), (0, 5, 50)])
    v_net = make_v_net([(0, 5), (1, 5), (2, 5)], [(0, 1, 10), (0, 2, 10)])
    return p_net, v_net


def test_registered():
    assert SolverRegistry.get("csp_only") is CspSolver
    assert SolverRegistry.get("bt_only") is BacktrackSolver
    assert SolverRegistry.get("csp_tabu") is CspTabuSolver


def test_nodes_are_distinct_and_network_unchanged():
    p_net, v_net = shared_link()
    before = snapshot(p_net)
    solution = make_solver(CspTabuSolver).solve({"v_net": v_net, "p_net": p_net})
    assert solution["result"]
    slots = solution["node_slots"]
    assert set(slots) == set(v_net.nodes) and len(set(slots.values())) == len(slots)
    assert snapshot(p_net) == before


def test_failure_leaves_p_net_unchanged():
    p_net = make_p_net([(0, 10), (1, 10)], [(0, 1, 10)])
    v_net = make_v_net([(0, 50), (1, 1)], [(0, 1, 1)])
    before = snapshot(p_net)
    solution = make_solver(CspTabuSolver).solve({"v_net": v_net, "p_net": p_net})
    assert not solution["result"]
    assert snapshot(p_net) == before


def test_forward_checking_avoids_greedy_dead_end():
    p_net, v_net = trap()
    greedy = make_solver(GRCRankSolver).solve({"v_net": v_net, "p_net": make_p_net(*[
        [(i, p_net.nodes[i]["cpu"]) for i in p_net.nodes], [(u, v, p_net.links[(u, v)]["bw"]) for u, v in p_net.links]
    ])})
    assert not greedy["result"]
    solver = make_solver(CspSolver)
    solution = solver.solve({"v_net": v_net, "p_net": p_net})
    assert solution["result"] and dict(solution["node_slots"]) == {0: 0, 1: 1}
    assert solver.stats["route_failures"] == 0


def test_routing_failure_is_detected():
    p_net, v_net = trap()
    before = snapshot(p_net)
    solution = make_solver(CspSolver).evaluate(v_net, p_net, {0: 0, 1: 2})
    assert not solution["result"]
    assert snapshot(p_net) == before


def test_shared_bandwidth_dead_end_backtracks():
    p_net, v_net = shared_link()
    solver = make_solver(CspSolver)
    solution = solver.solve({"v_net": v_net, "p_net": p_net})
    assert solution["result"]
    assert solver.stats["route_failures"] >= 1
    assert solution["node_slots"][0] == 1


def test_forward_checking_expands_fewer_nodes():
    p_net, v_net = trap()
    with_fc = make_solver(CspSolver)
    without = make_solver(BacktrackSolver)
    assert with_fc.solve({"v_net": v_net, "p_net": p_net})["result"]
    assert without.solve({"v_net": v_net, "p_net": p_net})["result"]
    assert without.stats["nodes"] > with_fc.stats["nodes"]
    assert without.stats["route_failures"] >= 1


def test_tabu_never_worse_than_start_and_finds_cheaper():
    p_net, v_net = long_line()
    start = make_solver(CspSolver).solve({"v_net": v_net, "p_net": p_net})
    better = make_solver(CspTabuSolver).solve({"v_net": v_net, "p_net": p_net})
    assert start["result"] and better["result"]
    assert better["v_net_cost"] <= start["v_net_cost"]
    assert better["v_net_cost"] < start["v_net_cost"]


def test_same_seed_same_result():
    p_net, v_net = long_line()
    a = make_solver(CspTabuSolver, seed=3).solve({"v_net": v_net, "p_net": p_net})
    b = make_solver(CspTabuSolver, seed=3).solve({"v_net": v_net, "p_net": p_net})
    assert dict(a["node_slots"]) == dict(b["node_slots"]) and a["v_net_cost"] == b["v_net_cost"]


# Solve once with a trace list and return the solution, the solver and the events
def traced(cls, p_net, v_net, seed=0):
    solver = make_solver(cls, seed=seed)
    solver.trace = []
    solution = solver.solve({"v_net": v_net, "p_net": p_net})
    return solution, solver, solver.trace


# The events of one kind in a trace
def events_of(trace, kind):
    return [e for e in trace if e["type"] == kind]


def test_trace_is_off_by_default():
    p_net, v_net = trap()
    solver = make_solver(CspSolver)
    assert solver.trace is None
    assert solver.solve({"v_net": v_net, "p_net": p_net})["result"]


def test_trace_does_not_change_the_result():
    for cls, instance in [(CspSolver, shared_link), (BacktrackSolver, trap), (CspTabuSolver, long_line)]:
        p_net, v_net = instance()
        plain = make_solver(cls, seed=2)
        a = plain.solve({"v_net": v_net, "p_net": p_net})
        b, with_trace, trace = traced(cls, p_net, v_net, seed=2)
        assert trace
        assert dict(a["node_slots"]) == dict(b["node_slots"])
        assert a["v_net_cost"] == b["v_net_cost"]
        assert plain.stats == with_trace.stats


def test_trace_starts_with_the_domains():
    p_net, v_net = trap()
    _, _, trace = traced(CspSolver, p_net, v_net)
    assert trace[0]["type"] == "start"
    assert set(trace[0]["domains"]) == set(v_net.nodes)


def test_trace_pick_follows_mrv():
    p_net, v_net = shared_link()
    _, _, trace = traced(CspSolver, p_net, v_net)
    picks = events_of(trace, "pick")
    assert picks
    for pick in picks:
        assert pick["variable"] in pick["sizes"]
        assert pick["sizes"][pick["variable"]] == min(pick["sizes"].values())
        assert set(pick["order"]) <= set(pick["domain"])


def test_trace_records_forward_checking_prunes():
    p_net, v_net = trap()
    _, _, trace = traced(CspSolver, p_net, v_net)
    tries = events_of(trace, "try")
    prunes = events_of(trace, "prune")
    assert tries[0]["variable"] == 0 and tries[0]["value"] == 0
    # Node 2 sits behind the thin link, so forward checking removes it from the neighbour
    assert 2 in prunes[0]["pruned"][1]
    assert prunes[0]["dead_end"] is False


def test_trace_records_route_failure_and_backtrack():
    p_net, v_net = shared_link()
    solution, _, trace = traced(CspSolver, p_net, v_net)
    assert events_of(trace, "route_fail")
    assert events_of(trace, "backtrack")
    found = events_of(trace, "solution")
    assert len(found) == 1 and found[0]["slots"] == dict(solution["node_slots"])
    assert trace[-1]["type"] == "solution"


def test_trace_records_a_failed_search():
    p_net = make_p_net([(0, 10), (1, 10)], [(0, 1, 10)])
    v_net = make_v_net([(0, 50), (1, 1)], [(0, 1, 1)])
    solution, _, trace = traced(CspSolver, p_net, v_net)
    assert not solution["result"]
    assert trace == [{"type": "no_candidates", "variable": 0}]


def test_trace_records_every_tabu_step():
    p_net, v_net = long_line()
    solution, solver, trace = traced(CspTabuSolver, p_net, v_net)
    start = events_of(trace, "tabu_start")
    steps = events_of(trace, "tabu")
    assert len(start) == 1
    assert [s["step"] for s in steps] == list(range(solver.ITERATIONS))
    best = start[0]["cost"]
    for step in steps:
        assert step["best"] <= best
        best = step["best"]
        assert isinstance(step["aspiration"], bool)
        if step["move"] is not None:
            assert step["cost"] is not None
    assert best == solution["v_net_cost"]

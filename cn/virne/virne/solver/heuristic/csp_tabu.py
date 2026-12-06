# Added by our team for the CN course project, this file is not part of upstream Virne
# Backtracking with MRV and forward checking places the virtual nodes, then tabu search lowers the embedding cost

import random
import time

import networkx as nx

from virne.core import Controller, Counter, Logger, Recorder, Solution
from virne.solver.base_solver import Solver, SolverRegistry

# A hop distance for physical nodes that cannot reach each other
FAR = 10**6


# Constraint search over virtual nodes, each one needs its own physical node
@SolverRegistry.register(solver_name="csp_only", solver_type="heuristic")
class CspSolver(Solver):
    # Search nodes allowed for one request, the time limit is only a safety net so results do not depend on the machine
    MAX_NODES = 2000
    TIME_LIMIT = 10.0
    # Shrink the domains of neighbours after each choice
    FORWARD_CHECK = True

    def __init__(self, controller: Controller, recorder: Recorder, counter: Counter, logger: Logger, config, **kwargs):
        super().__init__(controller, recorder, counter, logger, config, **kwargs)
        seed = self.seed if self.seed is not None else 0
        self.rng = random.Random(seed)
        self.hop_cache = {}
        self.stats = {"requests": 0, "accepted": 0, "nodes": 0, "backtracks": 0, "route_failures": 0, "evaluations": 0}
        # Set this to a list to record every search step for VNE Studio, recording never changes a decision
        self.trace = None

    # Solve one request, the physical network is left exactly as it was
    # The environment deploys an accepted solution on its own network
    def solve(self, instance: dict) -> Solution:
        v_net, p_net = instance["v_net"], instance["p_net"]
        self.stats["requests"] += 1
        found = self.search(v_net, p_net)
        if found is None:
            return Solution.from_v_net(v_net)
        slots, solution = found
        solution = self.improve(v_net, p_net, slots, solution)
        self.stats["accepted"] += 1
        return solution

    # The CSP solver keeps the first feasible embedding, the tabu solver below improves it
    def improve(self, v_net, p_net, slots, start):
        return start

    # Embed with the given node slots on the live network, read the cost, then give every resource back
    def evaluate(self, v_net, p_net, slots: dict) -> Solution:
        self.stats["evaluations"] += 1
        solution = Solution.from_v_net(v_net)
        self.controller.deploy_with_node_slots(v_net, p_net, dict(slots), solution, inplace=True,
                                               shortest_method=self.shortest_method, k_shortest=self.k_shortest)
        # The call above always returns None, so the result is read from the solution
        if solution["result"]:
            self.controller.release(v_net, p_net, solution)
        self.counter.count_solution(v_net, solution)
        return solution

    # Total node resource a virtual node asks for
    def demand(self, v_net, v) -> float:
        return sum(v_net.nodes[v][a.name] for a in self.controller.node_resource_attrs)

    # Total node resource a physical node has free
    def free(self, p_net, p) -> float:
        return sum(p_net.nodes[p][a.name] for a in self.controller.node_resource_attrs)

    # Hop distances from one physical node, the topology never changes so they are cached
    def hops_from(self, p_net, p) -> dict:
        if p not in self.hop_cache:
            self.hop_cache[p] = nx.single_source_shortest_path_length(p_net, p)
        return self.hop_cache[p]

    # Search for the first full assignment that can also be routed, None if there is none in budget
    def search(self, v_net, p_net):
        self.began = time.perf_counter()
        self.nodes_used = 0
        domains = {}
        for v in v_net.nodes:
            domains[v] = list(self.controller.find_candidate_nodes(v_net, p_net, v))
            if not domains[v]:
                if self.trace is not None:
                    self.trace.append({"type": "no_candidates", "variable": v})
                return None
        if self.trace is not None:
            self.trace.append({"type": "start", "domains": {v: list(values) for v, values in domains.items()}})
        found = self.extend(v_net, p_net, {}, domains)
        if found is None and self.trace is not None:
            self.trace.append({"type": "give_up" if self.out_of_budget() else "exhausted"})
        return found

    # True when the node or time budget of this request is spent
    def out_of_budget(self) -> bool:
        return self.nodes_used >= self.MAX_NODES or time.perf_counter() - self.began > self.TIME_LIMIT

    # Pick the unassigned virtual node with the fewest values left, then the highest degree, then the largest demand
    def pick_variable(self, v_net, assigned, domains):
        free = [v for v in v_net.nodes if v not in assigned]
        return min(free, key=lambda v: (len(domains[v]), -v_net.degree[v], -self.demand(v_net, v), v))

    # Try physical nodes close to the placed neighbours first, then those with the most free resource
    def order_values(self, v_net, p_net, v, assigned, domains):
        placed = [assigned[u] for u in v_net.adj[v] if u in assigned]
        used = set(assigned.values())

        # Smaller keys are tried first
        def key(p):
            distance = sum(self.hops_from(p_net, q).get(p, FAR) for q in placed)
            return (distance, -self.free(p_net, p), p)

        return sorted((p for p in domains[v] if p not in used), key=key)

    # Remove values that the new choice rules out, return what was removed or None on a dead end
    def forward_check(self, v_net, p_net, v, p, assigned, domains):
        removed = {}
        # No two virtual nodes share a physical node
        for u in v_net.nodes:
            if u not in assigned and p in domains[u]:
                domains[u].remove(p)
                removed.setdefault(u, []).append(p)
        if self.FORWARD_CHECK:
            # Each unassigned neighbour must still reach p over links with enough free bandwidth
            for u in v_net.adj[v]:
                if u in assigned:
                    continue
                usable = self.controller.topology_analyzer.create_available_network(v_net, p_net, (v, u))
                reachable = nx.node_connected_component(usable, p)
                keep = [q for q in domains[u] if q in reachable]
                gone = [q for q in domains[u] if q not in reachable]
                if gone:
                    domains[u] = keep
                    removed.setdefault(u, []).extend(gone)
        dead_end = any(not domains[u] for u in v_net.nodes if u not in assigned)
        if self.trace is not None:
            pruned = {u: list(values) for u, values in removed.items()}
            self.trace.append({"type": "prune", "variable": v, "value": p, "pruned": pruned, "dead_end": dead_end})
        if dead_end:
            self.restore(domains, removed)
            return None
        return removed

    # Put removed values back after a backtrack
    def restore(self, domains, removed):
        for u, values in removed.items():
            domains[u].extend(values)

    # Assign one more virtual node, recursing until all are placed and routed
    def extend(self, v_net, p_net, assigned, domains):
        if len(assigned) == v_net.num_nodes:
            solution = self.evaluate(v_net, p_net, assigned)
            if solution["result"]:
                if self.trace is not None:
                    self.trace.append({"type": "solution", "slots": dict(assigned), "cost": solution["v_net_cost"]})
                return dict(assigned), solution
            # Two links can each fit alone but not together, so this full assignment is a dead end
            self.stats["route_failures"] += 1
            if self.trace is not None:
                self.trace.append({"type": "route_fail", "slots": dict(assigned)})
            return None
        v = self.pick_variable(v_net, assigned, domains)
        values = self.order_values(v_net, p_net, v, assigned, domains)
        if self.trace is not None:
            sizes = {u: len(domains[u]) for u in v_net.nodes if u not in assigned}
            self.trace.append({"type": "pick", "variable": v, "sizes": sizes, "domain": list(domains[v]),
                               "order": list(values), "assigned": dict(assigned)})
        for p in values:
            if self.out_of_budget():
                return None
            self.nodes_used += 1
            self.stats["nodes"] += 1
            assigned[v] = p
            if self.trace is not None:
                self.trace.append({"type": "try", "variable": v, "value": p})
            removed = self.forward_check(v_net, p_net, v, p, assigned, domains)
            if removed is not None:
                found = self.extend(v_net, p_net, assigned, domains)
                if found is not None:
                    return found
                self.restore(domains, removed)
            del assigned[v]
            self.stats["backtracks"] += 1
            if self.trace is not None:
                self.trace.append({"type": "backtrack", "variable": v, "value": p})
        return None


# The same backtracking without forward checking, used to measure what forward checking buys
@SolverRegistry.register(solver_name="bt_only", solver_type="heuristic")
class BacktrackSolver(CspSolver):
    FORWARD_CHECK = False


# CSP placement, then tabu search on the embedding cost
@SolverRegistry.register(solver_name="csp_tabu", solver_type="heuristic")
class CspTabuSolver(CspSolver):
    # Steps, moves looked at per step, and steps a move back stays tabu
    ITERATIONS = 30
    SAMPLE = 12
    TENURE = 7
    # Safety net for the tabu search of one request, the step and sample counts are the real budget
    TABU_TIME = 10.0

    # A random relocate or swap move as a list of virtual node and new physical node pairs, or None
    def random_move(self, v_net, current, candidates):
        nodes = list(v_net.nodes)
        if self.rng.random() < 0.5 or len(nodes) < 2:
            v = self.rng.choice(nodes)
            used = set(current.values())
            options = [p for p in candidates[v] if p not in used]
            if not options:
                return None
            return [(v, self.rng.choice(options))]
        a, b = self.rng.sample(nodes, 2)
        if current[b] not in candidates[a] or current[a] not in candidates[b]:
            return None
        return [(a, current[b]), (b, current[a])]

    # Tabu search from the CSP embedding, never returns anything worse than the start
    def improve(self, v_net, p_net, slots, start):
        began = time.perf_counter()
        candidates = {v: set(self.controller.find_candidate_nodes(v_net, p_net, v)) for v in v_net.nodes}
        current = dict(slots)
        best_solution, best_cost = start, start["v_net_cost"]
        tabu_until = {}
        if self.trace is not None:
            self.trace.append({"type": "tabu_start", "cost": best_cost, "slots": dict(current)})
        for step in range(self.ITERATIONS):
            if time.perf_counter() - began > self.TABU_TIME:
                break
            moves = []
            for _ in range(self.SAMPLE):
                move = self.random_move(v_net, current, candidates)
                if move is None:
                    continue
                trial = dict(current)
                for v, p in move:
                    trial[v] = p
                solution = self.evaluate(v_net, p_net, trial)
                if solution["result"]:
                    moves.append((solution["v_net_cost"], move, trial, solution))
            # A move is tabu if it puts a virtual node back where it recently was, unless it beats the best
            allowed = [m for m in moves
                       if all(tabu_until.get(pair, -1) < step for pair in m[1]) or m[0] < best_cost - 1e-9]
            if not allowed:
                if self.trace is not None:
                    self.trace.append({"type": "tabu", "step": step, "move": None, "cost": None, "best": best_cost,
                                       "aspiration": False, "looked_at": len(moves)})
                continue
            cost, move, trial, solution = min(allowed, key=lambda m: m[0])
            # The move was tabu and only allowed because it beats the best so far
            aspiration = any(tabu_until.get(pair, -1) >= step for pair in move)
            for v, _ in move:
                tabu_until[(v, current[v])] = step + self.TENURE
            current = trial
            if cost < best_cost - 1e-9:
                best_solution, best_cost = solution, cost
            if self.trace is not None:
                self.trace.append({"type": "tabu", "step": step, "move": [list(pair) for pair in move], "cost": cost,
                                   "best": best_cost, "aspiration": aspiration, "looked_at": len(moves),
                                   "slots": dict(current)})
        return best_solution

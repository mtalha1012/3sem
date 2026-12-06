# Virne Solver (CN project) Implementation Plan

**Goal:** Two new solvers inside our own copy of Virne:
- `csp_only`: backtracking with MRV and forward checking;
- `csp_tabu`: the same, improved afterwards by tabu search.

Both are compared with Virne's own solvers on acceptance rate, revenue-to-cost and solve time. The report and viva are due **Wed 23 Dec 2026**.

**Architecture:** One new file inside Virne's `solver/heuristic/` package. Each solver class is registered with `SolverRegistry` and runs through Virne's normal Hydra command, so it uses the same simulator, controller, metrics and output files as the built-in solvers. An experiment script outside the Virne copy runs every solver on the same settings and seeds, then collects the summaries.

**Tech stack:** Python 3.14 on the laptop (3.12 in CI), Virne 1.0.0 from source, networkx, pytest and matplotlib. Torch is installed because Virne imports it, but our solver does not use it.

**Spec:** `docs/design/2026-11-16-design.md`, section 7.
**Base paper:** Wang et al., *Virne: A Comprehensive Benchmark for RL-based Network Resource Allocation in NFV*, arXiv 2507.19234 (ICLR 2026). Code: github.com/GeminiLight/virne, Apache-2.0.

## What we found in Virne's code (read on 6 Dec, commit `cbd19aa`)

These facts set the interfaces below. Check them again if the copied commit changes.

| Fact | Where | What it means for us |
|---|---|---|
| Solvers register with `@SolverRegistry.register(solver_name=..., solver_type=...)` and are chosen with the Hydra override `solver.solver_name=...` | `virne/solver/base_solver.py` | Importing our module registers it. We add the module to `solver/heuristic/__init__.py` |
| `Solver.__init__(controller, recorder, counter, logger, config, **kwargs)`, and `solve(instance)` gets `{'v_net', 'p_net'}` and returns a `Solution` | `base_solver.py`, `heuristic/node_rank.py` | Same constructor and `solve` signature |
| On success, a solver deploys onto the live `p_net` itself (`controller.deploy(v_net, p_net, solution)`). On failure it must leave `p_net` exactly as it was | `meta_heuristic/base_meta_heuristic_solver.py`, `tests/core/test_mapping.py` | We search on copies and deploy once, at the end |
| `controller.deploy_with_node_slots(v_net, p_net, slots, solution, inplace=False, ...)` places the nodes and routes every link on a copy of the network. **It always returns `None`.** The outcome is in `solution['result']` | `core/controller/controller.py` | Read `solution['result']`, never the return value. This is a trap |
| `controller.find_candidate_nodes(v_net, p_net, v_node)` filters physical nodes by node resources, degree and total link bandwidth | `controller.py` | This gives the starting domain of each virtual node |
| `counter.count_solution(v_net, solution)` fills in `v_net_cost`, `v_net_revenue` and `v_net_r2c_ratio` | `core/counter.py` | `v_net_cost` is the tabu objective. Revenue is fixed per request, so a lower cost means a higher revenue-to-cost ratio |
| **Virne already has a tabu solver, `ts_meta`.** It runs 8 threads from random starting slots, with 12 iterations and a tenure of 5 | `meta_heuristic/tabu_search_solver.py` | We must compare with `ts_meta` too, and the report must say how ours differs (section "Why ours is different") |
| The summary has `acceptance_rate`, `avg_r2c_ratio` and `long_term_time_r2c_ratio`, and each run records the wall-clock run time | `core/counter.py`, `core/environment.py` | These are our three metrics. Solve time per request is the run time divided by the number of requests |
| `datasets/topology/Geant.gml` ships with the repo (40 nodes, 61 links). The default network is a generated 100-node Waxman graph | `datasets/`, `configs/p_net_setting/default.yaml` | We use both topologies. Hydra changes into `./results`, so pass GEANT's path as an absolute path |
| A dry-run install of Virne 1.0.0 from source resolved every dependency on Python 3.14 for Windows (torch 2.15, ortools 9.15) | Tried on 6 Dec | Try the laptop first. Colab is the fallback |
| Installing from PyPI on 3.14 picks the old `virne 0.5.0` | Tried on 6 Dec | Always install our copy with `pip install -e cn/virne`, never `pip install virne` |

## Why ours is different from `ts_meta`

This is the argument the CN instructor needs to see a considerable change, so the report leads with it.

1. **Feasible start instead of random starts.** `ts_meta` starts 8 individuals from random node slots, and many of them cannot be routed. Ours starts from one placement found by a constraint search. Every node fits, and every virtual link has at least one physical path with enough bandwidth when checked on its own.
2. **Forward checking on links.** After each assignment, the domains of the node's unassigned virtual neighbours shrink to the physical nodes that can still be reached over links with enough bandwidth. Dead ends are found before they are tried.
   - The rank solvers place nodes greedily by rank and only find out at routing time.
   - Virne does have a helper, `controller.find_feasible_nodes`, that checks paths to neighbours already placed. But no solver calls it (its only use is commented out in the RL environment), it never shrinks the domains of nodes still to be placed, and nothing backtracks on it.
3. **A richer neighbourhood with aspiration.** Ours uses relocate and swap moves and evaluates a sample of neighbours per step, taking the best one that is not tabu. A tabu move is still allowed if it beats the best solution so far. `ts_meta` tries one random relocation per step and keeps it only if it improves.
4. **Bounded time per request.** A node limit and a time limit keep every request under a fixed budget, so the solver can run online.

## Global constraints

- Everything lives in `cn/` and imports nothing from `ai/` or `dsa/`. The tabu search is rewritten for networks, not imported from the AI project.
- `cn/virne/` is a copy of Virne at commit `cbd19aa`. Its `LICENSE` stays. Every file we change gets a line at the top saying it was modified by our team, and `cn/virne/CHANGES.md` lists every change. Apache-2.0 requires both.
- Our own files follow the comment rules in `CLAUDE.md`. Virne's original files keep their own style. We don't reformat them.
- No changes to Virne's simulator, metrics or built-in solvers. A fair comparison needs the same environment.
- Same settings and the same 5 seeds for every solver.

## Owners and dates

The CN project is led by role C (the design's section 8), with A reviewing. C also ports wire, improvement and the guide in the DSA plan, so the CN tasks are kept small.

| Task | Owner | Done by |
|---|---|---|
| 0 Install and smoke run | C | Mon 7 |
| 1 Copy Virne into `cn/`, licence and CI | C | Tue 8 |
| 2 Experiment runner and baselines | C | Sat 12 (baselines recorded) |
| 3 CSP placement solver (`csp_only`, `bt_only`) | C | Fri 18 |
| 4 Tabu improvement (`csp_tabu`) | C | Sat 19 |
| 5 Full experiments and charts | C | Mon 21 (CN freeze, evening) |
| 6 Report, zip, viva | C leads, all help | Tue 22 |

The AI week (13 to 15 Dec) has no CN work, as in the DSA plan. If the team keeps the design's original start of 16 Dec, Tasks 0 to 2 move to 16 and 17 Dec and the rest stay as they are.

## Review focus

1. **`p_net` is untouched after a failed request.** Test: `test_failure_leaves_p_net_unchanged`, using the same resource snapshot as Virne's own tests.
2. **`deploy_with_node_slots` returns `None`.** Every call site reads `solution['result']`. Test: `test_routing_failure_is_detected`.
3. **Two virtual nodes never share a physical node** (`reusable` is false). Test: `test_nodes_are_distinct`.
4. **Forward checking prunes links one at a time.** Two virtual links can each fit alone but not together. So a full assignment can still fail routing, and the search must treat that as a dead end and keep searching. Test: `test_shared_bandwidth_dead_end_backtracks`.
5. **Deep copies are slow.** Each neighbour evaluation copies the network. Count evaluations per request, keep them within the budget measured in Task 0, and record the count in the solution so the report can show it.

---

### Task 0: Install and smoke run (C)

- [ ] **Step 1:** Create a virtual environment in `cn/.venv` with Python 3.14 and run `pip install -e <clone of Virne at cbd19aa>`. The first install downloads torch, which is about 200 MB.
- [ ] **Step 2:** Run the README's small experiment:

```bash
virne solver.solver_name=nrm_rank v_sim_setting.num_v_nets=10 training.use_cuda=false "logger.backends=[console]"
```

  Expected: it prints `Complete` and writes `results/virne/nrm_rank/<run-id>/summary.csv`.
- [ ] **Step 3:** Time 1000 requests with `nrm_rank` and with `ts_meta` on the default network. This sets the time budget for Task 5 and the evaluation budget for Task 4.
- [ ] **Step 4:** If Step 1 or 2 fails on Windows and the problem is not fixed in an hour, move to Google Colab with Python 3.12, using the same commands. Write down what failed in `cn/README.md`.

### Task 1: Copy Virne into `cn/`, licence and CI (C)

**Files:**
- Create: `cn/virne/` (a copy of the repo at `cbd19aa` without `.git`, about 5.5 MB), `cn/virne/CHANGES.md`, `cn/README.md`, `cn/tests/__init__.py`, `cn/tests/test_style.py`, `.github/workflows/cn.yml`

- [ ] **Step 1:** Copy the repo. Leave out `.git`, and keep `LICENSE` and `README.md`. Add `cn/.venv/` and `cn/results/` to `.gitignore`, except `cn/results/final/`, which is added explicitly.
- [ ] **Step 2:** `CHANGES.md` starts with the upstream URL, the commit, the licence, the authors' credit, and an empty list of changed files.
- [ ] **Step 3:** `cn/tests/test_style.py` checks the comment rules on our own files only: the solver module, the experiment scripts and our tests. It has its own copy of the rule checks, because `cn/` cannot import from `ai/`.
- [ ] **Step 4:** Write `.github/workflows/cn.yml`.
  - It runs on pushes and pull requests touching `cn/**`, on `ubuntu-latest` with Python 3.12.
  - It installs CPU torch first (`pip install torch --index-url https://download.pytorch.org/whl/cpu`), then `pip install -e cn/virne pytest`.
  - It runs `pytest cn/tests cn/virne/tests/solver/test_csp_tabu.py -q`.
- [ ] **Step 5:** Commit with `chore(cn): copy of Virne at cbd19aa with licence and CI`.

### Task 2: Experiment runner and baselines (C)

**Files:**
- Create: `cn/experiments/run.py`, `cn/experiments/plots.py`
- Output, not committed: `cn/results/<group>/...`, `cn/results/results.csv`

**`run.py`** runs one `virne` command per solver, topology and seed, with Hydra overrides:

```
solver.solver_name=<solver>
experiment.seed=<seed>
v_sim_setting.num_v_nets=1000
training.use_cuda=false
"logger.backends=[console]"
experiment.save_root_dir=<absolute path to cn/results/<group>>
p_net_setting.topology.file_path=<absolute path to Geant.gml>    (GEANT runs only)
```

It then reads every `summary.csv` into one `results.csv` with these columns: `solver, topology, seed, acceptance_rate, avg_r2c_ratio, long_term_time_r2c_ratio, seconds, seconds_per_request`. Runs execute in parallel with `--jobs`, as in the AI runner.

| Setting | Values |
|---|---|
| Solvers | `nrm_rank`, `grc_rank`, `rw_rank` (from the design), `ts_meta` (Virne's tabu), then ours: `bt_only`, `csp_only`, `csp_tabu` |
| Topologies | Default 100-node Waxman, and GEANT |
| Seeds | 0 to 4 |
| Requests | 1000 per run (Virne's default) |
| Load sweep *(call)* | Arrival rate 0.04 (default), 0.06 and 0.08 on Waxman only, for `nrm_rank`, `ts_meta` and `csp_tabu`. This shows where the gap grows |

- [ ] **Step 1:** Run `run.py --quick` (1 seed, 50 requests, baselines only) and check that every row is filled in.
- [ ] **Step 2:** Record the full baselines (the four Virne solvers × 2 topologies × 5 seeds) by Sat 12. Commit the scripts with `feat(cn): experiment runner and baselines`.

### Task 3: CSP placement solver (C)

**Files:**
- Create: `cn/virne/virne/solver/heuristic/csp_tabu.py`
- Modify: `cn/virne/virne/solver/heuristic/__init__.py` (import and `__all__`), `cn/virne/CHANGES.md`
- Test: `cn/virne/tests/solver/test_csp_tabu.py`

**Interfaces:**

```python
# Backtracking with MRV and forward checking over virtual nodes
@SolverRegistry.register(solver_name="csp_only", solver_type="heuristic")
class CspSolver(Solver):
    # Node limit and time limit for one request
    MAX_NODES = 2000
    TIME_LIMIT = 1.0
    def __init__(self, controller, recorder, counter, logger, config, **kwargs): ...
    def solve(self, instance: dict) -> Solution: ...
    def search(self, v_net, p_net) -> dict | None: ...
    def evaluate(self, v_net, p_net, slots: dict) -> Solution: ...

# The same search without forward checking, for the ablation
@SolverRegistry.register(solver_name="bt_only", solver_type="heuristic")
class BacktrackSolver(CspSolver):
    FORWARD_CHECK = False
```

**Search** (with `self.stats` counting nodes, backtracks and routing failures):
- **Variables** are virtual nodes. Each **domain** is `controller.find_candidate_nodes(v_net, p_net, v)`. If any domain is empty, reject at once.
- **MRV:** pick the unassigned virtual node with the fewest values left. Break ties by highest degree, then by largest CPU demand.
- **Value order:** prefer physical nodes with the smallest total hop distance to the physical nodes of the virtual neighbours already placed. Break ties by most free CPU. Hop distances come from one BFS per placed neighbour, cached for the request.
- **Forward checking:** after assigning `v` to `p`, remove `p` from every other domain. Then, for each unassigned neighbour `u` of `v`, keep only the physical nodes reachable from `p` over links whose free bandwidth is at least the demand of the virtual link `(v, u)`. That is one BFS on the graph that Virne's `controller.topology_analyzer.create_available_network(v_net, p_net, (v, u))` returns, which keeps only links with enough free bandwidth. Any empty domain means backtrack. Removals are recorded on a stack and undone on backtrack.
- **Complete assignment:** call `evaluate`. It builds `Solution.from_v_net(v_net)`, calls `controller.deploy_with_node_slots(..., inplace=False, shortest_method=self.shortest_method, k_shortest=self.k_shortest)`, then `counter.count_solution`. If `solution['result']` is false (shared bandwidth, see review focus 4), treat it as a dead end and backtrack.
- **Limits:** when the node or time limit runs out, reject the request.
- **`solve`:**
  - When a feasible solution is found, call `controller.deploy(v_net, p_net, solution)` and return it, exactly as `BaseMetaHeuristicSolver.solve` does.
  - Otherwise, return `Solution.from_v_net(v_net)` with `result` false and `p_net` untouched.

- [ ] **Step 1: Write the failing tests.** Build small networks with the same helpers as Virne's `tests/core/test_mapping.py` (`make_p_net`, `make_v_net`, `make_controller`), but with a real `Counter`:

```python
def test_registered():
    assert SolverRegistry.get("csp_tabu") is CspTabuSolver
    assert SolverRegistry.get("csp_only") is CspSolver

def test_nodes_are_distinct():
    ...

def test_failure_leaves_p_net_unchanged():
    # A virtual node needs more CPU than any physical node has
    ...

def test_forward_checking_avoids_greedy_dead_end():
    # Greedy order_rank puts the first node on the biggest physical node,
    # which has no link with enough bandwidth. csp_only succeeds
    ...

def test_routing_failure_is_detected():
    ...

def test_shared_bandwidth_dead_end_backtracks():
    # Two virtual links each fit alone but not on the same physical link
    ...

def test_forward_checking_expands_fewer_nodes():
    # On the same instance, bt_only records more nodes than csp_only
    ...
```

- [ ] **Step 2:** Run `pytest cn/virne/tests/solver/test_csp_tabu.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement as described, and add the files to `CHANGES.md`.
- [ ] **Step 4:** Run again. Expected: PASS. Then run a 50-request smoke test through the `virne` command with `solver.solver_name=csp_only`.
- [ ] **Step 5:** Commit with `feat(cn): CSP node placement with forward checking`.

### Task 4: Tabu improvement (C)

**Files:** the same module and test file.

```python
# CSP placement, then tabu search on the embedding cost
@SolverRegistry.register(solver_name="csp_tabu", solver_type="heuristic")
class CspTabuSolver(CspSolver):
    ITERATIONS = 30
    SAMPLE = 12
    TENURE = 7
    def improve(self, v_net, p_net, slots: dict, start: Solution) -> Solution: ...
```

**Tabu search:**
- It starts from the CSP solution. The objective is `solution['v_net_cost']`.
- **Moves:**
  - relocate one virtual node to another candidate physical node that is not in use;
  - swap the physical nodes of two virtual nodes.
- Each step samples `SAMPLE` moves and evaluates each with `evaluate`. Moves that cannot be routed are skipped.
- It takes the cheapest move that is not tabu. A tabu move is allowed only if it beats the best cost so far (aspiration).
- After a move, the pair (virtual node, physical node it left) becomes tabu for `TENURE` steps.
- It stops after `ITERATIONS` steps, or at the time limit.
- It returns the best solution seen. That is never worse than the start, because the start is the first best.
- Set `SAMPLE` and `ITERATIONS` from the Task 0 timing, so that `csp_tabu` stays within about 3× the time `ts_meta` takes per request *(call)*.

- [ ] **Step 1: Write the failing tests:**
  - `test_tabu_never_worse_than_start`;
  - `test_tabu_finds_cheaper_embedding`: a small instance where the CSP's first answer uses a long path and a swap shortens it;
  - `test_same_seed_same_result`: run twice with seed 0 and compare.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Implement, using `random.Random(seed)` with the seed from `config.experiment.seed`.
- [ ] **Step 4:** Run again. Expected: PASS.
- [ ] **Step 5:** Commit with `feat(cn): tabu improvement of the CSP embedding`.

### Task 5: Full experiments and charts (C)

- [ ] **Step 1:** Run every solver in the Task 2 table. That is 7 solvers × 2 topologies × 5 seeds = 70 runs, plus the load sweep. Run overnight if Task 0's timing says it is long.
- [ ] **Step 2:** `plots.py` makes these, using the same fixed colour order as the AI charts:
  - acceptance rate per solver and topology (grouped bars with error bars across seeds);
  - long-term revenue-to-cost per solver and topology;
  - seconds per request, on a log scale;
  - acceptance rate against arrival rate for the load sweep;
  - a Markdown table of the means and standard deviations.
- [ ] **Step 3:** Ablations to report:
  - `bt_only` against `csp_only` (what forward checking buys in nodes and acceptance);
  - `csp_only` against `csp_tabu` (what tabu buys in revenue-to-cost);
  - `ts_meta` against `csp_tabu` (our tabu against theirs).
- [ ] **Step 4:** Commit the final CSV and charts to `cn/results/final/` with `feat(cn): final experiment results`.

### Task 6: Report, zip and viva (C leads)

- [ ] **Step 1:** The report covers:
  - the problem (online virtual network embedding);
  - the base paper and what Virne provides;
  - our change, with the "Why ours is different" section first;
  - the CSP formulation (variables, domains, constraints, MRV, forward checking);
  - the tabu design;
  - the results from Task 5;
  - limits: forward checking checks links one at a time; per-request limits can reject a request that could have been solved; results come from one simulator.
- [ ] **Step 2:** In `cn/README.md`, give the install steps, the command for one run, the command to rerun everything, and the credit to Virne's authors.
- [ ] **Step 3:** Build the zip with `scripts/make_zip.py cn`, which leaves out `.venv` and results that are not final. Unzip it on a teammate's laptop (or a fresh Colab), install, and run the tests and one 50-request run of `csp_tabu`.
- [ ] **Step 4:** Give A and B a 20-minute walkthrough of the solver before Mon 21. In the viva, everyone should be able to explain MRV, forward checking and the tabu move set.

# Requirements, design and tests: Breadboard Optimizer (DSA, AI) and Network Embedding (CN)

Sections 1 to 11 are the original design, revised 5 Dec 2026, with small corrections to match the finished CN project. Sections 12 to 15 were added on 29 Dec 2026, after the CN project was built. They describe the finished CN project.
Deadlines: **AI 15 Dec 2026**, DSA and CN **23 Dec 2026**.
Team: Muhammad Talha (lead), Usama Gulzar, Abdul Rafay

Items marked *(call)* are proposals the team can overrule.

## 1. What we are building and why

| Course | Language | Project |
|---|---|---|
| DSA | C++ only | Breadboard optimizer |
| AI | Python only | The same breadboard optimizer |
| CN | Python | A new solver inside Virne, a published network benchmark |

**The breadboard optimizer** takes a Boolean expression or truth table and finds the cheapest build it can: which chips to buy, where each one sits and every wire, with a proof that the build is correct.

**The DSA and AI versions do the same job with the same algorithms.** Each is complete, neither calls the other, and neither is a reduced version. We design the algorithms once and write them in both languages.

### What each instructor asked for

| Course | Feedback | Our answer |
|---|---|---|
| DSA | An open-source library might already do this | Our own data structures and a full physical build, not only a smaller expression |
| AI | The proposed algorithms are too simple | Cartesian Genetic Programming and tabu search, on top of the course algorithms |
| CN | Start from a recent paper with public code and change it considerably | A modified copy of Virne containing our own solver |

## 2. Scope

### Must ship
1. Both optimizers solve and verify all 10 circuits from the AI proposal: half adder, full adder, half subtractor, 2-bit comparator, 2-to-4 decoder, 2:1 MUX, 3-input majority, 4-bit even parity, and two lab problems, a dice display and a Gray code to binary converter.
2. A breadboard picture and a pin-by-pin wiring guide for each circuit.
3. The evaluations each proposal promised (section 6).
4. One new Virne solver, compared with Virne's own solvers.
5. Two circuits built on a real breadboard.
6. Three submission zips, each tested on a machine other than the author's.

### Out of scope
Web app, web server (changed later: all three projects got a demo page that runs on the user's own computer), ant colony optimisation, training neural networks, rack and cabling layout, sequential circuits, signal delay, more than one breadboard.

### Failure even if the code works
- A team member cannot explain the code in a viva.
- The live demo has no saved results to fall back on.

## 3. Approaches considered

| Approach | Trade-off | Verdict |
|---|---|---|
| Everything in C++ | One language, but Virne has to be rewritten | Dropped |
| AI in Python on top of the C++ engine | Least code, but AI is not independent | Rejected by Talha |
| **Full optimizer in C++ for DSA and again in Python for AI; CN in Python on Virne** | Both projects stand alone, but the optimizer is written twice | **Chosen by Talha** |

## 4. Folder layout

```
Project/
├── dsa/            C++ optimizer, with its own data and tests
├── ai/             Python optimizer, with its own data and tests
├── cn/
│   ├── virne/      modified copy of Virne
│   ├── experiments/
│   ├── studio/     VNE Studio, the demo page
│   ├── results/    saved experiment results
│   └── tests/
├── scripts/        builds one zip per folder
└── docs/
```

Each of the three folders is one submission and depends on nothing outside itself.

## 5. The optimizer (same in both languages)

### 5.1 Stages

| Stage | Method |
|---|---|
| 1. Minimize | Quine–McCluskey, then Petrick's method, written by us. Gives a correct starting circuit and a cost to beat. |
| 2. Choose gates | Small circuits: A* that adds one gate at a time. Larger circuits: Cartesian Genetic Programming, which starts from the best circuit so far and evolves cheaper ones. |
| 3. Place | Backtracking with MRV and forward checking: gates to chip slots, chips to columns |
| 4. Wire | Kruskal's MST per signal, A* grid routing, then hill climbing, simulated annealing and tabu search to shorten wires |
| 5. Verify | Rebuild the circuit from the strips and wires with union-find, then simulate every input row |

Stage 2 uses all six chip types, including XOR, with shared signals and gate morphing. Each signal is stored as its truth table in one 32-bit word (5 inputs = 32 rows).

### 5.2 Optimizing the whole build
The smallest expression is often not the cheapest circuit, so the optimizer compares complete builds:

1. Stage 2 keeps the best few circuits, not just one.
2. Each one is packed, placed and wired, and gets a full cost.
3. A circuit is dropped as soon as its chip cost alone reaches the best full cost so far (branch and bound).
4. The cheapest verified build wins.

Why XOR matters (2-input gates, no sharing):

| Circuit | Chips from the minimized expression | Chips with XOR |
|---|---|---|
| 4-bit even parity | 9 | 1 |
| Full adder | 6 | 2 |

**Limit:** the number of possible circuits grows very fast with each gate, so A* will only finish on small circuits. The output says whether a result is proven cheapest or the best found in the time limit.

### 5.3 Breadboard rules
- A 14-pin chip straddles the centre gap and covers 7 columns.
- Each column half is one strip of 5 holes. A chip pin uses one, leaving 4.
- Every chip needs power and ground. Unused gate inputs are tied to ground.
- The 7402 has a different pinout from the other 2-input chips.

### 5.4 Cost
- **Price mode:** chip prices plus wire cost.
- **Expected cost mode:** adds failure probability × repair cost for each chip and wire. The probabilities are our own assumptions, and the reports must say so.

### 5.5 Using it
- DSA: `bbopt solve <circuit>`
- AI: `python -m bbopt solve <circuit>`

Both read the same plain-text format and write a wiring guide, an SVG picture that opens in any browser, and statistics.

### 5.6 What differs between the two versions
Only what the language forces:

| | DSA (C++) | AI (Python) |
|---|---|---|
| Containers | Written by us, no STL containers *(call)* | Python built-ins |
| Speed | Faster | Slower, so it may need more time to reach the same answer on larger circuits |

Containers to write for C++, about 2 person-days including tests: dynamic array, hash map and hash set, stack, queue and sort. The indexed heap, union-find and bitset were already in the proposal. `std::string` and file streams are allowed (confirmed by the instructor). Other standard headers that are not containers (`<cstdint>`, `<chrono>`, `<random>`) are assumed allowed. No third-party libraries.

### 5.7 Keeping them the same
Both versions are tested on the same circuits. Where both prove a result is cheapest, the costs must match. A mismatch means one of them has a bug.

**Mantiq** (mantiq.usamagulzar.com, Usama's K-map API) is used only in tests, to check that our stage 1 gives an equally small expression. Neither optimizer calls it, so both work offline. *(call)*

## 6. Evaluation

Each report covers only its own project. These are the comparisons the proposals already promised:

- **DSA:** A* against uniform-cost and greedy search, plus data structure timings.
- **AI:** optimized builds against a plain AND-OR-NOT build, hill climbing against simulated annealing, and results with and without gate morphing and strip-aware placement.

## 7. CN: extending Virne

Base paper: Wang et al., *Virne: A Comprehensive Benchmark for RL-based Network Resource Allocation in NFV*, arXiv 2507.19234, listed as accepted at ICLR 2026. Code: github.com/GeminiLight/virne, Apache-2.0.

**The problem:** requests for small virtual networks arrive over time. Each virtual node needs a physical node with enough capacity, and each virtual link needs a path with enough bandwidth.

**Our change:**
1. Choose nodes by backtracking with MRV and forward checking, rejecting choices that leave a link with no usable path.
2. Improve the result with tabu search, adapted from the AI project.

**How it plugs in:** a new solver class registered with `SolverRegistry.register(...)` that implements `solve(instance)` and returns a `Solution`. It lives inside our copy of Virne, next to the built-in heuristics.

**Comparison:** Virne's `nrm_rank`, `grc_rank`, `rw_rank` and its tabu search `ts_meta`, with the same settings and 5 seeds, on its default 100-node network and on GEANT if the file ships with the repo. Metrics: acceptance rate, revenue-to-cost and solve time.

**Licence:** keep Virne's LICENSE file, mark the files we changed, and credit the authors.

**Installation risk:** Virne needs Python 3.12 or newer and lists 3.12 and 3.13. Talha's laptop has only 3.14. Windows support is unconfirmed, and it installs PyTorch. Try Python 3.12 on Windows first. If it isn't running by the end of 6 Dec, use Google Colab.

## 8. Who does what

Each person writes their stages in Python first, for the AI deadline, then ports them to C++. That way everyone knows their part in both projects.

| Role | Builds | Leads |
|---|---|---|
| **A: Talha** | Stage 2, cost model, whole-build search (5.2), commands | AI report |
| **B** | C++ containers, stages 1, 3 and 5, C++ port of the SVG picture | DSA report, physical builds |
| **C** | Stage 4, SVG picture and wiring guide (Python), Virne solver | CN report |

Usama and Abdul choose between B and C. Everyone reviews code outside their own area and gives the others a 20-minute walkthrough before the AI freeze.

**Workflow:** short branches, one review per pull request, and `main` always builds. The 10 circuits run as automatic tests on every pull request.

## 9. Schedule

Nothing is cut. Python (AI) comes first because its deadline is earlier, and the finished Python version is the reference for the C++ port.

| Dates | Done when |
|---|---|
| Sat 5 – Sun 6 Dec | File format, chip list and the 10 circuits written. Python skeleton for every stage. One hour to try installing Virne. Chips bought. |
| Mon 7 – Wed 9 Dec | Python solves and verifies all 10 circuits with a simple version of every stage. |
| Thu 10 – Sat 12 Dec | Python has every algorithm in section 5. |
| Sun 13 – Mon 14 Dec | AI evaluations, charts, physical builds, report and slides. **AI code freeze: Sun 13, evening.** C records the Virne baselines. |
| Tue 15 Dec | **Submit AI.** |
| Wed 16 – Mon 21 Dec | C++ port, stage by stage, with each person porting their own stages. The Python results are the expected answers. C builds the Virne solver alongside stage 4. **DSA and CN freeze: Mon 21, evening.** |
| Tue 22 – Wed 23 Dec | DSA and CN reports, benchmarks, zips and rehearsal. **Submit DSA and CN.** |

**AI has no slack.** If Python doesn't have every algorithm by the end of Sat 12 Dec, the team decides that day what to do: work extra hours, or ask the instructor. Don't let it slide into Monday.

## 10. Questions for instructors

Answered: the same project may be submitted to DSA and AI, and `std::string` and file streams are allowed.

Still open:

| Course | Question | If the answer is no |
|---|---|---|
| AI | Are Cartesian Genetic Programming and tabu search advanced enough? | Ask which algorithm they would accept, and swap it in |
| CN | Is a new solver inside Virne a considerable enough change? | Ask what else they want changed |

Also confirm the dates of final exams, and whether the AI deadline on 15 Dec includes the report and presentation.

## 11. Left to the builder

Internal data layouts, A* heuristics (admissible wherever we claim the best answer), search parameters, the two lab problems, and file names within each folder.

## 12. CN functional requirements

What the system does.

| ID | The system shall |
|---|---|
| FR1 | Load a physical network, Waxman with 100 nodes or GEANT with 40 nodes |
| FR2 | Generate a random virtual network request from a seed |
| FR3 | Accept a request typed by hand, and refuse an invalid one with a clear message |
| FR4 | Solve a request with any of seven solvers, and compare two answers side by side |
| FR5 | Show the placement, paths, cost, revenue, revenue to cost ratio and solve time |
| FR6 | Deploy an accepted answer on the network, and release it later |
| FR7 | Show how our own solvers found an answer, step by step |
| FR8 | Run a live simulation with one or two solvers and show its charts |
| FR9 | Show the saved experiment charts and table |
| FR10 | Run all experiments from one command, and resume them after an interruption |

## 13. CN non-functional requirements

How well the system does it.

| ID | Type | Requirement |
|---|---|---|
| NFR1 | Performance | The placement search and the tabu search each stop after about 20 seconds per request |
| NFR2 | Reliability | Solving a request never changes the physical network |
| NFR3 | Repeatability | The same seed gives the same request, and the same answer unless a time limit is reached |
| NFR4 | Security | The server listens only on the user's own computer, and serves only its page and result files |
| NFR5 | Usability | One command sets up and starts the studio |
| NFR6 | Portability | The launcher supports Windows, Mac and Linux |
| NFR7 | Availability | The studio works offline after the first setup |
| NFR8 | Maintainability | Our code follows the comment rules in `CLAUDE.md` |

## 14. CN automated tests

There are 72 automated tests. All of them passed on Windows with Python 3.12 on 29 Dec 2026.

| File | Tests | Type | Covers |
|---|---|---|---|
| `cn/virne/tests/solver/test_csp_tabu.py` | 17 | Unit | Our three solvers and their search trace |
| `cn/tests/test_studio.py` | 25 | Integration | The studio API, server and simulation |
| `cn/tests/test_manual.py` | 14 | Unit | Checks on requests typed by hand |
| `cn/tests/test_start.py` | 7 | Unit | The launcher |
| `cn/tests/test_run_resume.py` | 5 | Unit | Resuming experiments |
| `cn/tests/test_style.py` | 4 | Static check | Code style |

The main test cases, each linked to its requirement:

| ID | Requirement | Test | Expected result | Status |
|---|---|---|---|---|
| TC1 | FR1 | `test_waxman_network_has_positions_and_capacities` | 100 nodes with all resources free | Pass |
| TC2 | FR1 | `test_geant_uses_its_coordinates` | 40 nodes and 61 links in the right places | Pass |
| TC3 | FR2, NFR3 | `test_request_is_the_same_for_the_same_seed` | Two requests with the same seed are equal | Pass |
| TC4 | FR3 | `test_good_request_is_read` | A valid typed request is read correctly | Pass |
| TC5 | FR3 | `test_bad_request_is_refused` | Twelve different mistakes are all refused | Pass |
| TC6 | FR4, FR5, NFR2 | `test_solve_result_shape_and_network_unchanged` | All seven solvers give a complete answer, and the network does not change | Pass |
| TC7 | FR4 | `test_solve_needs_a_request` | Solving without a request gives an error | Pass |
| TC8 | FR6 | `test_deploy_uses_resources_and_release_gives_them_back` | Deploy uses the CPU asked for, and release returns everything | Pass |
| TC9 | FR7 | `test_trace_does_not_change_the_result` | Recording the search gives the same answer | Pass |
| TC10 | FR8 | `test_simulation_runs_in_the_background` | Two solvers each finish 10 requests | Pass |
| TC11 | FR9 | `test_results_empty_and_full` | Results load, and an empty folder gives no error | Pass |
| TC12 | FR10 | `test_finished_tasks_are_skipped` | Finished runs are not repeated | Pass |
| TC13 | NFR3 | `test_same_seed_same_result` | The tabu solver gives the same answer twice | Pass |
| TC14 | NFR4 | `test_static_files_stay_in_their_folder` | A file outside the page folder is not served | Pass |
| TC15 | NFR5 | `test_setup_runs_once` | A second start does not install again | Pass |
| TC16 | NFR8 | `test_comment_rules` | Every comment follows the rules | Pass |

## 15. CN manual tests and gaps

These need a person at the page. Fill in the result after running each one.

| ID | Requirement | Steps | Expected result | Status |
|---|---|---|---|---|
| MT1 | NFR5 | Run `python cn/start.py` on a computer without the project set up | The studio opens in the browser | Not recorded |
| MT2 | FR4, FR5 | Make a request, pick two solvers and solve | Both answers appear, and the chosen one is drawn on the map | Not recorded |
| MT3 | FR6 | Deploy the answer, then release it | The map and totals change, then go back | Not recorded |
| MT4 | FR7 | Open the search view and step through it | Each step is explained and shown on the map | Not recorded |
| MT5 | FR8 | Start a simulation with two solvers | Both charts grow while it runs | Not recorded |
| MT6 | NFR7 | Turn off the internet and start the studio again | The studio still works | Not recorded |
| MT7 | NFR6 | Repeat MT1 on Mac and Linux | The studio opens in the browser | Not recorded |

Known gaps:

- No automated test covers the page in the browser, the chart script or the map builder.
- No automated test covers the time limits in NFR1.
- The saved results in `cn/results/final` were made with a time limit of 10 seconds, before it was raised to 20.

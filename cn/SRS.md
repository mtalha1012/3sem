# Software Requirements Specification: Virtual Network Embedding with Virne

Course: Computer Networks
Team: Muhammad Talha (lead), Usama Gulzar, Abdul Rafay

## 1. Introduction

### 1.1 Purpose
This document describes what the project does, how well it must do it, how it is designed and how it is tested.

### 1.2 The problem
Virtual network embedding places small virtual networks on one physical network. Requests arrive over time. Each virtual node needs its own physical node with enough CPU, and each virtual link needs a path with enough bandwidth. A request is accepted only if all of it fits.

A good solver accepts many requests and keeps paths short, because a longer path uses bandwidth on more physical links.

### 1.3 Terms

| Term | Meaning |
|---|---|
| Physical network | The real network with CPU on its nodes and bandwidth on its links |
| Request | A virtual network that asks for CPU and bandwidth |
| Acceptance rate | Accepted requests divided by all requests |
| Revenue | The CPU and bandwidth a request asks for |
| Cost | The CPU used, plus the bandwidth used on every physical link of every path |
| CSP | Constraint satisfaction problem |
| MRV | Minimum remaining values, choose the virtual node with the fewest options first |
| Waxman | A random network model where close nodes are more likely to be linked |
| GEANT | The European research network |

## 2. Scope

### 2.1 In scope
- New solvers inside a copy of Virne, a published benchmark for this problem.
- A comparison with solvers that come with Virne.
- VNE Studio, a demo page that runs on the user's own computer.

### 2.2 Out of scope
- Hosting the studio on a public server.
- Training neural networks.
- Controlling real network hardware.

### 2.3 Users

| User | Uses the system to |
|---|---|
| Student or teacher | See how requests are placed and how the search works |
| Researcher | Compare solvers on the same requests and networks |

## 3. Base project

The project builds on Virne, from Wang et al., *Virne: A Comprehensive Benchmark for RL-based Network Resource Allocation in NFV*, arXiv 2507.19234. The code is at github.com/GeminiLight/virne under the Apache-2.0 licence.

Virne provides the simulator, the network models and the baseline solvers. Our work is the three solvers, the experiment scripts and VNE Studio. `virne/CHANGES.md` lists the files we added or changed inside Virne.

## 4. Design

### 4.1 Our solvers

| Solver | Method |
|---|---|
| `csp_only` | Backtracking with MRV and forward checking, returns the first placement that can be routed |
| `bt_only` | The same search without the bandwidth check, used to measure what forward checking adds |
| `csp_tabu` | Starts from the `csp_only` answer, then lowers its cost with tabu search |

1. List the physical nodes that can hold each virtual node.
2. Pick the virtual node with the fewest options left.
3. Try physical nodes close to the neighbours already placed.
4. Remove options that can no longer be reached with enough bandwidth.
5. Go back when a virtual node has no options left, or when the links cannot be routed.
6. For `csp_tabu`, move or swap nodes for up to 30 steps and keep the cheapest answer found.

### 4.2 Parts of the system

| Part | Job |
|---|---|
| `virne/` | The copy of Virne, with our solvers in `virne/virne/solver/heuristic/csp_tabu.py` |
| `experiments/` | Runs every solver and makes the charts and table |
| `results/final/` | The saved experiment results |
| `studio/` | The server, the API and the web page |
| `tests/` | Our automated tests |
| `start.py` | Sets up and starts the studio |

The page calls the API, the API calls Virne, and Virne calls the chosen solver. The experiments use the same solver code.

### 4.3 Evaluation
Our solvers are compared with `nrm_rank`, `grc_rank`, `rw_rank` and `ts_meta` from Virne. Each solver runs with 5 seeds and 1000 requests per run, on Waxman with 100 nodes and GEANT with 40 nodes. The measures are acceptance rate, revenue to cost ratio and time per request.

## 5. Constraints

- Virne needs Python 3.12 or 3.13.
- The first setup needs an internet connection and about 1 GB of disk space.
- Virne's licence file and credits must stay in the project.

## 6. Functional requirements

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

## 7. Non-functional requirements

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
| NFR8 | Maintainability | Our code follows one comment style, checked by a test |

## 8. Automated tests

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

## 9. Manual tests and gaps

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

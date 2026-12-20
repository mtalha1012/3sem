# bbopt in C++ (DSA project)

The same breadboard optimizer as `ai/`, written again in C++ on data structures we wrote ourselves. Give it a Boolean function with up to 6 inputs and 8 outputs. It returns the cheapest verified build it can find on one 830-point breadboard: which 74-series chips to buy, where each chip sits, every wire hole to hole, and a check that the physical build is correct.

C++17, CMake 3.20 or newer. No third-party libraries and no STL containers.

## Build and test

Run every command from this `dsa` folder.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

On Windows this works with Visual Studio (2022 or newer, with "Desktop development with C++") or with MSYS2 g++. The whole suite takes about 3 to 4 minutes when the tests run one after another, mostly the whole-build search on all 10 circuits.

## Use it

```bash
build/bbopt solve data/circuits/full_adder.txt --out out/full_adder
```

With Visual Studio the program is at `build/Release/bbopt.exe`. The options, the circuit file format and the three output files (`guide.txt`, `board.svg` and `stats.txt`) are the same as in the Python version. Exit code 0 means verified, 1 means not verified or the circuit does not fit on one board, and 2 means bad input.

| Option | Meaning |
|---|---|
| `--gates best` (default) | Whole-build search: SOP, the formula as written, A*, then CGP, compared by full cost with branch and bound |
| `--gates sop` / `canonical` / `formula` | Minimized SOP / one AND term per row / the expression exactly as written |
| `--gates astar` / `ucs` / `greedy` / `cgp` | One gate-choosing method on its own |
| `--improve none\|hc\|sa\|tabu` | Wire improvement. Default is `tabu` for `best` and `none` otherwise |
| `--mode price\|expected` | Expected mode adds failure probability × repair cost (our own assumptions) |
| `--no-morph`, `--no-strip-aware` | Turn off gate morphing or strip-aware placement |
| `--time SECONDS`, `--seed N`, `--catalog FILE` | Search time limit (default 60), random seed, chip file (default `data/chips.txt`) |

## GUI

The same front end as the Python version, BreadWeaver, served by this engine on your own machine.

```bash
build/bbopt studio                    # serves http://127.0.0.1:8765/ and opens the browser
build/bbopt studio --port 9000 --no-browser
build/bbopt studio --precompute --time 60   # saves the best build of the 10 library circuits to ui/cache
```

The page files live in `ui/` (an exact copy of `ai/bbopt/studio/static/`) and saved builds in `ui/cache/`. CMake builds the full paths of `ui/` and `data/` into the program, so it works from any folder; `--ui DIR` serves another page folder. The server listens on 127.0.0.1 only. Every request gets its own thread, so the page can ask how far a solve is while it runs.

| File | What it does |
|---|---|
| `src/http` | HTTP/1.1 server on plain sockets, one thread per connection (Winsock on Windows, POSIX elsewhere): read the head up to the blank line, then `Content-Length` bytes of body, answer with `Connection: close` |
| `src/json` | JSON writer that builds a `std::string` and adds the commas itself |
| `src/studio` | The API routes, the same as the Python version (`GET /api/info`, `/api/library`, `/api/progress`, `/api/cached?id=`, `POST /api/parse`, `/api/solve?...`), with `"engine": "cpp"`. Signal truth tables go out as lowercase hex text, because a browser cannot hold a 64-bit number exactly. Any other GET is a file from `ui/`, never one outside it |

The routes and JSON shapes are in `docs/plans/2026-12-06-studio-ui.md`. `solve` takes an optional `SearchTrace` that records every candidate circuit and what branch and bound did with it, for the search view.

## Our data structures (`ds/`)

| File | Structure | Used for |
|---|---|---|
| `vec.h` | Growable array that doubles when full | Everything |
| `hash_map.h`, `hash_set.h` | Hash map with chaining that keeps insertion order like a Python dict | A* visited set, structural hashing, nets, placements |
| `stack.h`, `queue.h` | Stack on a `Vec`, queue as a ring buffer | Pruning, backtracking undo, Kahn's topological sort |
| `min_heap.h` | Binary min heap | A*, UCS and greedy frontiers, Kruskal's edges, A* routing |
| `sort.h` | Stable merge sort | Every sort, stable like Python's `sorted` |
| `dsu.h` | Union-find with path compression and union by size | Kruskal's MST, verification |
| `bitset.h` | Fixed-size bit set | Plugged holes, blocked points and gaps on the routing grid |
| `perm.h` | Next permutation in lexicographic order | Trying every chip order |

The hash map keeps insertion order, and the sort is stable. That is deliberate: the Python version breaks ties by dict order and by stable sorting, so with these two rules the C++ version makes the same choices. The parity test checks this (see below).

## Modules (`src/`)

Each file ports the Python module of the same name in `ai/bbopt/`. Python's `wire.py` is split into `grid`, `search`, `router` and `wire` here, so no file gets too long.

| Stage | Files | Method |
|---|---|---|
| Files | `truth`, `model`, `spec_io`, `catalog`, `text` | Truth tables in one `uint64_t` (64 rows for 6 inputs), recursive descent expression parser |
| 1. Minimize | `minimize` | Quine-McCluskey, then Petrick's method |
| 2. Choose gates | `synth`, `cgp` | A*, UCS and greedy over one gate at a time. Cartesian Genetic Programming, (1 + 4) strategy |
| 3. Place | `board`, `place` | Backtracking with MRV and forward checking, then the best chip order |
| 4. Wire | `wire`, `improve` | Kruskal's MST with the 5-hole strip limit. Hill climbing, annealing or tabu search on straight wires, then a tidy search that swaps pins and gates on the routed board |
| 4. Route | `grid`, `search`, `router` | Every hole and the lanes between them as numbered grid points, A* over (point, direction), and a router that tries several wire orders, reroutes wires that cross and straightens bends |
| 5. Verify | `verify` | Union-find over strips, driver checks, Kahn's sort, bit-parallel simulation |
| Whole build | `optimize`, `build`, `cost`, `parallel` | Genetic search in rounds, candidates sorted by chip cost, branch and bound. The studio runs independent jobs on all cores, the `solve` command uses one |
| Output | `guide`, `svg`, `main` | Wiring guide, SVG picture, statistics, the command |
| GUI | `json`, `http`, `studio` | JSON writer, socket server, the BreadWeaver API |

## Choices made in the port

1. **Same tie-breaks as Python.** Insertion-ordered hash map, stable sort, heap entries compared field by field like Python tuples, and hole rows and strip halves that sort in the same order as Python's strings. Every board routed from the same placement and wire order has the same wires as in Python.
2. **A* nodes live in one array.** Each node stores only its newest gate and its parent's index. Indices, not pointers, because a growing array moves its items. A cap of 6 million nodes stops the search as if it ran out of time, so memory stays bounded.
3. **Same random numbers as Python.** `rng.h` is our own Mersenne Twister, seeded and read the way Python's `random` module does it. With the same seed and the same number of steps, the genetic search and the wire improvement give the same answer in both versions. Whole builds stop on a clock, so there the faster C++ version gets further in the same time and may find a better board.
4. **Allowed headers.** `std::string`, file streams and `<iostream>` (allowed by the instructor), plus `<cstdint>`, `<chrono>`, `<cmath>`, `<stdexcept>` and `<filesystem>` (only to create the output folder and to check that a page file is a regular file), plus `<sstream>` to build text, `<functional>` for the server's request handler `<thread>` and `<atomic>` for the studio, and the system socket headers. These are not containers.

## Parity with the Python version

`scripts/export_expected.py` runs the Python version and writes `tests/expected.txt`. `tests/test_parity.cpp` then checks:

- Chip counts, gate counts and chip costs of the canonical, SOP and formula circuits match exactly.
- Each of those circuits that fits on a board has the same cost with routed wires and the same number of crossings.
- Hill climbing, annealing and tabu search (40 steps) and the genetic search (2000 generations) end at the same result for the same seed.
- Wherever Python proved A*'s answer cheapest, C++ proves the same chip cost.

Re-run the export whenever `data/chips.txt` changes. CI fails if `dsa/data` and `ai/data` differ.

## Benchmarks

```bash
build/bench_search 30     # A*, UCS and greedy on all 10 circuits, 30 seconds each
build/bench_ds            # hash map, heap against a sorted array, union-find, A* visited set
```

Both write a CSV and a Markdown table to `results/`.

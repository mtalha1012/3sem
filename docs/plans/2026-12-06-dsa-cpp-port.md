# C++ Breadboard Optimizer (DSA project) Implementation Plan

**Goal:** A standalone C++ program that does exactly what the Python optimizer in `ai/` does, built on data structures we wrote ourselves, plus the DSA evaluation, report and viva, due **Wed 23 Dec 2026**.

**Architecture:** A line-by-line port of the finished Python version, module by module. It has the same five stages, the same whole-build search, the same file formats and the same three output files. The Python code is the reference: when the two disagree, one of them has a bug, and the parity test (Task 13) finds it.

**Tech stack:** C++17, CMake 3.20 or newer, g++ 14.2 on the laptop, MSVC and g++ in CI. There are no third-party libraries and no STL containers.

**Spec:** `docs/design/2026-11-16-design.md`, sections 5 and 6.
**Reference code:** `ai/bbopt/`, frozen at the AI submission. Read the Python module before porting it. This plan only lists what changes in C++.

## Start date *(call)*

The design starts the port on Wed 16 Dec, after the AI submission. The AI code was finished on 6 Dec, so this plan starts on **Mon 7 Dec** and pauses for the AI freeze week:

- **7 to 12 Dec:** setup, containers, and simple versions of every stage.
- **13 to 15 Dec:** no DSA work. The AI report, slides, physical builds and submission come first.
- **16 to 21 Dec:** full algorithms, parity, benchmarks. **DSA freeze: Mon 21, evening.**

If the team would rather keep the original start, every date below moves to the same weekday from 16 Dec onward. The order stays the same.

## Global constraints

- Everything lives in `dsa/` and includes nothing from outside it. `dsa/data/` is a copy of `ai/data/`. A CI check outside both folders keeps the two copies identical (Task 0).
- **No STL containers** anywhere in `dsa/`, tests and benchmarks included. That rules out `vector`, `map`, `unordered_map`, `set`, `deque`, `list`, `queue`, `stack`, `priority_queue`, `array`, `pair` and `tuple`. We use our own containers in `dsa/ds/`.
- Allowed: `std::string`, file streams and `<iostream>` (the instructor confirmed these). `<cstdint>`, `<chrono>`, `<random>`, `<cmath>`, `<stdexcept>` and `<filesystem>` (only to create the output folder) are assumed to be allowed because they are not containers *(call)*. Ask the instructor about `<filesystem>`. If it is refused, the command requires `--out` to exist already.
- `<algorithm>` is not used. We write our own sort, permutations and min/max helpers, because they are part of what the DSA course marks.
- The code must compile without warnings under both g++ (`-Wall -Wextra`) and MSVC (`/W4`). So no compiler builtins such as `__builtin_popcount`.
- The comment rules in `CLAUDE.md` apply to every C++ file, including tests.
- Same input files, same command options, same output files and the same exit codes as Python: 0 verified, 1 not verified or board full, 2 bad input.

## Owners and dates

Each person ports the stages they own in the design (section 8). B and C are Usama and Abdul, in whichever order they chose for the AI project.

| Task | Owner | Simple version by | Full version by |
|---|---|---|---|
| 0 Setup and CI | A (Talha) | Mon 7 | - |
| 1 Containers | B | Mon 7: headers and first version | Tue 8: all tests |
| 2 Data types and files | A | Tue 8 | - |
| 3 Netlist and chip cost | A | Wed 9 | - |
| 4 Minimize (QM, Petrick) | B | Wed 9 | - |
| 5 Board and placement | B | Thu 10: first fit | Wed 16: MRV and forward checking |
| 6 Wire | C | Thu 10: straight wires | Wed 16: A* routing |
| 7 Verify | B | Fri 11 | - |
| 8 Cost, build, command, guide, SVG | A + C (guide), B (SVG) | Sat 12: `--gates sop` on all 10 | Thu 17 |
| 9 Gate search (A*, UCS, greedy) | A | - | Thu 17 |
| 10 Cartesian Genetic Programming | A | - | Fri 18 |
| 11 Wire improvement (HC, SA, tabu) | C | - | Fri 18 |
| 12 Whole-build search | A | - | Sat 19 |
| 13 Parity with Python | A | - | Sat 19 |
| 14 Benchmarks | B (containers), A (search) | - | Sun 20 |
| 15 Report, zip, viva | All (B leads) | - | Tue 22 |

**Milestone Sat 12 Dec:** `bbopt solve --gates sop` builds and verifies all 10 circuits. If it does not, the team decides that day whether to drop CGP from the C++ version or to work extra hours over 16 to 21 Dec. Don't let it slide.

C also builds the Virne solver over the same days (see `2026-12-06-cn-virne-solver.md`), so C's DSA tasks are the smallest: wire, improvement and guide.

## Review focus

These are the places where a straight translation from Python goes wrong.

1. **`full_mask(5)` overflows.** `(1u << 32) - 1` is undefined behaviour in C++, and on x86 it gives 0. Write it with a 64-bit shift, or special-case `n == 5`. Test in Task 2: `test_full_mask_five_inputs`.
2. **Python dicts keep insertion order, and Python's sort is stable.** The Python code relies on both to break ties, and so to decide which build wins. So our `HashMap` iterates in insertion order (Task 1), and our `sort` is a stable merge sort. With these two rules, the deterministic methods give the same answer in both languages. Tests: `test_hash_map_keeps_insertion_order`, `test_sort_is_stable`.
3. **Pointers into a `Vec` go stale when it grows.** Store indices, never pointers or references, into a container that can still grow. The A* search keeps its nodes in one `Vec` and links parents by index (Task 9).
4. **Our containers manage memory by hand.** Each one needs a correct copy constructor, assignment and destructor (the rule of three), plus a move constructor. The Ubuntu CI job builds the tests with `-fsanitize=address,undefined`, so leaks, double frees and out-of-range reads fail the build. Test in Task 1: `test_vec_copy_is_deep`.
5. **Windows line endings.** Files checked out on Windows can contain `\r\n`. The readers strip a trailing `\r` from every line. Test in Task 2: `test_crlf_file_loads`.
6. **Heap ties.** Python's `heapq` compares whole tuples. Our heap comparators compare the same fields in the same order, including the tie counter in A* and the strips in Kruskal's edge list. Strip halves are stored as the characters `'+'`, `'-'`, `'b'` and `'t'`, which sort in the same order as Python's strings `"+"`, `"-"`, `"bottom"` and `"top"`.

---

### Task 0: Setup and CI (A)

**Files:**
- Create: `dsa/CMakeLists.txt`, `dsa/tests/check.h`, `dsa/README.md` (stub), `.github/workflows/dsa.yml`, `scripts/check_shared_data.py`
- Copy: `ai/data/chips.txt` and `ai/data/circuits/*.txt` to `dsa/data/`

- [ ] **Step 1:** Write `dsa/CMakeLists.txt`.
  - It builds a static library `bbcore` from `src/*.cpp`, the command `bbopt` from `src/main.cpp`, and one test program per `tests/test_*.cpp`.
  - Each test is registered with `add_test`, with `WORKING_DIRECTORY` set to `dsa/` so that tests can open `data/circuits/...`.
  - It sets C++17 and turns warnings on (`-Wall -Wextra -Wpedantic` for g++, `/W4` for MSVC).
  - An option `BB_SANITIZE` adds `-fsanitize=address,undefined`.
- [ ] **Step 2:** Write `dsa/tests/check.h`, our own tiny test framework.
  - `TEST(name)` registers a function in a fixed-size global table (a plain array, not a container).
  - `CHECK(cond)` records a failure with the file and line.
  - `CHECK_EQ(a, b)` also prints both values.
  - `main` runs every test and returns 1 if any failed.
  - It is about 60 lines and uses no third-party framework.
- [ ] **Step 3:** Write `.github/workflows/dsa.yml`.
  - It runs on every push and pull request that touches `dsa/**`, `ai/data/**` or `scripts/**`.
  - The matrix is `ubuntu-latest` (g++, with `-DBB_SANITIZE=ON`) and `windows-latest` (MSVC).
  - The steps are `cmake -S dsa -B build`, `cmake --build build --config Release` and `ctest --test-dir build -C Release --output-on-failure`.
  - A third job runs `python scripts/check_shared_data.py`.
- [ ] **Step 4:** Write `scripts/check_shared_data.py`. It compares every file under `ai/data/` with the same path under `dsa/data/`, byte for byte, and exits 1 on any difference. It lives outside both folders, so neither submission depends on the other.
- [ ] **Step 5:** Add a placeholder `tests/test_smoke.cpp` with one passing check. Run the three commands from Step 3 locally. Expected: 1 test passed.
- [ ] **Step 6:** Commit with `chore(dsa): CMake, test framework, CI and shared data check`. After the first green run, add the two `dsa` checks to the branch protection rule for `main`.

### Task 1: Containers (B)

**Files:**
- Create: `dsa/ds/vec.h`, `hash.h`, `hash_map.h`, `hash_set.h`, `stack.h`, `queue.h`, `min_heap.h`, `sort.h`, `dsu.h`, `bitset.h`, `perm.h`
- Test: `dsa/tests/test_ds.cpp`

Every container is a header-only template, so that there is no linking trouble.

Fix the headers on Mon 7, even with a slow first version inside. Then A and C can write against them straight away. B swaps in the real implementations on Tue 8 without changing any signature.

**Interfaces (used by every later task):**

```cpp
// Growable array, doubles its capacity when full
template <typename T>
class Vec {
public:
    Vec();
    Vec(const Vec& other);
    Vec(Vec&& other) noexcept;
    Vec& operator=(Vec other);
    ~Vec();
    void push(const T& x);
    void pop();
    T& operator[](int i);
    const T& operator[](int i) const;
    T& back();
    int size() const;
    bool empty() const;
    void clear();
    void resize(int n, const T& fill = T());
    void remove_at(int i);
    bool contains(const T& x) const;
    T* begin();
    T* end();
    const T* begin() const;
    const T* end() const;
    bool operator==(const Vec& other) const;
    bool operator<(const Vec& other) const;
};

// Hash functions for int, uint32_t, std::string, Strip, Hole and Vec of those
template <typename K> struct Hash;

// Hash map with chaining that remembers insertion order like a Python dict
template <typename K, typename V, typename H = Hash<K>>
class HashMap {
public:
    V* find(const K& key);
    const V* find(const K& key) const;
    bool contains(const K& key) const;
    V& operator[](const K& key);
    bool erase(const K& key);
    int size() const;
    Vec<K> keys() const;
};

template <typename K, typename H = Hash<K>>
class HashSet {
public:
    bool insert(const K& key);
    bool contains(const K& key) const;
    bool erase(const K& key);
    int size() const;
    Vec<K> items() const;
};

// Stack on top of Vec, and a queue as a ring buffer
template <typename T> class Stack { public: void push(const T& x); T pop(); T& top(); bool empty() const; int size() const; };
template <typename T> class Queue { public: void push(const T& x); T pop(); T& front(); bool empty() const; int size() const; };

// Binary min heap ordered by Less, used by A*, UCS, greedy and Kruskal
template <typename T, typename Less>
class MinHeap { public: void push(const T& x); T pop(); const T& top() const; bool empty() const; int size() const; };

// Stable merge sort, less is any callable that compares two items
template <typename T, typename Less> void sort_vec(Vec<T>& items, Less less);

// Union find with path compression and union by size over ints 0 to n minus 1
class DSU { public: explicit DSU(int n); int find(int x); bool unite(int a, int b); };

// Fixed size bit set for hole and strip occupancy
class Bitset { public: explicit Bitset(int bits); void set(int i); void reset(int i); bool test(int i) const; int count() const; };

// Step to the next permutation in lexicographic order, the same order as itertools
bool next_permutation(Vec<int>& order);
```

**How `HashMap` keeps insertion order:**
- Entries live in one `Vec<Entry>` in the order they were added. Each `Entry` holds the key, the value, a `next` index for its chain and an `alive` flag.
- Each bucket holds the index of the first entry in its chain, or -1.
- `erase` marks the entry dead, and `keys()` skips dead entries.
- When live entries pass 0.75 of the bucket count, the bucket count doubles and the live entries are rebuilt, still in their old order.

This is how a Python dict works too, so it is easy to explain in the viva.

**Python's `frozenset` and `tuple` keys** become a `Vec` of `uint32_t` or `int`, sorted first when the Python key was a set. `Hash<Vec<T>>` combines the element hashes.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST(vec_copy_is_deep) {
    Vec<int> a;
    a.push(1);
    Vec<int> b = a;
    b[0] = 9;
    CHECK_EQ(a[0], 1);
}

TEST(hash_map_keeps_insertion_order) {
    HashMap<std::string, int> m;
    m["c"] = 1;
    m["a"] = 2;
    m["b"] = 3;
    m.erase("a");
    m["a"] = 4;
    Vec<std::string> k = m.keys();
    CHECK(k[0] == "c" && k[1] == "b" && k[2] == "a");
}

TEST(hash_map_survives_growth) {
    HashMap<int, int> m;
    for (int i = 0; i < 100000; i++) {
        m[i * 7] = i;
    }
    CHECK_EQ(m.size(), 100000);
    CHECK_EQ(*m.find(7 * 4242), 4242);
}

TEST(sort_is_stable) {
    // Pairs of key and original position, sorted by key only
    ...
}

TEST(min_heap_pops_in_order) { ... }
TEST(queue_wraps_around) { ... }
TEST(dsu_joins_sets) { ... }
TEST(next_permutation_matches_itertools_order) {
    // 0 1 2, 0 2 1, 1 0 2, 1 2 0, 2 0 1, 2 1 0
    ...
}
```

- [ ] **Step 2:** Run `ctest --test-dir build -R test_ds`. Expected: FAIL.
- [ ] **Step 3:** Implement. `MinHeap` uses an array with sift-up and sift-down. `sort` is a top-down merge sort with one scratch buffer.
- [ ] **Step 4:** Run again, including the sanitizer build. Expected: PASS with no sanitizer reports.
- [ ] **Step 5:** Commit with `feat(dsa): our own containers`.

### Task 2: Data types and files (A)

**Files:**
- Create: `dsa/src/truth.h/.cpp`, `model.h`, `spec_io.h/.cpp`, `catalog.h/.cpp`
- Test: `dsa/tests/test_truth.cpp`, `test_spec_io.cpp`, `test_catalog.cpp`

**Ports:** `truth.py`, `model.py`, `spec_io.py`, `catalog.py`.

**What changes from Python:**

```cpp
// Gate kinds in the same order as the Python KINDS tuple
enum Kind { AND, OR, NAND, NOR, XOR, NOT };
const int CONST0 = -1;
const int CONST1 = -2;
const int NO_INPUT = -3;

// A truth table for up to 5 inputs fits in 32 bits
uint32_t full_mask(int n);
uint32_t var_mask(int i, int n);
int popcount(uint32_t mask);

struct Spec {
    std::string name;
    Vec<std::string> inputs;
    Vec<std::string> outputs;
    // One mask per output, in output order
    Vec<uint32_t> on;
    Vec<uint32_t> dc;
    // Expression text per output, empty when the output was given as minterms
    Vec<std::string> exprs;
    int n() const;
};

struct Gate {
    Kind kind;
    int a;
    int b;
};

struct Circuit {
    int n_inputs;
    Vec<Gate> gates;
    // Signal id per output, in the same order as spec outputs
    Vec<int> outputs;
};

struct Slot { Vec<int> inputs; int output; };
struct ChipType { std::string part; Kind kind; Vec<Slot> slots; double price; double p_fail; };
struct WireParams { double price_per_wire; double price_per_hole; double p_fail; double repair_cost; };
struct Catalog {
    HashMap<std::string, ChipType> chips;
    WireParams wire;
    const ChipType& by_kind(Kind kind) const;
};

Spec load_spec(const std::string& path);
uint32_t parse_expr(const std::string& text, const Vec<std::string>& inputs);
Catalog load_catalog(const std::string& path);
```

- Python's dicts keyed by output name become `Vec`s indexed by output position. This is simpler and keeps the output order.
- The expression parser is the same recursive descent: `!` binds tightest, then `&`, then `^`, then `|`. The tokenizer is a hand-written loop instead of a regular expression.
- `CircuitParser` (used by `formula_circuit`) becomes a second class with the same four hooks, `constant`, `var`, `op_not` and `op`. One parser template is given a `MaskHooks` or a `CircuitHooks` object. That avoids virtual calls and keeps both readable.
- Errors throw `std::runtime_error` with the line number in the message. The command turns them into exit code 2.

- [ ] **Step 1: Write the failing tests.** Port `test_truth.py`, `test_spec_io.py` and `test_catalog.py`, then add:

```cpp
TEST(full_mask_five_inputs) {
    CHECK_EQ(full_mask(5), 0xFFFFFFFFu);
    CHECK_EQ(full_mask(3), 0xFFu);
}

TEST(crlf_file_loads) {
    // Write full_adder with Windows line endings to a temp file and load it
    ...
}
```

- [ ] **Step 2:** Run the tests. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run again. Expected: PASS.
- [ ] **Step 5:** Commit with `feat(dsa): data types, circuit and chip files`.

### Task 3: Netlist and chip cost (A)

**Files:** `dsa/src/netlist.h/.cpp`. Test: `dsa/tests/test_netlist.cpp`.
**Ports:** `netlist.py`. That covers `gate_value`, `signal_values`, `simulate`, `matches`, `Builder` (structural hashing in a `HashMap` keyed on kind and the two inputs), `prune`, `count_kinds`, `bill_from_counts`, `chip_bill` and `chip_cost`.

`chip_bill` returns `HashMap<std::string, int>` in insertion order. Callers that print it sort by part number first, as Python does.

- [ ] **Step 1:** Port `test_netlist.py` one test at a time. Expected: FAIL.
- [ ] **Step 2:** Implement, then run again. Expected: PASS.
- [ ] **Step 3:** Commit with `feat(dsa): netlist, simulation, chip bill`.

### Task 4: Minimize (B)

**Files:** `dsa/src/minimize.h/.cpp`. Test: `dsa/tests/test_minimize.cpp`.
**Ports:** `minimize.py`. That covers `prime_implicants`, `petrick`, `sop_terms`, `sop_circuit`, `formula_circuit` and `canonical_circuit`.

- An `Implicant` is a struct `{uint32_t value; uint32_t dashes;}` with `operator<`, so that the ordering matches Python's tuple sort.
- Petrick's product of sums is a `Vec` of sorted `Vec<int>` (sets of prime indices). Absorption is a subset check on sorted arrays.

- [ ] **Step 1:** Port `test_minimize.py` (not the Mantiq test, which stays in `ai/`). Expected: FAIL.
- [ ] **Step 2:** Implement, then run again. Expected: PASS.
- [ ] **Step 3:** Commit with `feat(dsa): Quine-McCluskey and Petrick`.

### Task 5: Board and placement (B)

**Files:** `dsa/src/board.h/.cpp`, `place.h/.cpp`. Test: `dsa/tests/test_place.cpp`.
**Ports:** `board.py`, `place.py`.

```cpp
// Row index into T+ T- a b c d e f g h i j B+ B-, the same order as ROWS_IN_ORDER
struct Hole { int row; int col; };
// A column half, half is t for top, b for bottom, or plus and minus for the rails
struct Strip { int col; char half; };

struct PlacedChip { std::string part; int col; };
struct SlotRef { int chip; int slot; };
struct Placement {
    Vec<PlacedChip> chips;
    // One slot per gate, indexed by gate
    Vec<SlotRef> slot_of;
    Vec<bool> morphed;
    // One strip per input then per output
    Vec<Strip> io_strip;
};
class BoardFullError : public std::runtime_error { ... };
Placement place(const Circuit& c, const Spec& spec, const Catalog& cat, bool morph = true,
                bool strip_aware = true, HashMap<std::string, double>* stats = nullptr);
```

- Net ids: a signal id when it is 0 or more, `CONST0` for GND and `CONST1` for VCC. That replaces Python's mix of ints and strings.
- `SlotSearch` keeps the same MRV, forward checking and value order. The domains are `Vec<SlotRef>`, and forward checking records what it removed on a `Stack` so it can undo on backtrack.
- `best_chip_order` tries every order with `next_permutation` from Task 1 (6 or fewer chips), in the same order as `itertools.permutations`.
- Simple version (Thu 10): first-fit slots in bill order. The full search replaces it on Wed 16 with the same signature.

- [ ] **Step 1:** Port `test_place.py`. Expected: FAIL.
- [ ] **Step 2:** Implement, then run again. Expected: PASS.
- [ ] **Step 3:** Commit with `feat(dsa): placement CSP`.

### Task 6: Wire (C)

**Files:** `dsa/src/wire.h/.cpp`. Test: `dsa/tests/test_wire.cpp`.
**Ports:** `wire.py`. That covers `nets`, `Board` (holes taken, as a `Bitset` over 14 rows × 64 columns), `connect_net` (Kruskal over a `MinHeap` of edges, with the 5-hole strip limit and junction strips), `connect_power`, `route_path` (A* over the holes, with the gap counting 2) and `wire`.

```cpp
struct Wire { Hole a; Hole b; Vec<Hole> path; std::string net; };
struct Wiring { Vec<Wire> wires; HashMap<Strip, int> used; HashMap<std::string, Hole> io_hole; };
Wiring wire(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, bool route = true);
```

- [ ] **Step 1:** Port `test_wire.py`. Expected: FAIL.
- [ ] **Step 2:** Implement `route=false` first (Thu 10), then A* routing (Wed 16). Run again. Expected: PASS.
- [ ] **Step 3:** Commit with `feat(dsa): MST wiring and A* routing`.

### Task 7: Verify (B)

**Files:** `dsa/src/verify.h/.cpp`. Test: `dsa/tests/test_verify.cpp`.
**Ports:** `verify.py`. It does union-find over strips (each strip is numbered `col * 4 + half index`, and rails are numbered first), then driver and short checks, power pins, holes used twice, strip capacity, Kahn's sort with our `Queue`, and bit-parallel simulation. Like Python, it reads only the placement and wiring, never the `Circuit`.

- [ ] **Step 1:** Port `test_verify.py`, including the missing-wire, short and don't-care tests. Expected: FAIL.
- [ ] **Step 2:** Implement, then run again. Expected: PASS.
- [ ] **Step 3:** Commit with `feat(dsa): physical verification`.

### Task 8: Cost, build, command, guide and SVG (A, C, B)

**Files:**
- `dsa/src/cost.h/.cpp` (A), `build.h/.cpp` (A), `main.cpp` (A), `guide.h/.cpp` (C), `svg.h/.cpp` (B)
- Test: `dsa/tests/test_cost.cpp`, `test_cli.cpp`, `test_outputs.cpp`

**Ports:** `cost.py`, `build.py`, `__main__.py`, `guide.py`, `svg.py`.

- The command is `bbopt solve <circuit.txt> --out <dir>`, with the same options as Python: `--mode`, `--no-morph`, `--no-strip-aware`, `--gates`, `--improve`, `--time`, `--seed` and `--catalog`. The default catalog is `data/chips.txt`, relative to the current folder, and the README says to run from `dsa/`.
- `guide.txt`, `board.svg` and `stats.txt` use the same layout as Python, line for line where possible, so the report can show them side by side.
- `Build::stats` is an insertion-ordered `HashMap<std::string, double>`, so `stats.txt` lists keys in the same order as Python.
- `test_cli.cpp` runs the built `bbopt` with `std::system` on the half adder and checks the exit code and the three files. CMake passes the program's path in as a define.

- [ ] **Step 1:** Port `test_cost.py`, `test_cli.py` and `test_outputs.py` (constant output, output equal to an input, SVG with one `<rect>` per chip). Expected: FAIL.
- [ ] **Step 2:** Implement `--gates sop`, `canonical` and `formula` end to end (Sat 12), then the rest as Tasks 9 to 12 land. Run again. Expected: PASS.
- [ ] **Step 3:** Commit with `feat(dsa): command, wiring guide and SVG`.

### Task 9: Gate search (A)

**Files:** `dsa/src/synth.h/.cpp`. Test: `dsa/tests/test_synth.cpp`.
**Ports:** `synth.py`, keeping the same A* heuristic (dangling gates, admissible), visited key (sorted masks plus kind counts), tie counter and `proven` rule.

- Nodes live in one `Vec<Node>`. Each node holds its parent index, the gate it added, g, h and the gate counts. A circuit is rebuilt by walking parent indices. That keeps memory small and follows review focus 3.
- The frontier is a `MinHeap` of `{priority, tie, node index}`. The visited set is a `HashMap<Vec<uint32_t>, double>` from key to best g.
- Time limits use `std::chrono::steady_clock`.

- [ ] **Step 1:** Port `test_synth.py`. Expected: FAIL.
- [ ] **Step 2:** Implement, then run again. Expected: PASS, and the full adder must still be proven at 2 chips.
- [ ] **Step 3:** Commit with `feat(dsa): A*, UCS and greedy gate search`.

### Task 10: Cartesian Genetic Programming (A)

**Files:** `dsa/src/cgp.h/.cpp`. Test: `dsa/tests/test_cgp.cpp`.
**Ports:** `cgp.py`: a (1 + 4) strategy, the "single" mutation, a genome of twice the seed size plus 4 nodes, and runs limited by time.

`std::mt19937` replaces `random.Random`, so a given seed gives a different run than in Python. The test therefore checks properties, not exact results:
- every child that decode returns is correct;
- the best cost never goes up;
- across seeds 0 to 4, at least one reaches the 2-chip full adder within 60 seconds.

The report gives the C++ success rate on its own.

- [ ] **Step 1:** Write the tests. Expected: FAIL.
- [ ] **Step 2:** Implement, then run again. Expected: PASS.
- [ ] **Step 3:** Commit with `feat(dsa): Cartesian Genetic Programming`.

### Task 11: Wire improvement (C)

**Files:** `dsa/src/improve.h/.cpp`. Test: `dsa/tests/test_improve.cpp`.
**Ports:** `improve.py`: HC, SA and tabu with the same move set (swap chips, move a gate, swap gates, move a switch or LED), the same constants (`SAMPLE` 30, `TENURE` 15, starting temperature 0.10 of the starting cost, cooling 0.995) and the same rule that an improvement is kept only if it is also cheaper when routed.

- [ ] **Step 1:** Port `test_improve.py`. Expected: FAIL.
- [ ] **Step 2:** Implement, then run again. Expected: PASS.
- [ ] **Step 3:** Commit with `feat(dsa): hill climbing, annealing and tabu wiring`.

### Task 12: Whole-build search (A)

**Files:** `dsa/src/optimize.h/.cpp`. Test: `dsa/tests/test_optimize.cpp`.
**Ports:** `optimize.py`:
- candidates are SOP, the formula as written, A* (40% of the time) and CGP (30%, or most of what is left when nothing fits);
- duplicates are removed with `circuit_key`;
- candidates are sorted by chip cost, then gate count, with the stable sort;
- branch and bound skips any candidate whose chips alone cost more than the best build.

- [ ] **Step 1:** Port `test_optimize.py`. Expected: FAIL.
- [ ] **Step 2:** Implement, then run the whole suite. Expected: all pass in under 5 minutes.
- [ ] **Step 3:** Commit with `feat(dsa): whole-build search`.

### Task 13: Parity with Python (A)

**Files:**
- Create: `scripts/export_expected.py`, `dsa/tests/expected.txt` (generated, then committed), `dsa/tests/test_parity.cpp`

The design (5.7) says that where both versions prove a result is cheapest, the costs must match.

- [ ] **Step 1:** Write `scripts/export_expected.py`. It imports `bbopt` from an installed `ai/` and writes one line per circuit and method:

```
# circuit method chips chip_cost total_cost proven
full_adder astar 2 200.00 - true
full_adder sop 6 600.00 751.70 false
parity_even_4 sop 8 800.00 - false
```

  The methods are `canonical`, `sop`, `formula` and `astar`, all deterministic. `total_cost` is filled in only for the three methods that do not search, and is `-` when the build does not fit on one board.
- [ ] **Step 2:** `test_parity.cpp` reads `expected.txt` and checks two things:
  - **Hard:** every bill and chip cost matches, and every A* result Python proved is also proven in C++ at the same chip cost.
  - **Soft:** for `canonical`, `sop` and `formula`, the full cost (wires included) matches to 0.01, or the test prints both values. Routing ties can legitimately differ, so this only warns, and the report lists every case.
- [ ] **Step 3:** Run it. Treat every hard mismatch as a bug, find which side is wrong, and fix it there. A fix on the Python side needs its own `fix(ai)` pull request, and only after the AI submission.
- [ ] **Step 4:** Commit with `test(dsa): parity with the Python optimizer`. Re-run the export whenever `chips.txt` changes. CI already fails if the two data folders differ.

### Task 14: Benchmarks (B and A)

**Files:** `dsa/bench/bench_ds.cpp` (B), `dsa/bench/bench_search.cpp` (A). Output, not committed: `dsa/results/*.csv`, `*.md`.

These are the comparisons the DSA proposal promised: **A* against uniform-cost and greedy search, plus data structure timings.**

| Benchmark | What it measures |
|---|---|
| Search | A*, UCS and greedy on all 10 circuits: nodes expanded, nodes generated, largest frontier, seconds, chips, proven |
| Python vs C++ | Seconds for A* and for the whole `best` search on the same circuits. Python times come from `ai/results/final/results.csv` and are copied into the report, not read by the code |
| HashMap | ns per insert and per lookup for n = 10³ to 10⁶. Average O(1) shows as a flat line |
| MinHeap vs sorted Vec | A frontier of n items: push and pop all of them. Shows O(log n) against O(n) per insert |
| DSU | Union-find with and without path compression and union by size, on random unions over 10⁵ items |
| Visited set | A* on the full adder with the `HashMap` visited set against a linear-scan `Vec`. This is the data structure choice that makes A* practical |

- [ ] **Step 1:** Each program writes one CSV and one Markdown table. Use 5 repetitions, report the median, and print the machine and compiler at the top.
- [ ] **Step 2:** Charts *(call)*: the simplest route is to paste the CSVs into a spreadsheet for the report. A small `bench/chart.cpp` that writes SVG line charts, reusing `svg.cpp`, is optional.
- [ ] **Step 3:** Run with a `Release` build on Sun 20. Commit the scripts, and commit the final CSVs to `dsa/results/final/` (added explicitly).

### Task 15: Report, zip and viva (all, B leads)

- [ ] **Step 1:** The report covers:
  - the problem;
  - each data structure we wrote and why (the instructor's concern was that a library might already do this, so lead with our own containers and the full physical build);
  - each algorithm and its complexity;
  - the Task 14 results;
  - parity with the Python version;
  - limits (results that are best found rather than proven, and the assumed failure probabilities).
- [ ] **Step 2:** Write the `dsa/README.md` build steps for Windows (MSYS2 g++ or Visual Studio) and Linux.
- [ ] **Step 3:** Write `scripts/make_zip.py <folder>`, shared with the CN plan. It zips one folder, leaving out build output, virtual environments and results that are not final.
- [ ] **Step 4:** Unzip `dsa.zip` on a teammate's laptop and run CMake, the tests and `bbopt solve data/circuits/full_adder.txt --out out/fa` from a clean folder.
- [ ] **Step 5:** Each person gives the others a 20-minute walkthrough of their C++ files before Mon 21. In the viva, anyone may be asked about any container.

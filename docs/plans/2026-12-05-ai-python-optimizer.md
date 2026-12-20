# Python Breadboard Optimizer (AI project) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A standalone Python program that takes a Boolean function and returns the cheapest verified breadboard build it can find, plus the evaluation, report and slides due **15 Dec 2026**.

**Architecture:** A pipeline of five stages (minimize, choose gates, place, wire, verify), wrapped in a whole-build search that compares several candidate circuits by full cost. Every signal is an integer bitmask holding its whole truth table. Each stage lives in its own module and talks to the others only through the data types defined in Task 1.

**Tech Stack:** Python 3.12+ (standard library only for the optimizer), pytest, matplotlib (experiments only).

**Spec:** `docs/design/2026-11-16-design.md`

**Later plans:** the C++ port (DSA) is in `docs/plans/2026-12-06-dsa-cpp-port.md`. The Virne solver (CN) is in `docs/plans/2026-12-06-cn-virne-solver.md`.

## Global Constraints

- Everything lives in `ai/` and imports nothing from outside it.
- The optimizer uses the Python standard library only. matplotlib is allowed in `ai/experiments/` only.
- Chips: 7400 (NAND), 7402 (NOR), 7404 (NOT), 7408 (AND), 7432 (OR), 7486 (XOR). All are 14-pin, with VCC on pin 14 and GND on pin 7.
- Circuits have at most 5 inputs and 4 outputs, and use one 830-point breadboard: 63 columns, rows a–e (top half) and f–j (bottom half), plus power rails.
- A strip is one column half: 5 holes, all connected.
- Unused gate inputs are tied to GND.
- Failure probabilities are our own assumptions, and every output that uses them must say so.
- Mantiq is used only in tests, never by the optimizer.
- AI code freeze: **Sun 13 Dec, evening**. Submission: **Tue 15 Dec**, including report and presentation.

## Owners and dates

| Task | Owner | Simple version by | Full version by |
|---|---|---|---|
| 0 Setup | A (Talha) | Sat 5 | — |
| 1 Data types and files | A | Sun 6 | — |
| 2 Logic netlist and chip cost | A | Sun 6 | — |
| 3 Minimize (QM, Petrick) | B | Wed 9 | Wed 9 |
| 4 Place (CSP) | B | Wed 9: first-fit | Sat 12: MRV + forward checking |
| 5 Wire (MST, A* routing) | C | Wed 9: straight wires | Sat 12: A* routing |
| 6 Verify | B | Wed 9 | Wed 9 |
| 7 Cost model | A | Wed 9 | Wed 9 |
| 8 Pipeline, command, outputs | A + C | Wed 9 | Sat 12 |
| 9 Gate search (A*, UCS, greedy) | A | — | Sat 12 |
| 10 Cartesian Genetic Programming | A | — | Sat 12 |
| 11 Wire improvement (HC, SA, tabu) | C | — | Sat 12 |
| 12 Whole-build search | A | — | Sat 12 |
| 13 Experiments and charts | A | — | Sun 13 |
| 14 Physical builds | B | — | Mon 14 |
| 15 Report and slides | All (A leads) | — | Mon 14 |

B and C are Usama and Abdul, in whichever order they choose.

## Review Focus

1. **Don't-care rows:** a function given with don't-cares must verify on every row except those. Test in Task 6: `test_verify_ignores_dont_cares`.
2. **A constant output** (always 0 or always 1) must still be built and verified, by wiring it straight to the GND or VCC rail. Test in Task 8: `test_constant_output`.
3. **An output equal to an input** (such as `Y = A`) needs no gate, only a wire. Test in Task 8: `test_output_is_input`.
4. **Strip overflow:** a signal with many sinks can need more than the 4 free holes in a strip. Wiring must chain through another strip, never put 6 things in one strip. Test in Task 5: `test_no_strip_over_capacity`.
5. **Too many chips:** a circuit can need more chips than fit on one board (63 columns, 7 per chip plus a 1-column gap, and room for switches and LEDs). It must fail with a clear message, not crash. Test in Task 4: `test_board_full_reports_error`.

---

### Task 0: Repository setup

**Files:**
- Create: `ai/pyproject.toml`, `ai/bbopt/__init__.py`, `ai/tests/__init__.py`, `.gitignore`, `.github/workflows/ai.yml`

- [ ] **Step 1:** Create `ai/pyproject.toml` declaring package `bbopt`, `requires-python = ">=3.12"`, optional dependency group `dev = ["pytest", "matplotlib"]`.
- [ ] **Step 2:** `.gitignore` ignores `__pycache__/`, `.pytest_cache/`, `ai/out/`, `ai/results/`, `build/`.
- [ ] **Step 3:** `.github/workflows/ai.yml` runs `pip install -e ai[dev]` then `pytest ai/tests -q` on `ubuntu-latest` and `windows-latest`, with Python 3.12 and 3.14, on every push and pull request.
- [ ] **Step 4:** Run `pip install -e ai[dev]` and `pytest ai/tests -q`. Expected: "no tests ran", exit code 5 (still counts as setup working).
- [ ] **Step 5:** Commit together with the design doc and this plan, and push to `origin main`. Turn on branch protection for `main`: pull request required, CI must pass.

```bash
git add .gitignore .github ai docs
git commit -m "chore: set up AI package, CI, design and plan"
```

### Task 1: Data types and file formats

**Files:**
- Create: `ai/bbopt/model.py`, `ai/bbopt/truth.py`, `ai/bbopt/spec_io.py`, `ai/bbopt/catalog.py`
- Create: `ai/data/chips.txt`, `ai/data/circuits/*.txt` (10 files)
- Test: `ai/tests/test_truth.py`, `ai/tests/test_spec_io.py`, `ai/tests/test_catalog.py`

**Interfaces (Produces; used by every later task):**

```python
# truth.py: row r gives input i the value (r >> (n-1-i)) & 1, so input 0 is the most significant bit
def full_mask(n: int) -> int                      # (1 << 2**n) - 1
def var_mask(i: int, n: int) -> int               # rows where input i is 1
def mask_from_rows(rows: Iterable[int]) -> int

# model.py
GateKind = Literal["AND", "OR", "NAND", "NOR", "XOR", "NOT"]

@dataclass(frozen=True)
class Spec:
    name: str
    inputs: tuple[str, ...]
    outputs: tuple[str, ...]
    on: dict[str, int]          # rows where the output is 1
    dc: dict[str, int]          # don't-care rows (0 if none)
    @property
    def n(self) -> int: ...

@dataclass(frozen=True)
class Gate:
    kind: GateKind
    a: int                      # signal id
    b: int | None               # None only for NOT

@dataclass
class Circuit:
    n_inputs: int
    gates: list[Gate]           # gate i drives signal n_inputs + i; inputs only use lower ids
    outputs: dict[str, int]     # output name -> signal id; CONST0 = -1, CONST1 = -2

@dataclass(frozen=True)
class Slot:
    inputs: tuple[int, ...]     # pin numbers
    output: int                 # pin number

@dataclass(frozen=True)
class ChipType:
    part: str                   # "7400"
    kind: GateKind
    slots: tuple[Slot, ...]
    price: float                # PKR
    p_fail: float

@dataclass(frozen=True)
class WireParams:
    price_per_wire: float
    price_per_hole: float       # per hole of length
    p_fail: float
    repair_cost: float

@dataclass(frozen=True)
class Catalog:
    chips: dict[str, ChipType]  # by part
    wire: WireParams
    def by_kind(self, kind: GateKind) -> ChipType: ...

# spec_io.py
def load_spec(path: str | Path) -> Spec
def parse_expr(text: str, inputs: tuple[str, ...]) -> int   # operators: ! (not), & (and), ^ (xor), | (or), parentheses; precedence in that order
# catalog.py
def load_catalog(path: str | Path) -> Catalog
```

**Circuit file format** (one item per line, `#` starts a comment):
```
name full_adder
inputs A B Cin
outputs S Cout
minterms S 1 2 4 7          # either minterms...
expr Cout = A&B | Cin&(A^B) # ...or an expression, per output
dontcares S                 # optional; rows listed after the name
```

**Chip file format:**
```
chip 7400 NAND <price> <p_fail>
slots 7400 1,2>3 4,5>6 9,10>8 12,13>11
chip 7402 NOR <price> <p_fail>
slots 7402 2,3>1 5,6>4 8,9>10 11,12>13
chip 7404 NOT <price> <p_fail>
slots 7404 1>2 3>4 5>6 9>8 11>10 13>12
chip 7408 AND ...   slots 7408 same pins as 7400
chip 7432 OR ...    slots 7432 same pins as 7400
chip 7486 XOR ...   slots 7486 same pins as 7400
wire <price_per_wire> <price_per_hole> <p_fail> <repair_cost>
```
Prices come from the shop receipt when the chips are bought on 5–6 Dec. Failure probabilities and repair cost are assumptions, labelled as such in a comment at the top of the file.

**The 10 circuits:** `half_adder`, `full_adder`, `half_subtractor`, `comparator_2bit` (outputs GT, EQ, LT), `decoder_2to4`, `mux_2to1` (inputs S A B, output Y = A when S = 0), `majority_3`, `parity_even_4` (output P = 1 when the number of 1s is odd, so that the total count is even), `dice` (3 inputs, 7 outputs) and `gray_to_binary` (4 inputs, 3 outputs), both written as full sums of products.

- [ ] **Step 1: Write the failing tests**

```python
def test_var_masks_three_inputs():
    assert var_mask(0, 3) == 0xF0 and var_mask(1, 3) == 0xCC and var_mask(2, 3) == 0xAA

def test_load_full_adder():
    s = load_spec("ai/data/circuits/full_adder.txt")
    assert s.inputs == ("A", "B", "Cin") and s.n == 3
    assert s.on["S"] == 0x96 and s.on["Cout"] == 0xE8

def test_expr_matches_minterms():
    assert parse_expr("A ^ B ^ Cin", ("A", "B", "Cin")) == 0x96
    assert parse_expr("!(A & B)", ("A", "B")) == 0b0111

def test_catalog_pinouts():
    c = load_catalog("ai/data/chips.txt")
    assert c.chips["7402"].slots[0] == Slot((2, 3), 1)
    assert len(c.chips["7404"].slots) == 6
    assert c.by_kind("XOR").part == "7486"

def test_all_ten_circuits_load():
    assert len(list(Path("ai/data/circuits").glob("*.txt"))) == 10
    for p in Path("ai/data/circuits").glob("*.txt"):
        s = load_spec(p)
        assert 1 <= s.n <= 5 and 1 <= len(s.outputs) <= 4
```

- [ ] **Step 2:** Run `pytest ai/tests/test_truth.py ai/tests/test_spec_io.py ai/tests/test_catalog.py -v`. Expected: fails on import.
- [ ] **Step 3:** Implement the interfaces above. Write `parse_expr` as a recursive-descent parser over the precedence `!` > `&` > `^` > `|`. Bad input raises `ValueError` naming the line.
- [ ] **Step 4:** Run the same command. Expected: all pass.
- [ ] **Step 5:** Commit: `feat(ai): data types, circuit and chip files`.

### Task 2: Logic netlist and chip cost

**Files:**
- Create: `ai/bbopt/netlist.py`
- Test: `ai/tests/test_netlist.py`

**Interfaces:**
- Consumes: `Circuit`, `Gate`, `Spec`, `Catalog` (Task 1).
- Produces:
  - `simulate(c: Circuit, n: int) -> dict[str, int]`: output masks.
  - `matches(c: Circuit, spec: Spec) -> bool`: equal on every row except don't-cares.
  - `class Builder`: builds circuits with structural hashing. `Builder(n).gate(kind, a, b=None) -> int` returns the existing signal if the same `(kind, a, b)` already exists, with inputs ordered for symmetric kinds. `.circuit(outputs) -> Circuit`.
  - `chip_bill(gates: list[Gate], cat: Catalog, morph: bool = True) -> dict[str, int]`: part -> count, the cheapest set of chips for these gates.
  - `chip_cost(gates, cat, morph=True) -> float`

**Rule for `chip_bill`:** for each kind other than NOT, buy ceil(count / 4) chips. With `morph=True`, NOT gates first fill spare slots on NAND, NOR or XOR chips (NAND or NOR with tied inputs, XOR with one input on VCC). Any NOT gates left over go on whichever is cheaper: ceil(r / 6) × 7404 or ceil(r / 4) × 7400. With `morph=False`, NOT gates always use 7404s.

- [ ] **Step 1: Write the failing tests**

```python
def test_structural_hashing_shares_gates():
    b = Builder(2); x = b.gate("AND", 0, 1); y = b.gate("AND", 1, 0)
    assert x == y and len(b.circuit({"Y": x}).gates) == 1

def test_simulate_half_adder():
    b = Builder(2); c = b.circuit({"S": b.gate("XOR", 0, 1), "C": b.gate("AND", 0, 1)})
    assert simulate(c, 2) == {"S": 0b0110, "C": 0b1000}

def test_chip_bill_morph_fills_spare_nand():
    gates = [Gate("NAND", 0, 1)] * 3 + [Gate("NOT", 0, None)]
    assert chip_bill(gates, CAT, morph=True) == {"7400": 1}
    assert chip_bill(gates, CAT, morph=False) == {"7400": 1, "7404": 1}
```

- [ ] **Step 2:** Run `pytest ai/tests/test_netlist.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement. `simulate` evaluates gates in list order using bit operations masked by `full_mask(n)`.
- [ ] **Step 4:** Run again. Expected: PASS.
- [ ] **Step 5:** Commit: `feat(ai): netlist, simulation, chip bill`.

### Task 3: Minimize (Quine–McCluskey, Petrick)

**Files:**
- Create: `ai/bbopt/minimize.py`
- Test: `ai/tests/test_minimize.py`

**Interfaces:**
- Consumes: `Spec`, `Builder` (Tasks 1–2).
- Produces:
  - `Implicant = tuple[int, int]`: `(value, dash_mask)`, where dash bits are "don't care" positions and are always 0 in `value`.
  - `prime_implicants(n: int, on: int, dc: int) -> list[Implicant]`
  - `petrick(n: int, on: int, primes: list[Implicant]) -> list[Implicant]`: fewest terms, then fewest literals; ties broken by sorted order so the result is deterministic.
  - `sop_circuit(spec: Spec) -> Circuit`: minimized AND-OR-NOT circuit from 2-input gates, shared through `Builder`.
  - `canonical_circuit(spec: Spec) -> Circuit`: unminimized AND-OR-NOT from minterms. This is the baseline the AI proposal promises.

- [ ] **Step 1: Write the failing tests**

```python
def test_majority_primes():
    assert sorted(prime_implicants(3, 0xE8, 0)) == sorted([(0b011, 0b100), (0b101, 0b010), (0b110, 0b001)])

def test_petrick_cyclic_needs_three_terms():
    on = mask_from_rows([0, 1, 2, 5, 6, 7])
    assert len(petrick(3, on, prime_implicants(3, on, 0))) == 3

def test_sop_and_canonical_are_correct():
    for p in Path("ai/data/circuits").glob("*.txt"):
        s = load_spec(p)
        assert matches(sop_circuit(s), s) and matches(canonical_circuit(s), s)

def test_dont_cares_shrink_cover():   # f = m(1,3) + d(5,7): one term, C
    assert petrick(3, 0b1010, prime_implicants(3, 0b1010, 0b10100000)) == [(0b001, 0b110)]

@pytest.mark.skipif("MANTIQ_URL" not in os.environ, reason="needs network")
def test_matches_mantiq_term_count(): ...   # Usama: for each circuit, our term and literal counts <= Mantiq's
```

- [ ] **Step 2:** Run `pytest ai/tests/test_minimize.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement. Group implicants by number of 1s in a dict, and combine neighbouring groups that differ in one bit. Petrick's method multiplies out the cover clauses as sets of frozensets, removing any product that contains another.
- [ ] **Step 4:** Run again. Expected: PASS (Mantiq test skipped offline).
- [ ] **Step 5:** Commit: `feat(ai): Quine-McCluskey and Petrick`.

### Task 4: Place (backtracking with MRV and forward checking)

**Files:**
- Create: `ai/bbopt/board.py`, `ai/bbopt/place.py`
- Test: `ai/tests/test_place.py`

**Interfaces:**
- Consumes: `Circuit`, `Catalog`, `chip_bill` (Tasks 1–2).
- Produces:

```python
# board.py
Hole = tuple[str, int]                # (row "a".."j", column 1..63)
Strip = tuple[int, str]               # (column, "top" | "bottom")
COLUMNS = 63
def pin_hole(chip_col: int, pin: int) -> Hole
    # pins 1-7 in row f at columns chip_col..chip_col+6; pins 8-14 in row e at columns chip_col+6..chip_col
def strip_of(h: Hole) -> Strip
def hole_distance(a: Hole, b: Hole) -> int   # Manhattan distance; crossing the centre gap counts 2

# place.py
@dataclass
class PlacedChip:
    part: str
    col: int                          # column of pin 1
@dataclass
class Placement:
    chips: list[PlacedChip]
    slot_of: dict[int, tuple[int, int]]   # gate index -> (chip index, slot index)
    morphed: set[int]                 # NOT gates on a NAND, NOR or XOR slot
    io_strip: dict[str, Strip]        # every input and output name -> where its switch or LED plugs in
class BoardFullError(Exception): ...
def place(c: Circuit, spec: Spec, cat: Catalog, morph: bool = True,
          strip_aware: bool = True, stats: dict | None = None) -> Placement
```

**What "strip-aware" means.** Two chips can never share a strip, because each chip covers its own 7 columns. So the proposal's "pins of one signal share a strip" can only happen between a chip pin and a switch or LED. With `strip_aware=True`, an input switch or output LED plugs into a free hole in the strip of a pin on its signal, so that connection needs no wire. Chip order and slot choice are also picked to keep each signal's pins close. With `strip_aware=False`, switches sit in columns 1..n and LEDs in the last columns, chips go left to right in bill order, and every connection is a wire. *(Plan author's call: the proposal's claim needs this reading to be physically possible.)*

**Placement layout:** with `strip_aware=False`, switches take columns 1..n, then chips start one column later, with one empty column between neighbouring chips, and LEDs take the last columns. With `strip_aware=True`, chips still sit one empty column apart; only the order changes.

**Search:** variables are gates; a value is a `(chip index, slot index)` from the bill whose kind matches the gate (or a morphable slot for a NOT). MRV picks the gate with the fewest values left. Forward checking removes a chosen slot from every other gate's domain, and backtracks when a domain becomes empty. Value order: when `strip_aware=True`, prefer the slot on the chip that already holds the most gates sharing a signal with this one. Then try chip orders: with at most 8 chips, try every order if there are 6 or fewer; otherwise use a greedy order that puts chips sharing the most signals next to each other. Keep the order with the smallest total of `hole_distance` between pins on the same signal. Record `stats["backtracks"]` and `stats["nodes"]`.

**Simple version by Wed 9:** first-fit slots, bill order, `strip_aware` ignored. The full search replaces it by Sat 12, with the same signature.

- [ ] **Step 1: Write the failing tests**

```python
def test_every_gate_gets_its_own_slot():
    s = load_spec(".../full_adder.txt"); c = sop_circuit(s); p = place(c, s, CAT)
    assert len(p.slot_of) == len(c.gates) and len(set(p.slot_of.values())) == len(c.gates)

def test_morph_saves_a_chip():   # 3 NAND + 1 NOT
    c = Circuit(2, [Gate("NAND",0,1), Gate("NAND",0,2), Gate("NAND",1,3), Gate("NOT",4,None)], {"Y": 5})
    assert len(place(c, SPEC2, CAT, morph=True).chips) == 1
    assert len(place(c, SPEC2, CAT, morph=False).chips) == 2

def test_chips_do_not_overlap():
    p = place(sop_circuit(load_spec(".../comparator_2bit.txt")), ..., CAT)
    cols = sorted(ch.col for ch in p.chips)
    assert all(b - a >= 8 for a, b in zip(cols, cols[1:]))

def test_board_full_reports_error():
    c = Circuit(2, [Gate("AND",0,1)] * 40, {"Y": 2})
    with pytest.raises(BoardFullError, match="chips"):
        place(c, SPEC2, CAT)
```

- [ ] **Step 2:** Run `pytest ai/tests/test_place.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement as described.
- [ ] **Step 4:** Run again. Expected: PASS.
- [ ] **Step 5:** Commit: `feat(ai): placement CSP`.

### Task 5: Wire (Kruskal's MST, A* grid routing)

**Files:**
- Create: `ai/bbopt/wire.py`, `ai/bbopt/dsu.py`
- Test: `ai/tests/test_wire.py`

**Interfaces:**
- Consumes: `Placement`, board helpers (Task 4), `Circuit`, `Catalog`.
- Produces:

```python
# dsu.py
class DSU:
    def __init__(self) -> None
    def find(self, x) -> object           # with path compression
    def union(self, a, b) -> bool         # union by size; True if two sets merged

# wire.py
@dataclass
class Wire:
    a: Hole
    b: Hole
    path: list[Hole]                      # includes both ends; length = len(path) - 1
    net: str                              # signal name, "VCC" or "GND"
@dataclass
class Wiring:
    wires: list[Wire]
    used: dict[Strip, int]                # holes used per strip (pins + wire ends + switch/LED leads), all <= 5
def nets(c: Circuit, spec: Spec, p: Placement, cat: Catalog) -> dict[str, list[Strip]]
    # one entry per signal, plus "VCC" and "GND"; includes tied unused inputs and morphed-NOT ties
def wire(c, spec, p, cat, route: bool = True) -> Wiring
```

**Rules:**
- Power: each chip's pin 14 is wired to the nearest + rail and pin 7 to the nearest − rail. Rails are treated as one strip each, with unlimited holes.
- Each net is connected with Kruskal's MST over its strips, with edge weight = `hole_distance` between their nearest free holes.
- Wire ends take free holes. If an MST edge would take a strip past 5 used holes, connect to another strip of the same net instead. If none has room, add a free strip in an empty column as a junction.
- With `route=True`, each wire's path is found by A* over free holes (4-neighbour moves, `hole_distance` as the heuristic). Holes taken by pins or other wire ends are obstacles, except the wire's own two ends. Wires may cross. With `route=False`, the path is just its two ends, with length `hole_distance`.

**Simple version by Wed 9:** `route=False` only.

- [ ] **Step 1: Write the failing tests**

```python
def test_every_net_is_connected():
    s, c, p = setup("full_adder"); w = wire(c, s, p, CAT)
    for name, strips in nets(c, s, p, CAT).items():
        d = DSU(); [d.union(strip_of(x.a), strip_of(x.b)) for x in w.wires if x.net == name]
        assert len({d.find(t) for t in strips}) == 1

def test_no_strip_over_capacity():
    s, c, p = setup("decoder_2to4"); w = wire(c, s, p, CAT)
    assert max(w.used.values()) <= 5

def test_routed_path_avoids_pins():
    s, c, p = setup("half_adder"); w = wire(c, s, p, CAT, route=True)
    pins = {pin_hole(ch.col, k) for ch in p.chips for k in range(1, 15)}
    assert all(h not in pins for x in w.wires for h in x.path[1:-1])
```

- [ ] **Step 2:** Run `pytest ai/tests/test_wire.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement. Use `heapq` for both Kruskal's edge order and A*.
- [ ] **Step 4:** Run again. Expected: PASS.
- [ ] **Step 5:** Commit: `feat(ai): MST wiring and A* routing`.

### Task 6: Verify the physical build

**Files:**
- Create: `ai/bbopt/verify.py`
- Test: `ai/tests/test_verify.py`

**Interfaces:**
- Consumes: `Spec`, `Placement`, `Wiring`, `Catalog`, `DSU`.
- Produces: `verify(spec, p, w, cat) -> tuple[bool, list[str]]`: ok, and a list of problems in plain words.

**Method:** it must not look at the `Circuit`, only at the physical build.
1. Union every strip with the strips its wires reach.
2. Each connected group is a net. Its drivers are gate output pins, input switches and rails.
3. A net with two or more drivers is a short. A gate input on a net with no driver is a floating input. Every chip needs pin 14 on VCC and pin 7 on GND.
4. Order the gates by Kahn's topological sort over nets. A cycle is a problem.
5. Simulate every row with bitmasks, then compare each LED's net with `spec.on`, ignoring `spec.dc`.

- [ ] **Step 1: Write the failing tests**

```python
def test_every_circuit_verifies():
    for name in TEN: s, c, p = setup(name); assert verify(s, p, wire(c, s, p, CAT), CAT)[0]

def test_missing_wire_is_caught():
    s, c, p = setup("full_adder"); w = wire(c, s, p, CAT)
    first_signal_wire = next(x for x in w.wires if x.net not in ("VCC", "GND"))
    w.wires.remove(first_signal_wire)
    assert verify(s, p, w, CAT)[0] is False

def test_short_is_caught():
    # add a wire joining two different gate outputs; the problems list names "short"
    ...

def test_verify_ignores_dont_cares():
    # circuit with dont-cares whose built output differs from on-set only on dc rows -> ok
    ...
```

- [ ] **Step 2:** Run `pytest ai/tests/test_verify.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement as above. Use a deque for Kahn's sort.
- [ ] **Step 4:** Run again. Expected: PASS.
- [ ] **Step 5:** Commit: `feat(ai): physical verification`.

### Task 7: Cost model

**Files:**
- Create: `ai/bbopt/cost.py`
- Test: `ai/tests/test_cost.py`

**Interfaces:**
- Produces:

```python
@dataclass
class CostBreakdown:
    chips: float
    wires: float              # price_per_wire * count + price_per_hole * total length
    risk: float               # 0 in price mode
    @property
    def total(self) -> float: ...
def cost(p: Placement, w: Wiring, cat: Catalog, mode: Literal["price", "expected"] = "price") -> CostBreakdown
```

In expected mode, `risk` = Σ chip `p_fail` × `repair_cost` + number of wires × wire `p_fail` × `repair_cost`.

- [ ] **Step 1:** Tests: `test_price_mode_has_no_risk` (risk == 0, chips equals the sum of placed chip prices) and `test_expected_mode_adds_risk` (expected total > price total for the full adder).
- [ ] **Step 2:** Run `pytest ai/tests/test_cost.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run again. Expected: PASS.
- [ ] **Step 5:** Commit: `feat(ai): cost model`.

### Task 8: Pipeline, command and outputs

**Files:**
- Create: `ai/bbopt/build.py`, `ai/bbopt/__main__.py`, `ai/bbopt/guide.py` (C), `ai/bbopt/svg.py` (C)
- Test: `ai/tests/test_cli.py`, `ai/tests/test_outputs.py`

**Interfaces:**
- Consumes: Tasks 1–7.
- Produces:

```python
@dataclass
class Build:
    spec: Spec
    circuit: Circuit
    placement: Placement
    wiring: Wiring
    cost: CostBreakdown
    verified: bool
    problems: list[str]
    proven_cheapest: bool
    stats: dict[str, float]
def build_circuit(c: Circuit, spec, cat, *, morph=True, strip_aware=True, route=True,
                  improve: str = "none", mode="price", seed=0) -> Build   # improve: "none" | "hc" | "sa" | "tabu"
def write_guide(b: Build, path: Path) -> None   # numbered steps: place chips, power, each wire hole to hole, switches, LEDs
def write_svg(b: Build, path: Path) -> None     # top view: holes, rails, chips with notch and part number, wires coloured by net
def write_stats(b: Build, path: Path) -> None   # key=value lines, includes "verified", "proven_cheapest" and the failure-probability note
```

**Command:** `python -m bbopt solve <circuit.txt> --out <dir> [--mode price|expected] [--no-morph] [--no-strip-aware] [--gates sop|canonical|astar|ucs|greedy|cgp|best] [--improve none|hc|sa|tabu] [--time SECONDS] [--seed N]`. It writes `guide.txt`, `board.svg` and `stats.txt` to `<dir>`. The default `--gates best` runs the whole-build search (Task 12). Until Task 12 exists it means `sop`. Exit code 0 if verified, 1 if not, 2 for bad input.

**Simple version by Wed 9:** `--gates sop` end to end on all 10 circuits, verified.

- [ ] **Step 1: Write the failing tests**

```python
def test_cli_half_adder(tmp_path):
    r = subprocess.run([sys.executable, "-m", "bbopt", "solve", "ai/data/circuits/half_adder.txt", "--out", tmp_path, "--gates", "sop"])
    assert r.returncode == 0
    assert {"guide.txt", "board.svg", "stats.txt"} <= {f.name for f in tmp_path.iterdir()}
    assert "verified=true" in (tmp_path / "stats.txt").read_text()

def test_constant_output(tmp_path): ...   # spec with output Z never 1 -> verified, wired to GND rail
def test_output_is_input(tmp_path): ...   # Y = A -> zero chips, one wire or a switch-strip LED, verified
def test_svg_is_well_formed(tmp_path): ... # xml.etree parses it and finds one <rect> per chip
```

- [ ] **Step 2:** Run `pytest ai/tests/test_cli.py ai/tests/test_outputs.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement `build_circuit` as minimize/choose → `place` → `wire` → optional improve (Task 11) → `verify` → `cost`. A and C split the files as listed.
- [ ] **Step 4:** Run again. Expected: PASS.
- [ ] **Step 5:** Commit: `feat(ai): command, wiring guide and SVG`.

### Task 9: Gate search (A*, uniform-cost, greedy)

**Files:**
- Create: `ai/bbopt/synth.py`
- Test: `ai/tests/test_synth.py`

**Interfaces:**
- Consumes: `Spec`, `Gate`, `Circuit`, `chip_cost` (Tasks 1–2).
- Produces:

```python
@dataclass
class SynthResult:
    circuits: list[Circuit]      # best first, at most k
    proven: bool                 # True if the search finished, so circuits[0] has the lowest chip cost
    stats: dict[str, float]      # expanded, generated, max_frontier, seconds
def synthesize(spec: Spec, cat: Catalog, *, strategy: Literal["astar", "ucs", "greedy"] = "astar",
               k: int = 3, max_gates: int = 12, time_limit: float = 20.0,
               upper_bound: float | None = None, morph: bool = True) -> SynthResult
```

**Search:**
- A state is the list of gates so far. Its key for the visited set is the frozenset of signal masks it has made.
- Expanding a state adds one gate of any kind over any one or two existing signals (inputs or earlier gates).
- Skip gates whose mask is constant or already exists.
- Goal: every output's mask (on all non-don't-care rows) is present. An output that is constant or equal to an input counts as present from the start (`CONST0`, `CONST1` or the input's id).
- g = `chip_cost(gates)`, which never goes down as gates are added. Break ties by gate count.
- h for A* is admissible: 0 if every output exists. Otherwise, the price of the cheapest chip if the current chip bill has no spare slot, else 0.
- UCS uses h = 0. Greedy orders by h, then by the number of output rows still wrong.
- Prune any state with g ≥ `upper_bound` (from the `sop_circuit`, set by Task 12).
- Return up to k distinct complete circuits in the order found. `proven` is True only if the frontier emptied, or its lowest f reached the best g, before the time limit.

- [ ] **Step 1: Write the failing tests**

```python
def test_half_adder_two_chips_proven():
    r = synthesize(load_spec(".../half_adder.txt"), CAT)
    assert r.proven and sum(chip_bill(r.circuits[0].gates, CAT).values()) == 2

def test_parity_one_chip():
    r = synthesize(load_spec(".../parity_even_4.txt"), CAT, time_limit=30)
    assert sum(chip_bill(r.circuits[0].gates, CAT).values()) == 1

def test_mux_one_chip():
    r = synthesize(load_spec(".../mux_2to1.txt"), CAT, time_limit=30)
    assert sum(chip_bill(r.circuits[0].gates, CAT).values()) == 1

def test_results_are_correct_and_ucs_expands_more():
    s = load_spec(".../full_adder.txt")
    a = synthesize(s, CAT, strategy="astar"); u = synthesize(s, CAT, strategy="ucs")
    assert all(matches(c, s) for c in a.circuits)
    assert u.stats["expanded"] >= a.stats["expanded"]
```

- [ ] **Step 2:** Run `pytest ai/tests/test_synth.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement as above with `heapq` and a dict of best g per key.
- [ ] **Step 4:** Run again. Expected: PASS within 2 minutes in total. If the parity or mux test runs out of time, tighten the pruning; don't raise the limit.
- [ ] **Step 5:** Commit: `feat(ai): A*, UCS and greedy gate search`.

### Task 10: Cartesian Genetic Programming

**Files:**
- Create: `ai/bbopt/cgp.py`
- Test: `ai/tests/test_cgp.py`

**Interfaces:**
- Consumes: `Spec`, `Circuit`, `chip_cost`, `matches` (Tasks 1–2).
- Produces: `cgp_optimize(spec, cat, seed_circuit: Circuit, *, generations: int = 20000, time_limit: float = 20.0, lam: int = 4, rng_seed: int = 0, morph: bool = True) -> tuple[Circuit, dict[str, list[float]]]`: the best circuit, and a history with key `"best_cost"` (one value per 100 generations) for the convergence chart.

**Algorithm:**
- Genome: one row of `len(seed_circuit.gates) + 4` nodes, each `(kind, a, b)`, where a and b point to inputs or earlier nodes, plus one output gene per output. Encode the seed into the first nodes; the extra nodes start random.
- (1 + λ) evolution strategy: each generation makes λ children, each changing genes until an active gene has changed (Goldman and Punch's "single" mutation).
- A child replaces the parent if it is correct (`matches`) and its (chip cost, active gate count) is no worse. Equal counts as no worse, which lets neutral drift happen.
- Decoding keeps only active nodes and turns them into a `Circuit` through `Builder`, so shared gates merge.

- [ ] **Step 1: Write the failing tests**

```python
def test_cgp_never_worse_than_seed():
    s = load_spec(".../full_adder.txt"); seed = sop_circuit(s)
    best, hist = cgp_optimize(s, CAT, seed, generations=3000, rng_seed=1)
    assert matches(best, s) and chip_cost(best.gates, CAT) <= chip_cost(seed.gates, CAT)
    assert hist["best_cost"] == sorted(hist["best_cost"], reverse=True)

def test_cgp_finds_xor_full_adder():
    s = load_spec(".../full_adder.txt")
    best, _ = cgp_optimize(s, CAT, sop_circuit(s), generations=20000, rng_seed=1)
    assert sum(chip_bill(best.gates, CAT).values()) <= 2

def test_same_seed_same_result():
    ...   # two runs with rng_seed=3 return identical gate lists
```

- [ ] **Step 2:** Run `pytest ai/tests/test_cgp.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement with `random.Random(rng_seed)`.
- [ ] **Step 4:** Run again. Expected: PASS. If `test_cgp_finds_xor_full_adder` fails on seed 1, try seeds 1–5 and report the success rate in the AI report rather than hiding it.
- [ ] **Step 5:** Commit: `feat(ai): Cartesian Genetic Programming`.

### Task 11: Wire improvement (hill climbing, simulated annealing, tabu search)

**Files:**
- Create: `ai/bbopt/improve.py`
- Test: `ai/tests/test_improve.py`

**Interfaces:**
- Consumes: `place`, `wire`, `cost`, `Placement` (Tasks 4, 5, 7).
- Produces: `improve(c, spec, p: Placement, cat, method: Literal["hc", "sa", "tabu"], *, iters: int = 2000, seed: int = 0, mode="price") -> tuple[Placement, list[float]]`: the improved placement and its cost after each iteration.

**Moves:**
- Swap two chips' columns.
- Move a gate to a free compatible slot.
- Swap two gates of the same kind between slots.
- Move a switch or LED to another strip on its net.

The objective is `cost(...).total` after `wire(..., route=False)`. The final placement is re-wired with `route=True`.

| Method | Rule |
|---|---|
| Hill climbing | Take the best improving move from 30 random moves; stop at a local optimum |
| Simulated annealing | Start temperature = 10% of the starting cost; multiply by 0.995 each iteration |
| Tabu search | Best non-tabu move from 30 random moves; tabu tenure 15 on the moved gate or chip; aspiration if it beats the best so far |

- [ ] **Step 1:** Tests:
  - `test_never_worse_than_start`: each method's final cost ≤ the start, on the decoder.
  - `test_result_still_verifies`: verify is ok after each method.
  - `test_deterministic_with_seed`.
- [ ] **Step 2:** Run `pytest ai/tests/test_improve.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run again. Expected: PASS.
- [ ] **Step 5:** Commit: `feat(ai): hill climbing, annealing and tabu wire improvement`.

### Task 12: Whole-build search

**Files:**
- Create: `ai/bbopt/optimize.py`
- Modify: `ai/bbopt/__main__.py` (`--gates best` now calls `solve`)
- Test: `ai/tests/test_optimize.py`

**Interfaces:**
- Consumes: Tasks 3, 8, 9, 10, 11.
- Produces: `solve(spec, cat, *, time_limit: float = 60.0, mode="price", morph=True, strip_aware=True, improve="tabu", seed=0) -> Build`

**Steps inside `solve`:**
1. Make `sop_circuit` and use its chip cost as `upper_bound`.
2. Run `synthesize` (A*, k = 3) with 40% of the time.
3. Run `cgp_optimize` from the best circuit so far with 30% of the time.
4. Collect the candidates (SOP, A* results, CGP result) and remove duplicates.
5. Go through them by chip cost, ascending. Skip a candidate once its chip cost alone is ≥ the best full total so far (branch and bound). Otherwise run `build_circuit` with the requested improvement.
6. Return the cheapest verified build. `proven_cheapest` is True only if A* was proven, its winner is the returned circuit, and mode is "price".
7. `stats` records candidates tried and skipped, and seconds per stage.

- [ ] **Step 1: Write the failing tests**

```python
def test_best_never_worse_than_sop():
    for name in TEN:
        s = load_spec(f".../{name}.txt")
        assert solve(s, CAT, time_limit=20).cost.total <= build_circuit(sop_circuit(s), s, CAT).cost.total + 1e-9

def test_all_ten_verify():
    assert all(solve(load_spec(f".../{n}.txt"), CAT, time_limit=20).verified for n in TEN)

def test_branch_and_bound_skips():
    b = solve(load_spec(".../full_adder.txt"), CAT, time_limit=20)
    assert b.stats["skipped"] >= 1   # the 6-chip SOP is never fully built
```

- [ ] **Step 2:** Run `pytest ai/tests/test_optimize.py -v`. Expected: FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** Run the whole suite: `pytest ai/tests -q`. Expected: all pass, under 10 minutes.
- [ ] **Step 5:** Commit: `feat(ai): whole-build search`.

### Task 13: Experiments and charts

**Files:**
- Create: `ai/experiments/run_all.py`, `ai/experiments/plots.py`
- Output (not committed): `ai/results/results.csv`, `ai/results/*.png`

**What `run_all.py` runs** (each with seeds 0–4, 60 seconds per run; record the seed):

| Group | Runs |
|---|---|
| Baseline vs optimized | `canonical`, `sop`, `best` on all 10 circuits |
| Gate search | `astar`, `ucs`, `greedy`, `cgp` (chips, expanded nodes, seconds, proven) |
| Wire improvement | `hc`, `sa`, `tabu` on the same placement (cost history) |
| Ablations | `best` with `--no-morph`, with `--no-strip-aware`, and both off |
| Uncertainty | `best` with `--mode expected` against `--mode price` (does the chosen build change?) |

**CSV columns:** `circuit, group, method, seed, chips, wires, wire_length, price_total, expected_total, seconds, expanded, verified, proven`

**`plots.py` makes:**
- chips per circuit and method (grouped bars)
- convergence of HC, SA and tabu (line chart)
- CGP convergence (line chart)
- ablation totals (grouped bars)
- a table of nodes expanded by A*, UCS and greedy, as a Markdown file

- [ ] **Step 1:** Run `python ai/experiments/run_all.py --quick` (1 seed, 5 seconds) and check that the CSV has one row per run with `verified=true` everywhere.
- [ ] **Step 2:** Run the full set overnight on Sat 12 → Sun 13.
- [ ] **Step 3:** Run `python ai/experiments/plots.py` and check that each PNG opens.
- [ ] **Step 4:** Commit the scripts, and the final CSV and charts under `ai/results/final/` (explicitly added).

### Task 14: Physical builds (B)

- [ ] **Step 1:** Choose the full adder and one more circuit from Task 13 where the optimized build differs most from the canonical one.
- [ ] **Step 2:** Build each one from `guide.txt` alone, without the SVG. Note every step that was unclear and fix `guide.py`.
- [ ] **Step 3:** Test every input row with the switches, and photograph each board next to its `board.svg`.
- [ ] **Step 4:** Commit the photos to `ai/results/final/photos/`.

### Task 15: Report and slides (all, A leads)

- [ ] **Step 1:** The report follows the proposal's sections: problem, method per stage, the three ideas (strip-aware placement, gate morphing, cost under uncertainty), evaluation from Task 13, physical builds, limits (failure probabilities are assumptions; "strip-aware" as defined in Task 4; where results are best found rather than proven).
- [ ] **Step 2:** Slides follow the demo order: enter the full adder, `best` versus `canonical` chip count, the SVG, then the photo of the real board.
- [ ] **Step 3:** Rehearse on Mon 14 with a saved `ai/results/final/demo/` folder as a fallback if the live run fails.
- [ ] **Step 4:** Build the AI zip from `ai/` alone. Unzip it on another member's laptop and run `pip install -e .[dev]`, `pytest -q` and the demo command.

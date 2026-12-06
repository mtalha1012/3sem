# bbopt: breadboard optimizer (AI project)

Give it a Boolean function with up to 6 inputs and 8 outputs. It returns the cheapest verified build it can find on one 830-point breadboard: which 74-series chips to buy, where each chip sits, every wire hole to hole, and a check that the physical build is correct.

Python 3.12 or newer, standard library only. matplotlib is used only in `experiments/`.

## Install and test

```bash
cd ai
pip install -e .[dev]
pytest -q
```

The whole suite takes about 2.5 minutes. Most of that is the whole-build search running on all 10 circuits.

## Use it

```bash
python -m bbopt solve data/circuits/full_adder.txt --out out/full_adder
```

This writes three files to `--out`:

| File | What it is |
|---|---|
| `guide.txt` | Numbered build steps: chips, power wires, signal wires, switches, LEDs, and what each chip slot does |
| `board.svg` | Top view of the board, with wires coloured by net. Opens in any browser |
| `stats.txt` | `key=value` lines, including `verified`, `proven_cheapest`, the cost breakdown and the failure-probability note |

Exit code 0 means the build was verified, 1 means it was not (or the circuit does not fit on one board), and 2 means bad input.

| Option | Meaning |
|---|---|
| `--gates best` (default) | Whole-build search: SOP, the formula as written, A*, then CGP, compared by full cost with branch and bound |
| `--gates sop` / `canonical` / `formula` | Minimized SOP / one AND term per row (the proposal's baseline) / the expression exactly as written |
| `--gates astar` / `ucs` / `greedy` / `cgp` | One gate-choosing method on its own |
| `--improve none\|hc\|sa\|tabu` | Wire improvement. Default is `tabu` for `best` and `none` otherwise |
| `--mode price\|expected` | Expected mode adds failure probability × repair cost (our own assumptions) |
| `--no-morph`, `--no-strip-aware` | Turn off gate morphing or strip-aware placement (ablations) |
| `--time SECONDS`, `--seed N` | Search time limit (default 60) and random seed |

## Breadboard Studio, the GUI

```bash
python -m bbopt studio              # opens http://127.0.0.1:8765 in the browser
python -m bbopt studio --precompute # saves the best build of the 10 test circuits for the library, about 10 minutes
```

The page runs on the standard library web server and needs no internet. It offers:

- Four ways to give a function: a truth table editor (click or type 0, 1, x, paste from a spreadsheet), expressions in file or textbook notation (`A'B + A B'`, `m(1,2) + d(3)`, `M(0,3)`, a term next to another means AND, letters run together are one name), the 10 test circuits with their saved best builds, or several test circuits combined on one board with shared inputs.
- K-maps with the prime implicants and the chosen cover drawn as loops.
- The board: flip the switches and the LEDs and wires show the logic levels. Hover a wire to trace its net, click a chip for its pin-out.
- A schematic with every gate labelled by its chip and slot, the search story (every candidate, A*, CGP, placement, wiring, verification), a step by step build mode, and a compare view that runs several gate methods side by side.
- Parts bill with editable chip prices, and downloads of the circuit file, guide, SVG, stats, parts CSV and the full result.

`python -m bbopt studio --port 9000 --no-browser` changes the port and skips opening the browser. The page logic has its own tests: `node --test tests/studio_logic.test.js`.

## Circuit file format

```
# Full adder, adds two bits and a carry
name full_adder
inputs A B Cin
outputs S Cout
minterms S 1 2 4 7
expr Cout = A&B | Cin&(A^B)
dontcares S 0
```

In row `r`, input `i` has the value of bit `n-1-i` of `r`, so the first input is the most significant bit. Operators in `expr`, from tightest to loosest binding: `!` (not), `&` (and), `^` (xor), `|` (or). Brackets and the constants `0` and `1` are allowed. Comments go on their own lines.

## How it works

| Stage | Module | Method |
|---|---|---|
| 1. Minimize | `minimize.py` | Quine-McCluskey, then Petrick's method (essential primes first) |
| 2. Choose gates | `synth.py`, `cgp.py` | A*, UCS and greedy search that add one gate at a time. Cartesian Genetic Programming with a (1 + 4) strategy |
| 3. Place | `place.py` | Backtracking with MRV and forward checking (gates to chip slots), then the chip order with the shortest signals |
| 4. Wire | `wire.py`, `improve.py` | Kruskal's MST per net with a 5-hole strip limit, A* routing over free holes, then hill climbing, simulated annealing or tabu search |
| 5. Verify | `verify.py` | Union-find over strips, driver checks, Kahn's topological sort, bit-parallel simulation of every row |
| Whole build | `optimize.py` | Candidates sorted by chip cost; branch and bound skips any whose chips alone cost more than the best build |

Every signal is one integer holding its whole truth table (64 bits for 6 inputs). `verify` only looks at the physical build (chips, wires, switches and LEDs), never at the logic circuit.

### Breadboard model

- 63 columns. Rows a-e and f-j are the two halves, and each column half is a 5-hole strip.
- A chip's pins 1-7 sit in row f and pins 8-14 in row e, with the notch to the left.
- The top and bottom rails are assumed joined at the board edge, so every + hole is VCC and every - hole is GND. The guide's first step says to join them.
- Switches sit in columns 1..n and LEDs in the last columns. Chips start at column n+2, one empty column apart. That gives room for 6 or 7 chips, depending on how many inputs and outputs there are.
- Unused gate inputs are wired to GND. An LED is assumed to have a series resistor to GND.

## Decisions made while building

These are places where the plan left a choice open, or where following it literally did not work. Each one is explained in the code where it happens.

1. **Some SOP circuits do not fit on one board.** The minimized SOP for `comparator_2bit` and `parity_even_4` needs 8 chips, while one board holds 6 or 7. So the plan's `test_chips_do_not_overlap` uses the full adder instead of the comparator, and the whole-build search treats a candidate that does not fit as skipped, not as an error.
2. **The A* visited key is the set of signal masks *and* the count of each gate kind.** With masks alone, two states built from different chip kinds would merge, but their future chip costs differ, so A* could lose the optimum.
3. **The A* heuristic counts dangling gates.** A finished minimal circuit must use every gate, so at least `max(missing outputs, dangling - missing)` more gates are needed. That number is turned into chips beyond the free slots, times the cheapest chip price. It is admissible, and it is what lets A* prove the 2-chip full adder in under half a second.
4. **`proven` is only set when the 12-gate cap cannot hide a cheaper circuit.** That is, when no bill cheaper than the answer has more slots than the cap.
5. **The CGP genome is twice the seed size plus 4 nodes, and time limits the run.** With the plan's `+4` nodes and 20,000 generations, CGP never got the full adder below 4 chips, because nearly every active mutation broke correctness. With room for neutral drift and 300,000 generations (about 16 s), seeds 1, 2 and 5 reach 2 chips, seed 4 reaches 3 and seed 3 reaches 4. That is a 3-in-5 success rate. Seed 1 gets there by generation 161,300.
6. **Wire length is the sum of hole distances along the path**, so the centre gap counts 2 in both the routed and the straight-wire case.
7. **Improvement is kept only if it is also cheaper with routed wires.** The search scores straight wires, and a placement that is shorter in a straight line can be longer once routed.
8. **When nothing fits on the board yet, CGP gets most of the remaining time.** This is the fallback for a circuit whose SOP does not fit and that has no formula, given as minterms only. CGP then has to shrink it to 6 or 7 chips before anything can be placed.
9. **Verification also checks that no hole holds two things and no strip holds more than 5.**
10. **The formula as written is a candidate too.** When an output is given as `expr`, the expression is also built gate for gate (repeated parts shared, constants folded). The comparator's file factors it with XOR, so its formula circuit needs 5 chips where the SOP needs 8. In the first full experiment run, before this existed, the whole-build search failed to fit the comparator on 2 of 5 seeds under load, and on 5 of 5 without gate morphing. Use `--gates formula` to build it on its own.
11. **A comment-rule test (`tests/test_style.py`)** enforces the CLAUDE.md comment rules on every Python and data file in `ai/`.
12. **The limits were raised from 5 inputs and 4 outputs to 6 and 8 after the experiments.** Six inputs is as far as one 64-bit truth table goes, which the C++ port relies on. Each extra switch or LED takes one board column, so the board still holds 5 to 7 chips. With 6 inputs A* rarely proves a circuit cheapest within the time limit, so genetic programming usually finds the answer, and every build is still verified. The 10 experiment circuits stay within the old limits, so the experiment results are unchanged.

## Still to do by people

- **Chip prices.** `data/chips.txt` uses a placeholder of 100 PKR for every chip until the shop receipt prices are filled in. Re-run the experiments after updating it.
- **The K-map problems.** `kmap_1` (4 inputs, with don't-cares) and `kmap_2` (5 inputs) are standard textbook problems picked as stand-ins. Role B can swap them.
- **The Mantiq test** (`tests/test_minimize.py`) guesses the API shape. Usama should match it to the real API.
- **Physical builds** (Task 14) and the **report and slides** (Task 15).

## Experiments

```bash
python experiments/run_all.py --quick            # 1 seed, 5 s per search, smoke test
python experiments/run_all.py --jobs 8           # 5 seeds, 60 s per search
python experiments/plots.py --dir results/final  # charts and Markdown tables
```

At 5 s the comparator does not fit (it needs about 10 s), so the quick run reports it as not fitting.

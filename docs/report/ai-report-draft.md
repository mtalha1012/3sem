# Breadboard Optimizer: AI Project Report (draft)

CS-272 Artificial Intelligence, Dr. Mehwish Awan. Team: Muhammad Talha (lead), Usama Gulzar, Abdul Rafay.

> Draft written from the code and the experiment results in `ai/results/final/`. Every number below comes from those files. Sections marked **TODO** need the team.

## 1. Problem

A student building a logic circuit on a breadboard has to decide which 74-series chips to buy, where to put them, and how to wire them. A textbook minimized expression is a poor guide: it ignores XOR chips, wastes spare gates, and can need more chips than fit on one board. Our program takes a Boolean function (up to 5 inputs and 4 outputs, given as minterms or an expression, with optional don't-cares) and returns the cheapest build it can find on one 830-point breadboard:

- the chip bill (7400 NAND, 7402 NOR, 7404 NOT, 7408 AND, 7432 OR, 7486 XOR)
- the column of every chip
- every wire, hole to hole
- an SVG picture and a numbered wiring guide
- a check, made on the physical build alone, that the board computes the function

Cost is the chip prices plus a price per wire and per hole of wire length. In expected-cost mode we also add failure probability × repair cost for every chip and wire. **These probabilities are our own assumptions, not measured.**

## 2. Method

The program runs five stages inside a whole-build search. Every signal is stored as one integer that holds its whole truth table, so a gate is evaluated on all 32 input rows with one bit operation.

### 2.1 Stage 1: Minimize (Quine-McCluskey and Petrick's method)
Quine-McCluskey groups the implicants by their number of 1 bits and merges neighbours that differ in one bit until no more merges are possible. What is left are the prime implicants. Petrick's method then picks the smallest cover: essential primes first, then the product of the remaining clauses, absorbing any product that contains a smaller one. Ties go to fewer literals. The result is built as a 2-input AND-OR-NOT circuit with structural hashing, so repeated gates are shared. This gives a correct first answer and a cost to beat. The unminimized "canonical" circuit (one AND term per row) is the baseline the proposal promised.

### 2.2 Stage 2: Choose gates (A*, UCS, greedy, and Cartesian Genetic Programming)
**Tree search.** A state is the list of gates so far. Expanding a state adds one gate of any of the six kinds over one or two existing signals. Gates whose truth table is constant or already present are skipped. The path cost g is the chip cost of the bill, which never goes down as gates are added.

The A* heuristic is admissible. Let *m* be the number of outputs not yet made and *d* the number of "dangling" gates (used by no later gate and equal to no output). A minimal finished circuit uses every gate, so it needs at least max(*m*, *d* − *m*) more gates. Gates that do not fit in the free slots of the chips already bought need new chips, and each chip adds at most 6 slots, so h = ceil(extra gates / 6) × cheapest chip price.

The visited key is the set of truth tables plus the count of each gate kind. Two states with the same signals but different chip kinds can have different future costs, so merging them on the truth tables alone could lose the optimum. UCS is the same search with h = 0. Greedy orders by h and then by how many output rows are still wrong.

**Cartesian Genetic Programming (CGP).** A genome is a row of nodes (gate kind, input a, input b) plus one gene per output. The seed circuit fills the first nodes, and the free nodes after it number as many as the seed has, plus four. Evolution is a (1 + 4) strategy with Goldman and Punch's "single" mutation: keep changing genes until one active gene has changed. A child replaces the parent if it is correct and its (chip cost, gate count) is no worse. Accepting equal fitness lets neutral drift build new sub-circuits in the inactive nodes.

### 2.3 Stage 3: Place (backtracking CSP with MRV and forward checking)
Variables are gates and values are chip slots of a matching kind (a NOT may also use a spare NAND, NOR or XOR slot). The constraint is that no two gates share a slot. MRV picks the gate with the fewest slots left, and forward checking removes the chosen slot from every other domain, backtracking when one empties. Value order prefers the chip that already holds gates sharing a signal with this one. Then every chip order is tried (up to 6 chips, 720 orders), and the order with the smallest total pin-to-pin distance per signal wins.

### 2.4 Stage 4: Wire (Kruskal's MST, A* routing, and local search)
Each signal's strips are joined by Kruskal's MST, with edge weight equal to the hole distance (crossing the centre gap counts 2). A strip has 5 holes, so an edge is skipped if either strip is full. If the strips still cannot be joined, an empty strip is added as a junction (review item 4). Each wire's path is then found by A* over free holes. The placement is improved by hill climbing, simulated annealing or tabu search over four moves: swap two chips, move a gate to a free slot, swap two gates, and move a switch or LED to another strip on its net.

### 2.5 Stage 5: Verify (union-find, topological sort, bit-parallel simulation)
Verification never looks at the logic circuit. It joins the strips that wires connect using union-find, so each group is one net. It then finds the drivers of each net (gate outputs, switches and rails) and reports:
- shorts (two drivers on one net)
- floating inputs
- unpowered chips
- holes used twice
- strips holding more than five things

Kahn's topological sort orders the gates (a loop is an error). Every input row is then simulated at once with bit masks, and each LED is compared with the specification, ignoring don't-care rows.

### 2.6 Whole-build search (branch and bound)
The smallest expression is often not the cheapest board. `solve` collects the SOP circuit, the formula exactly as written in the file (with repeated parts shared), up to three A* circuits (40% of the time) and a CGP circuit evolved from the best of those (30%). It sorts them by chip cost and builds each one in turn, skipping a candidate as soon as its chips alone cost at least the best full build so far. When no candidate fits on the board yet, CGP gets most of the remaining time.

## 3. The three ideas from the proposal

1. **Strip-aware placement.** Two chips can never share a strip, because each covers its own 7 columns. So the proposal's "pins of one signal share a strip" can only happen between a chip pin and a switch or LED. We redefined it accordingly: each switch and LED plugs straight into a free hole in the strip of a chip pin on its own signal, and the chip order is chosen to keep each signal's pins close.
2. **Gate morphing.** A spare NAND or NOR slot with its inputs joined, or a spare XOR slot with one input on VCC, works as a NOT, which can save a 7404.
3. **Cost under uncertainty.** Expected-cost mode adds failure probability × repair cost per chip and per wire (our assumptions).

## 4. Evaluation

**Setup.** `python experiments/run_all.py --seeds 5 --time 30 --iters 1000 --jobs 8` ran 550 runs on Talha's laptop: seeds 0-4 for the random methods, 30 s per search, 8 runs in parallel. Deterministic methods ran once. The raw data, charts and tables are in `ai/results/final/`. Chip prices are the 100 PKR placeholder, so differences in chip cost are differences in chip count.

### 4.1 Optimized builds against the plain AND-OR-NOT baseline
(`chips_per_circuit.png`, `baseline_table.md`)

| Circuit | Canonical | SOP | Formula | **Best** | SOP total | **Best total** |
|---|---|---|---|---|---|---|
| half_adder | 3 | 3 | 2 | **2** | 363.10 | **239.80** |
| full_adder | 6 | 6 | 5 | **2** | 751.70 | **240.90** |
| half_subtractor | 3 | 3 | 2 | **2** | 360.50 | **239.60** |
| comparator_2bit | 12 (does not fit) | 8 (does not fit) | 5 | **3** | does not fit | **367.56** |
| decoder_2to4 | 2 | 2 | 2 | **2** | 240.60 | **239.52** |
| mux_2to1 | 4 | 3 | 3 | **1** | 356.60 | **116.94** |
| majority_3 | 4 | 2 | 2 | **2** | 240.60 | **240.30** |
| parity_even_4 | 8 (does not fit) | 8 (does not fit) | 1 | **1** | does not fit | **113.70** |
| kmap_1 | 6 | 3 | 3 | **1** | 354.00 | **116.60** |
| kmap_2 | 13 (does not fit) | 4 | 4 | **3** | 483.30 | **362.82** |

- The whole-build search verified all 10 circuits on all 5 seeds. For 8 circuits its chip count is **proven lowest** on every seed. The comparator and kmap 2 results are the best found in the time limit.
- On the 8 circuits where the SOP build fits, total chips fall from 26 to 15 and total cost from 3150.40 to 1796.48 PKR (43% less). The full adder drops from 6 chips to 2, and 4-bit parity from 8 to 1.
- The minimized SOP for the comparator and parity, and the canonical circuit for kmap 2, need more chips than one board holds. Minimizing the expression alone does not even give a buildable circuit.

### 4.2 Choosing gates: A* against UCS and greedy, and CGP
(`search_table.md`, `cgp_convergence.png`)

| Circuit | A* nodes, seconds | UCS nodes, seconds | Greedy result |
|---|---|---|---|
| full_adder | 790, 0.67 s, 2 chips proven | 43,136 in 31 s, none found | 3 chips |
| majority_3 | 663, 0.36 s, proven | 42,112, 30 s, proven | 2 chips |
| kmap_1 | 148, 0.05 s, proven | 5,042, 4.7 s, proven | 1 chip |
| mux_2to1 | 139, 0.05 s, 1 chip proven | 656, 0.32 s | 2 chips |
| decoder_2to4 | 185, 0.13 s, proven | 2,408, 0.78 s | 3 chips |

- A* proves the lowest chip count for 8 of the 10 circuits in under one second each, expanding 5 to 64 times fewer nodes than UCS on the circuits UCS finishes. The dangling-gate heuristic is what makes this possible.
- UCS finds the same answers on small circuits, but runs out of time on the full adder.
- Greedy is fast but often wrong (3 chips for the decoder and the full adder), and it finds nothing for parity or the comparator. Its "wrong rows" guide points away from XOR chains.
- Neither tree search finishes on the comparator or kmap 2 in 30 s. That is the job of CGP.
- **CGP from the SOP circuit** (30 s, 5 seeds):
  - Full adder: 2 chips on 3 seeds, 3 on one and 4 on one.
  - kmap 2: 3 chips on all 5 seeds, which beats both SOP and A*.
  - Comparator: 4 to 6 chips.
  - Parity: stays at 8 chips on every seed. Its SOP contains no XOR, and CGP never assembles the 3-XOR chain from scratch.

  In the whole-build search, CGP starts from the best circuit so far. That is how the comparator reaches 3 chips: from the 5-chip formula circuit.

### 4.3 Hill climbing against simulated annealing and tabu search
(`wire_convergence.png`)

Starting from the same SOP placement for each circuit (8 circuits, 5 seeds, 1000 steps), the best straight-wire cost fell by **1.0% with hill climbing, 1.1% with simulated annealing and 2.1% with tabu search**.

- Hill climbing reaches a local optimum within about 10 steps and stops.
- Simulated annealing improves slowly. Its starting temperature (10% of the total cost, as planned) is far above the size of a wire move, because chips dominate the total. So it spends most of its steps wandering.
- Tabu search keeps moving out of local optima and does best.

The gains are small because the chips decide most of the cost and the placer already orders chips well.

### 4.4 Gate morphing and strip-aware placement
(`ablation.png`)

- **Strip-aware placement** saves 15 to 34 PKR on every circuit, because each switch and LED that plugs into a chip pin's strip removes a wire. For the full adder, wires go from 22 to 17.
- **Gate morphing** matters where a NOT would otherwise need a 7404:
  - kmap 2 needs 4 chips instead of 3 without it (+118 PKR on average).
  - The comparator needs 4 chips on one seed (+22 PKR on average).
  - Elsewhere the best circuit has no NOT gates left over, so there is no difference. One small negative difference, kmap 1 at -2 PKR, comes from search noise between runs.
- With both turned off, costs add up, up to +141 PKR for kmap 2.

### 4.5 Cost under uncertainty
(`uncertainty_table.md`)

On all 50 runs, expected-cost mode chose the same chip bill and the same number of wires as price mode. Under our assumed probabilities (2% per chip, 1% per wire, 50 PKR per repair), risk grows with the number of chips and wires, which price mode already minimizes. So the two objectives agree on these circuits. A case where they disagree would need, for example, a cheap but unreliable chip type. **These probabilities are our own assumptions.**

## 5. Physical builds

**TODO (role B):** the full adder and one more circuit, built from `guide.txt` alone, with photos next to `board.svg`.

## 6. Limits

- Chip prices in `ai/data/chips.txt` are placeholders (100 PKR each) until the receipt prices are filled in. Failure probabilities and repair cost are assumptions.
- "Strip-aware" uses the redefinition in section 3.
- A* proves the lowest chip cost only for small circuits. For the comparator and kmap 2, the result is the best found in the time limit, and the output says so.
- `proven` means proven within a 12-gate cap. We only claim it when no cheaper bill could hold more than 12 gates.
- The board model assumes the top and bottom rails are joined, each LED has its own resistor to GND, and switches are modules with one output lead.

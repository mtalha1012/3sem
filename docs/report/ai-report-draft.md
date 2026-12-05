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
The smallest expression is often not the cheapest board. `solve` collects the SOP circuit, up to three A* circuits (40% of the time) and a CGP circuit evolved from the best of those (30%). It sorts them by chip cost and builds each one in turn, skipping a candidate as soon as its chips alone cost at least the best full build so far. When no candidate fits on the board yet, CGP gets most of the remaining time.

## 3. The three ideas from the proposal

1. **Strip-aware placement.** Two chips can never share a strip, because each covers its own 7 columns. So the proposal's "pins of one signal share a strip" can only happen between a chip pin and a switch or LED. We redefined it accordingly: each switch and LED plugs straight into a free hole in the strip of a chip pin on its own signal, and the chip order is chosen to keep each signal's pins close.
2. **Gate morphing.** A spare NAND or NOR slot with its inputs joined, or a spare XOR slot with one input on VCC, works as a NOT, which can save a 7404.
3. **Cost under uncertainty.** Expected-cost mode adds failure probability × repair cost per chip and per wire (our assumptions).

## 4. Evaluation

**TODO:** fill in from `ai/results/final/` after the final run (see the section that follows this draft).

## 5. Physical builds

**TODO (role B):** the full adder and one more circuit, built from `guide.txt` alone, with photos next to `board.svg`.

## 6. Limits

- Chip prices in `ai/data/chips.txt` are placeholders (100 PKR each) until the receipt prices are filled in. Failure probabilities and repair cost are assumptions.
- "Strip-aware" uses the redefinition in section 3.
- A* proves the lowest chip cost only for small circuits. For the comparator and kmap 2, the result is the best found in the time limit, and the output says so.
- `proven` means proven within a 12-gate cap. We only claim it when no cheaper bill could hold more than 12 gates.
- The board model assumes the top and bottom rails are joined, each LED has its own resistor to GND, and switches are modules with one output lead.

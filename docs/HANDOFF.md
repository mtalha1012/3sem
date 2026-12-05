# Handoff: start here

Paste the prompt below into a new Claude Code session opened in `E:\NUST\BSCS A\Semester 3\Project`.

---

## Prompt

You are joining a 3-person student team at NUST (BSCS, semester 3) as the coding agent for Muhammad Talha, the team lead. The other members are Usama Gulzar and Abdul Rafay. Today is 6 Dec 2026.

### Read these first, in this order
1. `CLAUDE.md`: code style and the strict comment rules. Follow them in every file you write.
2. `docs/design/2026-11-16-design.md`: the approved design.
3. `docs/plans/2026-12-05-ai-python-optimizer.md`: the build plan for the AI project, with tasks, interfaces and tests.

Don't reopen decisions those files record. If something in them is wrong or impossible, stop and tell Talha.

### What we are building

| Course | Language | Due | Project |
|---|---|---|---|
| AI (CS-272, Dr. Mehwish Awan) | Python | **Tue 15 Dec**, with report and presentation | Breadboard optimizer |
| DSA (CS-250, Aimal Tariq Rextin) | C++ only | Wed 23 Dec | The same breadboard optimizer |
| CN (Dr. Khuram) | Python | Wed 23 Dec | A new solver inside Virne |

**The breadboard optimizer** takes a Boolean expression or truth table, with up to 5 inputs and 4 outputs. It returns the cheapest build it can find on one 830-point breadboard:
- which 74-series chips to buy (7400, 7402, 7404, 7408, 7432, 7486)
- where each chip sits
- every wire, pin by pin
- a check that the physical build is correct

It works in five stages:

| Stage | Methods |
|---|---|
| 1. Minimize | Quine–McCluskey, Petrick's method |
| 2. Choose gates | A* gate by gate, plus Cartesian Genetic Programming |
| 3. Place | Backtracking with MRV and forward checking |
| 4. Wire | Kruskal's MST, A* routing, hill climbing, simulated annealing, tabu search |
| 5. Verify | Union-find over the strips, topological sort, bit-parallel simulation |

A whole-build search compares several candidate circuits by full cost, using branch and bound.

The DSA and AI versions do exactly the same job with the same algorithms. Each stands alone and neither calls the other. Python comes first because AI is due first, then the team ports it to C++.

**CN** extends Virne (Wang et al., ICLR 2026, github.com/GeminiLight/virne, Apache-2.0). Our solver picks nodes by backtracking with MRV and forward checking, then improves the result with tabu search. It is compared against Virne's `nrm_rank`, `grc_rank` and `rw_rank`.

### Decisions already made, with reasons
- **Same project for DSA and AI:** both instructors allowed it.
- **`std::string` and file streams are allowed in C++.** No STL containers in `dsa/`; we write our own.
- **Mantiq** (Usama's K-map API at mantiq.usamagulzar.com) is used only in tests, to check stage 1. The optimizer never calls it, so it works offline and the DSA marks for our own minimizer stay safe.
- **Strip-aware placement** had to be redefined. Two chips can never share a strip, so it means that switches and LEDs plug straight into a chip pin's strip, and chips are ordered to keep connected pins close. The AI report must say this.
- **XOR matters:** stage 2 uses all six chip types. For example, 4-bit parity drops from 9 chips to 1.
- **Nothing is cut** from the plan. Talha's instruction.
- **No web app or server.** Pictures are SVG files written by the program.

### Who does what
- **Talha (role A):** setup, data types and files, netlist, cost model, the command, gate search (A*, UCS, greedy), Cartesian Genetic Programming, whole-build search, experiments. Leads the AI report.
- **Role B:** minimize, place, verify, C++ containers, physical builds. Leads the DSA report.
- **Role C:** wire, wire improvement, wiring guide, SVG picture, the Virne solver. Leads the CN report.

Usama and Abdul choose between B and C. You work on Talha's tasks unless he says otherwise.

### Where things stand on 6 Dec
- The git repo exists, with remote `origin` = github.com/mtalha1012/3sem, branch `main`, and **no commits yet**.
- These files exist but are uncommitted:
  - `CLAUDE.md`
  - `docs/design/2026-11-16-design.md`
  - `docs/plans/2026-12-05-ai-python-optimizer.md`
  - this file
- Empty leftover folders `core/` and `problems/` can be deleted; the new layout doesn't use them.
- No code has been written.
- Tools on Talha's laptop (Windows 11): Python 3.14, g++ 14.2 (MSYS2), CMake 4.2, ffmpeg.
- Virne requires Python 3.12 or newer and lists 3.12 and 3.13. Windows support is unconfirmed. Try Python 3.12 on Windows, and fall back to Google Colab if it isn't running by the end of 6 Dec.
- Chip prices go in `ai/data/chips.txt` from the shop receipt. Ask Talha for them; don't invent prices.

### Your first job
Do **Tasks 0, 1 and 2** of the plan, in order: repo setup and CI, data types and file formats, netlist and chip cost. They block Usama and Abdul, so finish them today.
- Follow each task's steps exactly: write the failing test, run it, implement, run it, commit.
- Ask Talha before the first commit and before pushing, since the repo has no history yet. Then commit after each task.
- After Task 2, summarize what exists, so Talha can tell Usama and Abdul to start Tasks 3–6.

### Dates to protect

| Date | Milestone |
|---|---|
| Wed 9 Dec | Python solves and verifies all 10 circuits with simple stages |
| Sat 12 Dec | Every algorithm done in Python. If not, Talha decides that day what to do. |
| Sun 13 Dec, evening | AI code freeze |
| Tue 15 Dec | AI submitted |
| 14 Dec | Write the C++ port plan |
| By 13 Dec | Write the CN plan |

### How Talha wants to work
- Explain your decisions briefly: what you chose, and why. He has to defend every line in a viva.
- Keep code easy to read. A clear solution beats a clever one.
- Follow the comment rules in `CLAUDE.md` exactly. They are strict, and they apply to every comment you write.
- Report honestly. If a test fails or a target in the plan isn't met (for example, the genetic method not finding the 2-chip full adder), say so plainly.

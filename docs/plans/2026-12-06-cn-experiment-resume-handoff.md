# Handoff: finish the CN final experiment

Written 6 Dec 2026. Read `CLAUDE.md` and `docs/plans/2026-12-06-cn-virne-solver.md` first.

## Where things stand

- The final CN experiment ran in the checkout `C:\hamza\talha\aiproject-cn` (now on `main` like everything else, all three projects live on one branch), started as a detached process with:

  ```
  cd C:\hamza\talha\aiproject-cn\cn
  .venv\Scripts\python.exe experiments\run.py --jobs 4 --out results\final
  ```

  Defaults: 5 seeds, 1000 requests, 7 solvers on Waxman 100 and GEANT, plus the load sweep at rates 0.06 and 0.08 for `nrm_rank`, `ts_meta` and `csp_tabu` on Waxman. 100 runs in all.
- **It was killed at about 15:36 on 6 Dec with 92 of 100 runs saved.** The parent and all four workers stopped within seconds of each other, mid-run, with nothing in `results/final_run.err`. Most likely the Claude Code session that launched it restarted and took its process tree with it. Nothing in our code failed.
- Saved: `cn/results/final/results.csv` has the header plus 92 rows. Log: `cn/results/final_run.log`.
- **Missing, all `csp_tabu`, group `load`, topology `waxman100`:**
  - rate 0.06, seeds 2, 3, 4
  - rate 0.08, seeds 0, 1, 2, 3, 4
- Their half-written folders are in `cn/results/final/work/` and `cn/results/final/virne/csp_tabu/load-waxman100-r0.06-s2` and so on. They can be deleted before rerunning.
- Speed: `csp_tabu` at rate 0.06 takes 1 to 3.5 s per request, so a 1000-request run takes 35 to 45 minutes. Rate 0.08 is heavier, so expect the same or a bit more.

## Do not rerun run.py as it is

`experiments/run.py` opens `results.csv` with `"w"` at the start, which wipes the 92 rows. Also, the load sweep always adds `LOAD_SOLVERS` (`nrm_rank`, `ts_meta`, `csp_tabu`) whatever `--solvers` says.

## Plan

1. Work in `C:\hamza\talha\aiproject-cn`, which has the Python 3.12 venv in `cn/.venv`. Write a test first, then add `--resume` to `run.py`:
   - Read the existing `results.csv`, and build the set of `(group, solver, topology, rate, seed)` keys for rows that have no `note` and a value in `acceptance_rate`.
   - Skip those tasks, do not rewrite the header, and append new rows.
   - With `--resume`, apply `--solvers` to the load sweep too, or just rely on the skip, since everything else is already saved.
   - Commit, for example `feat(cn): resume an interrupted experiment`.
2. Ask the user before starting it, and give the upper bound: 8 runs at 4 at a time is two rounds of up to about 50 minutes, so **at most 2 hours**. The user's standing rule: no test or long run without approval and a time bound.
3. Start it so a session restart cannot kill it, as a one-off Windows scheduled task:

   ```
   schtasks /Create /TN cn-resume /SC ONCE /ST 00:00 /F /TR "cmd /c cd /d C:\hamza\talha\aiproject-cn\cn && .venv\Scripts\python.exe experiments\run.py --jobs 4 --out results\final --resume >> results\final_run.log 2>> results\final_run.err"
   schtasks /Run /TN cn-resume
   ```

   Check that it runs: the log gets new `[k/8 ...]` lines. Delete the task afterwards with `schtasks /Delete /TN cn-resume /F`.
4. When all 100 rows are in, run the charts:

   ```
   cd C:\hamza\talha\aiproject-cn\cn
   .venv\Scripts\python.exe experiments\plots.py --dir results\final
   ```

   This writes `acceptance.png`, `r2c.png`, `time.png`, `load.png` and `table.md`.
5. Commit only `results/final/results.csv`, the four PNGs and `table.md` with `git add -f`. Never commit `work/` or `virne/`. Example message: `feat(cn): final experiment results`. Push to `main`, and check that CI stays green.
6. Put the table and the main numbers in the CN report: acceptance and long-term revenue to cost for each solver and topology, and the load sweep.
7. VNE Studio (`cn/studio`, already on `main`) shows these results in its Results view once they are committed.

## Numbers seen so far, for a sanity check

| Solver | Waxman acceptance | GEANT acceptance | Notes |
|---|---|---|---|
| nrm_rank | about 0.87 to 0.90 | about 0.275 | fast, about 34 s per 1000 requests |
| grc_rank | about 0.872 | about 0.266 | |
| ts_meta | about 0.978 at rate 0.04 | | about 380 s per 1000 requests |
| csp_tabu | 0.901 and 0.898 at rate 0.06 | | revenue to cost about 0.82, best of all |

## Rules to keep

- Commits and PRs go through the user's own account. No AI attribution, no `Co-Authored-By` trailer. Never use em dashes. Short commit messages.
- Comment rules from `CLAUDE.md`: one line, a capital first letter, only commas as punctuation.
- Ask before running any test or long run, with an upper bound on its time.

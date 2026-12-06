# Changes to Virne

This folder is a copy of Virne, used for our Computer Networks course project.

- Upstream: https://github.com/GeminiLight/virne
- Commit: `cbd19aa` (19 Sep 2026)
- Licence: Apache-2.0, see `LICENSE` in this folder
- Authors: Tianfu Wang and the Virne contributors (GeminiLight), from the paper *Virne: A Comprehensive Benchmark for RL-based Network Resource Allocation in NFV*, arXiv 2507.19234

Everything here is unchanged from upstream except the files listed below. Every changed or added file also says so in its first lines.

## Files we added or changed

| File | Change |
|---|---|
| `virne/solver/heuristic/csp_tabu.py` | New. Our `csp_only`, `bt_only` and `csp_tabu` solvers, with an optional search trace for VNE Studio |
| `virne/solver/heuristic/__init__.py` | Imports the three new solvers so they register |
| `tests/solver/test_csp_tabu.py` | New. Tests for the three solvers and their trace |

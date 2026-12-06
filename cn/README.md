# CN project: a constraint search solver inside Virne

We add two solvers to [Virne](https://github.com/GeminiLight/virne), a benchmark for virtual network embedding:

- `csp_only` places virtual nodes by backtracking with MRV and forward checking on link bandwidth.
- `csp_tabu` improves that placement with tabu search on the embedding cost.
- `bt_only` is the same backtracking without forward checking, used as an ablation.

`virne/` is a copy of Virne at commit `cbd19aa`, under its Apache-2.0 licence. `virne/CHANGES.md` lists every file we changed. All credit for Virne goes to its authors.

## Install

Virne needs Python 3.12 or 3.13. Hydra, which Virne uses for its command line, does not start on Python 3.14.

```bash
cd cn
python3.12 -m venv .venv
.venv/bin/pip install -e ./virne pytest     # on Windows use .venv\Scripts\pip
```

On Windows without Python 3.12, [uv](https://docs.astral.sh/uv/) can fetch one: `uv venv --python 3.12 .venv`, then `uv pip install --python .venv/Scripts/python.exe -e ./virne pytest`.

## Run one experiment

```bash
virne solver.solver_name=csp_tabu v_sim_setting.num_v_nets=1000 training.use_cuda=false "logger.backends=[console]"
```

The summary is written under `results/virne/<solver>/`.

## Test

```bash
pytest tests virne/tests/solver/test_csp_tabu.py -q
```

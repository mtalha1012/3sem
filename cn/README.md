# CN project: a constraint search solver inside Virne

We add two solvers to [Virne](https://github.com/GeminiLight/virne), a benchmark for virtual network embedding:

- `csp_only` places virtual nodes by backtracking with MRV and forward checking on link bandwidth.
- `csp_tabu` improves that placement with tabu search on the embedding cost.
- `bt_only` is the same backtracking without forward checking, used as an ablation.

`virne/` is a copy of Virne at commit `cbd19aa`, under its Apache-2.0 licence. `virne/CHANGES.md` lists every file we changed. All credit for Virne goes to its authors.

## Quick start

You need Git, any Python 3.9 or newer, and internet for the first run. From the repo folder:

```bash
python cn/start.py     # on Mac and Linux use python3
```

The first run fetches Python 3.12 and installs everything in `cn/.venv`, which took about 8 minutes in our test and uses about 1 GB. It then opens VNE Studio at `http://127.0.0.1:8766/`. Later runs skip the setup, start in under a minute and work offline. The studio options below work here too, for example `python cn/start.py --port 8800`. Press Ctrl C to stop.

## Install by hand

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

## VNE Studio, the demo page

```bash
cd cn
.venv/bin/python -m studio                 # on Windows use .venv\Scripts\python -m studio
```

It loads Virne, builds the network and opens `http://127.0.0.1:8766/` in the browser. Everything runs on this computer and works offline. Options: `--port 8800`, `--no-browser`, and `--results <folder>` to show charts from a folder other than `results/final`.

- **Map**: the physical network, Waxman 100 from its generated positions or GEANT from its coordinates. A darker node has less free CPU, a thinner link less free bandwidth. Scroll to zoom, drag to pan, hover for the numbers.
- **Request and solvers**: make a request from Virne's generator with a seed, then solve it with two solvers at once. The map shows the chosen answer in amber, the inspector compares cost, revenue, revenue to cost and time. Deploy fills the network, so later requests get harder. A deployed request can be released again.
- **How CSP found it**: steps through our search, the MRV choice, each value tried, the domains forward checking prunes, backtracks and routing failures, then every tabu step with the cost curve. Our solvers record these steps only when the studio asks for a trace, so experiment runs are unchanged.
- **Simulation**: a short online run, 100 to 300 requests, through Virne's own environment, with live acceptance and revenue to cost charts for one or two solvers on the same requests.
- **Results**: the saved charts and table from `results/final`.

Keys: 1 to 4 switch views, N makes a request, Ctrl Enter solves, D deploys, F fits the map, arrows and space step through the search.

## Test

```bash
pytest tests virne/tests/solver/test_csp_tabu.py -q    # tests/test_studio.py covers the studio
```

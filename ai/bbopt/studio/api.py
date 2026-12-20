import json
import time
from pathlib import Path
from urllib.parse import parse_qsl, urlsplit

from ..build import Build, build_circuit, stats_text
from ..catalog import DEFAULT_CHIPS, parse_catalog
from ..guide import guide_text
from ..minimize import canonical_circuit, formula_circuit, prime_implicants, sop_circuit, sop_terms
from ..model import Catalog, Circuit, Spec
from ..netlist import chip_bill, chip_cost, prune, signal_mask, signal_values
from ..place import BoardFullError, swap_pins
from ..spec_io import parse_spec
from ..svg import svg_text
from ..truth import rows_of
from ..wire import signal_names, wire_length

ENGINE = "python"
GATES = ["best", "sop", "canonical", "formula", "astar", "ucs", "greedy", "cgp"]
IMPROVE = ["none", "hc", "sa", "tabu"]
MODES = ["price", "expected"]
# The ten test circuits in the order of the proposal
LIBRARY = ["half_adder", "full_adder", "half_subtractor", "comparator_2bit", "decoder_2to4", "mux_2to1",
           "majority_3", "parity_even_4", "dice", "gray_to_binary"]
CIRCUITS = DEFAULT_CHIPS.parent / "circuits"
CACHE = Path(__file__).resolve().parent / "cache"
DEFAULT_CATALOG_TEXT = DEFAULT_CHIPS.read_text(encoding="utf-8")
# A line with only this word starts a chip file inside a request body
CATALOG_MARK = "@catalog"
# Most points kept from a long cost curve, enough for a chart
MAX_POINTS = 400


# Evenly spaced points of a long curve, always keeping the first and the last
def thin(values: list[float]) -> list[float]:
    n = len(values)
    if n <= MAX_POINTS:
        return list(values)
    return [values[k * (n - 1) // (MAX_POINTS - 1)] for k in range(MAX_POINTS)]


# Read the solve options from the query string, with the command line defaults
def read_options(query: dict) -> dict:
    gates = query.get("gates", "best")
    if gates not in GATES:
        raise ValueError(f"unknown gate method {gates}")
    improve = query.get("improve") or ("tabu" if gates == "best" else "none")
    if improve not in IMPROVE:
        raise ValueError(f"unknown improvement method {improve}")
    mode = query.get("mode", "price")
    if mode not in MODES:
        raise ValueError(f"unknown cost mode {mode}")
    try:
        seconds = float(query.get("time", "20"))
        seed = int(query.get("seed", "0"))
    except ValueError:
        raise ValueError("time must be a number and seed a whole number") from None
    if not 0 < seconds <= 600:
        raise ValueError("time must be between 0 and 600 seconds")
    return {"gates": gates, "improve": improve, "mode": mode, "morph": query.get("morph", "1") != "0",
            "strip_aware": query.get("strip", "1") != "0", "time": seconds, "seed": seed}


# Split a request body into the circuit file and an optional chip file
def split_body(body: str) -> tuple[str, str | None]:
    lines = body.splitlines(keepends=True)
    for k, line in enumerate(lines):
        if line.strip() == CATALOG_MARK:
            return "".join(lines[:k]), "".join(lines[k + 1:])
    return body, None


# A spec as plain lists and dicts
def spec_json(spec: Spec) -> dict:
    return {"name": spec.name, "inputs": list(spec.inputs), "outputs": list(spec.outputs),
            "on": {o: rows_of(spec.on[o]) for o in spec.outputs},
            "dc": {o: rows_of(spec.dc[o]) for o in spec.outputs},
            "exprs": dict(spec.exprs)}


# Every prime implicant and the chosen cover of each output, for the K maps
def minimize_json(spec: Spec) -> dict:
    out = {}
    for o in spec.outputs:
        primes = prime_implicants(spec.n, spec.on[o], spec.dc[o])
        cover = sop_terms(spec.n, spec.on[o], spec.dc[o])
        out[o] = {"primes": [list(p) for p in primes], "cover": [list(p) for p in cover]}
    return out


# Every chip type with its slots and every wire price
def catalog_json(cat: Catalog) -> dict:
    chips = [{"part": c.part, "kind": c.kind, "price": c.price, "p_fail": c.p_fail,
              "slots": [{"inputs": list(s.inputs), "output": s.output} for s in c.slots]}
             for c in cat.chips.values()]
    w = cat.wire
    wire = {"price_per_wire": w.price_per_wire, "price_per_hole": w.price_per_hole, "p_fail": w.p_fail,
            "repair_cost": w.repair_cost}
    return {"chips": chips, "wire": wire}


# Pick the logic circuit for one gate method, like the command line does
def choose_circuit(spec: Spec, cat: Catalog, opts: dict, trace: dict) -> tuple[Circuit, bool]:
    gates = opts["gates"]
    if gates == "sop":
        return sop_circuit(spec), False
    if gates == "canonical":
        return canonical_circuit(spec), False
    if gates == "formula":
        return formula_circuit(spec), False
    if gates == "cgp":
        from ..cgp import cgp_optimize
        best, history = cgp_optimize(spec, cat, sop_circuit(spec), time_limit=opts["time"],
                                     rng_seed=opts["seed"], morph=opts["morph"])
        trace["cgp_history"] = history["best_cost"]
        return best, False
    from ..synth import synthesize
    r = synthesize(spec, cat, strategy=gates, time_limit=opts["time"], morph=opts["morph"])
    trace["astar"] = {**r.stats, "proven": r.proven}
    if r.circuits:
        return r.circuits[0], r.proven and gates != "greedy"
    trace["note"] = f"{gates} found no circuit in time, so the SOP circuit was used"
    return sop_circuit(spec), False


# Solve one circuit and return the build with its search trace
def run_solve(spec: Spec, cat: Catalog, opts: dict) -> tuple[Build, dict]:
    trace: dict = {}
    if opts["gates"] == "best":
        from ..optimize import solve
        b = solve(spec, cat, time_limit=opts["time"], mode=opts["mode"], morph=opts["morph"],
                  strip_aware=opts["strip_aware"], improve=opts["improve"], seed=opts["seed"], trace=trace)
        return b, trace
    c, proven = choose_circuit(spec, cat, opts, trace)
    b = build_circuit(c, spec, cat, morph=opts["morph"], strip_aware=opts["strip_aware"],
                      improve=opts["improve"], mode=opts["mode"], seed=opts["seed"])
    b.proven_cheapest = proven and opts["mode"] == "price"
    pruned = prune(c)
    trace["candidates"] = [{"sources": [opts["gates"]], "gates": len(pruned.gates),
                            "bill": chip_bill(pruned.gates, cat, opts["morph"]),
                            "chip_cost": chip_cost(pruned.gates, cat, opts["morph"]),
                            "outcome": "best" if b.verified else "failed"}]
    return b, trace


# The chips on the board as a parts bill
def bill_json(b: Build, cat: Catalog) -> list[dict]:
    counts: dict[str, int] = {}
    for chip in b.placement.chips:
        counts[chip.part] = counts.get(chip.part, 0) + 1
    return [{"part": part, "kind": cat.chips[part].kind, "count": n, "price": cat.chips[part].price}
            for part, n in sorted(counts.items())]


# Everything the page needs to draw and explain one build
def result_json(b: Build, cat: Catalog, opts: dict, trace: dict, seconds: float) -> dict:
    c, p, w, spec = b.circuit, b.placement, b.wiring, b.spec
    names = signal_names(c, spec)
    values = signal_values(c, spec.n)
    signals = [{"id": sid, "name": names[sid], "mask": format(signal_mask(values, sid, spec.n), "x")}
               for sid in range(c.n_inputs + len(c.gates))]
    slots = []
    for gi in range(len(c.gates)):
        ci, si = p.slot_of[gi]
        slot = cat.chips[p.chips[ci].part].slots[si]
        slots.append({"gate": gi, "chip": ci, "slot": si, "morphed": gi in p.morphed,
                      "inputs": list(swap_pins(slot.inputs, gi in p.swapped)) if len(slot.inputs) == 2
                      else list(slot.inputs), "output": slot.output})
    io = [{"name": n, "kind": "switch", "hole": list(w.io_hole[n])} for n in spec.inputs]
    io += [{"name": n, "kind": "led", "hole": list(w.io_hole[n])} for n in spec.outputs]
    wires = [{"net": x.net, "a": list(x.a), "b": list(x.b), "path": [list(h) for h in x.path],
              "length": wire_length(x)} for x in w.wires]
    return {
        "engine": ENGINE,
        "seconds": round(seconds, 4),
        "options": opts,
        "spec": spec_json(spec),
        "minimize": minimize_json(spec),
        "verified": b.verified,
        "proven": b.proven_cheapest,
        "problems": list(b.problems),
        "cost": {"chips": b.cost.chips, "wires": b.cost.wires, "risk": b.cost.risk, "total": b.cost.total},
        "bill": bill_json(b, cat),
        "circuit": {"n_inputs": c.n_inputs, "gates": [{"kind": g.kind, "a": g.a, "b": g.b} for g in c.gates],
                    "outputs": dict(c.outputs)},
        "signals": signals,
        "chips": [{"part": ch.part, "kind": cat.chips[ch.part].kind, "col": ch.col} for ch in p.chips],
        "slots": slots,
        "io": io,
        "wires": wires,
        "stats": dict(b.stats),
        "history": thin(b.history),
        "trace": {**trace, "cgp_history": thin(trace["cgp_history"])} if "cgp_history" in trace else trace,
        "files": {"guide.txt": guide_text(b), "board.svg": svg_text(b), "stats.txt": stats_text(b)},
    }


# Read a request body into a spec and a catalog, either may raise ValueError
def read_body(body: str) -> tuple[Spec, Catalog]:
    circuit, catalog = split_body(body)
    spec = parse_spec(circuit)
    cat = parse_catalog(catalog, "the chip prices") if catalog is not None else parse_catalog(DEFAULT_CATALOG_TEXT)
    return spec, cat


# Answer a solve request
def solve_route(query: dict, body: str) -> tuple[int, dict]:
    try:
        opts = read_options(query)
        spec, cat = read_body(body)
    except ValueError as err:
        return 400, {"error": str(err)}
    began = time.perf_counter()
    try:
        b, trace = run_solve(spec, cat, opts)
    except BoardFullError as err:
        return 422, {"error": f"{spec.name} does not fit on one board, {err}"}
    return 200, result_json(b, cat, opts, trace, time.perf_counter() - began)


# The ten test circuits with their file text and spec
def library_json() -> list[dict]:
    items = []
    for name in LIBRARY:
        text = (CIRCUITS / f"{name}.txt").read_text(encoding="utf-8")
        first = text.splitlines()[0] if text else ""
        title = first[2:] if first.startswith("# ") else name
        items.append({"id": name, "title": title, "text": text, "spec": spec_json(parse_spec(text)),
                      "cached": (CACHE / f"{name}.json").exists()})
    return items


# Answer one request, returning the status and the JSON body
def handle(method: str, target: str, body: str) -> tuple[int, object]:
    url = urlsplit(target)
    query = dict(parse_qsl(url.query))
    route = (method, url.path)
    if route == ("GET", "/api/info"):
        info = {"engine": ENGINE, "limits": {"inputs": 6, "outputs": 8},
                **catalog_json(parse_catalog(DEFAULT_CATALOG_TEXT)), "catalog_text": DEFAULT_CATALOG_TEXT,
                "gates": GATES, "improve": IMPROVE, "modes": MODES}
        return 200, info
    if route == ("GET", "/api/progress"):
        from ..optimize import PROGRESS
        return 200, dict(PROGRESS)
    if route == ("GET", "/api/library"):
        return 200, library_json()
    if route == ("GET", "/api/cached"):
        name = query.get("id", "")
        path = CACHE / f"{name}.json"
        if name not in LIBRARY or not path.exists():
            return 404, {"error": f"no saved build for {name}"}
        return 200, json.loads(path.read_text(encoding="utf-8"))
    if route == ("POST", "/api/parse"):
        try:
            spec = parse_spec(split_body(body)[0])
        except ValueError as err:
            return 400, {"error": str(err)}
        return 200, {"spec": spec_json(spec), "minimize": minimize_json(spec)}
    if route == ("POST", "/api/solve"):
        return solve_route(query, body)
    return 404, {"error": f"nothing at {method} {url.path}"}


# Solve every library circuit with the default options and save the results for the page
def precompute(seconds: float = 60.0) -> None:
    CACHE.mkdir(exist_ok=True)
    for name in LIBRARY:
        text = (CIRCUITS / f"{name}.txt").read_text(encoding="utf-8")
        status, data = solve_route({"time": str(seconds)}, text)
        if status != 200:
            print(f"{name}: {data['error']}")
            continue
        (CACHE / f"{name}.json").write_text(json.dumps(data), encoding="utf-8")
        print(f"{name}: {len(data['chips'])} chips, {data['cost']['total']:.2f} PKR, {data['seconds']:.1f} s")

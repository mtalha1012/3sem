import argparse
import sys
from pathlib import Path

from .build import IMPROVE_METHODS, Build, build_circuit, write_stats
from .catalog import DEFAULT_CHIPS, load_catalog
from .guide import write_guide
from .minimize import canonical_circuit, formula_circuit, sop_circuit
from .model import Catalog, Circuit, Spec
from .place import BoardFullError
from .spec_io import load_spec
from .svg import write_svg

GATE_METHODS = ("sop", "canonical", "formula", "astar", "ucs", "greedy", "cgp", "best")


# Read the command line
def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(prog="bbopt", description="Find the cheapest verified breadboard build")
    sub = parser.add_subparsers(dest="command", required=True)
    solve = sub.add_parser("solve", help="solve one circuit file")
    solve.add_argument("circuit", type=Path)
    solve.add_argument("--out", type=Path, default=Path("out"))
    solve.add_argument("--mode", choices=("price", "expected"), default="price")
    solve.add_argument("--no-morph", action="store_true")
    solve.add_argument("--no-strip-aware", action="store_true")
    solve.add_argument("--gates", choices=GATE_METHODS, default="best")
    solve.add_argument("--improve", choices=IMPROVE_METHODS, default=None,
                       help="wire improvement, default tabu for best and none otherwise")
    solve.add_argument("--time", type=float, default=60.0, help="time limit in seconds for the search")
    solve.add_argument("--seed", type=int, default=0)
    solve.add_argument("--catalog", type=Path, default=DEFAULT_CHIPS)
    studio = sub.add_parser("studio", help="open Breadboard Studio, the GUI, in the browser")
    studio.add_argument("--port", type=int, default=8765)
    studio.add_argument("--no-browser", action="store_true", help="start the server without opening the page")
    studio.add_argument("--precompute", action="store_true", help="save the best build of every library circuit")
    studio.add_argument("--time", type=float, default=60.0, help="search time per circuit for --precompute")
    return parser.parse_args(argv)


# Pick the logic circuit for one gate method, and say if its chip cost is proven lowest
def choose_circuit(spec: Spec, cat: Catalog, method: str, args: argparse.Namespace) -> tuple[Circuit, bool]:
    morph = not args.no_morph
    if method == "sop":
        return sop_circuit(spec), False
    if method == "canonical":
        return canonical_circuit(spec), False
    if method == "formula":
        return formula_circuit(spec), False
    if method in ("astar", "ucs", "greedy"):
        from .synth import synthesize
        r = synthesize(spec, cat, strategy=method, time_limit=args.time, morph=morph)
        if r.circuits:
            return r.circuits[0], r.proven and method != "greedy"
        print(f"{method} found no circuit in time, using the SOP circuit", file=sys.stderr)
        return sop_circuit(spec), False
    if method == "cgp":
        from .cgp import cgp_optimize
        best, _ = cgp_optimize(spec, cat, sop_circuit(spec), time_limit=args.time, rng_seed=args.seed, morph=morph)
        return best, False
    raise ValueError(f"unknown gate method {method}")


# Solve one circuit with the chosen options
def run_solve(spec: Spec, cat: Catalog, args: argparse.Namespace) -> Build:
    morph = not args.no_morph
    strip_aware = not args.no_strip_aware
    if args.gates == "best":
        from .optimize import solve
        improve = args.improve or "tabu"
        return solve(spec, cat, time_limit=args.time, mode=args.mode, morph=morph,
                     strip_aware=strip_aware, improve=improve, seed=args.seed)
    circuit, proven = choose_circuit(spec, cat, args.gates, args)
    b = build_circuit(circuit, spec, cat, morph=morph, strip_aware=strip_aware,
                      improve=args.improve or "none", mode=args.mode, seed=args.seed)
    b.proven_cheapest = proven and args.mode == "price"
    return b


# Start the GUI, or save the library builds it shows
def run_studio(args: argparse.Namespace) -> int:
    if args.precompute:
        from .studio.api import precompute
        precompute(args.time)
        return 0
    from .studio.server import serve
    serve(args.port, not args.no_browser)
    return 0


# Run the command and return the exit code
def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    if args.command == "studio":
        return run_studio(args)
    try:
        spec = load_spec(args.circuit)
        cat = load_catalog(args.catalog)
    except (OSError, ValueError) as err:
        print(f"bad input: {err}", file=sys.stderr)
        return 2
    try:
        b = run_solve(spec, cat, args)
    except BoardFullError as err:
        print(f"cannot build {spec.name}: {err}", file=sys.stderr)
        return 1
    args.out.mkdir(parents=True, exist_ok=True)
    write_guide(b, args.out / "guide.txt")
    write_svg(b, args.out / "board.svg")
    write_stats(b, args.out / "stats.txt")
    status = "verified" if b.verified else "NOT verified"
    proven = ", chip cost proven lowest" if b.proven_cheapest else ""
    print(f"{spec.name}: {len(b.placement.chips)} chips, {len(b.wiring.wires)} wires, "
          f"{b.cost.total:.2f} PKR, {status}{proven}")
    print(f"wrote guide.txt, board.svg and stats.txt to {args.out}")
    for problem in b.problems:
        print(f"problem: {problem}")
    return 0 if b.verified else 1


if __name__ == "__main__":
    sys.exit(main())

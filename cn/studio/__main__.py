import argparse
from pathlib import Path

from . import api
from .server import serve


# Read the command line and start VNE Studio
def main():
    parser = argparse.ArgumentParser(prog="python -m studio", description="VNE Studio, the demo page for the CN project")
    parser.add_argument("--port", type=int, default=8766)
    parser.add_argument("--no-browser", action="store_true", help="do not open the page in the browser")
    parser.add_argument("--results", type=Path, default=api.RESULTS_DIR, help="folder with the saved charts and table")
    args = parser.parse_args()
    api.RESULTS_DIR = args.results.resolve()
    # Build the network now so the first page load is quick
    print("Loading Virne and the network", flush=True)
    api.studio()
    serve(port=args.port, open_browser=not args.no_browser)


if __name__ == "__main__":
    main()

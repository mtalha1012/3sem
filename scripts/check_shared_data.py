import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


# List every file under a folder as paths relative to it
def files_under(folder):
    return sorted(p.relative_to(folder) for p in folder.rglob("*") if p.is_file())


# Compare ai data with dsa data byte for byte and exit 1 on any difference
def main():
    ai = ROOT / "ai" / "data"
    dsa = ROOT / "dsa" / "data"
    problems = []
    ai_files = files_under(ai)
    dsa_files = files_under(dsa)
    for rel in sorted(set(ai_files) | set(dsa_files)):
        if rel not in ai_files or rel not in dsa_files:
            problems.append(f"{rel} is only in one of the two data folders")
        elif (ai / rel).read_bytes() != (dsa / rel).read_bytes():
            problems.append(f"{rel} differs between ai and dsa")
    for line in problems:
        print(line)
    print("data folders match" if not problems else f"{len(problems)} problems")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()

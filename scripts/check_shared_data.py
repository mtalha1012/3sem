import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# Folders that must hold the same files, the cache of saved builds differs per engine
PAIRS = [
    ("ai/data", "dsa/data", None),
    ("ai/bbopt/studio/static", "dsa/ui", "cache"),
]


# List every file under a folder as paths relative to it, leaving out one sub folder
def files_under(folder, skip):
    files = []
    for p in folder.rglob("*"):
        rel = p.relative_to(folder)
        if p.is_file() and (skip is None or rel.parts[0] != skip):
            files.append(rel)
    return sorted(files)


# File bytes with Windows line ends turned into plain ones, so a checkout on any system compares equal
def content(path):
    return path.read_bytes().replace(b"\r\n", b"\n")


# Compare each pair of folders file for file and exit 1 on any difference
def main():
    problems = []
    for left_name, right_name, skip in PAIRS:
        left = ROOT / left_name
        right = ROOT / right_name
        left_files = files_under(left, skip)
        right_files = files_under(right, skip)
        for rel in sorted(set(left_files) | set(right_files)):
            if rel not in left_files or rel not in right_files:
                problems.append(f"{rel} is only in one of {left_name} and {right_name}")
            elif content(left / rel) != content(right / rel):
                problems.append(f"{rel} differs between {left_name} and {right_name}")
    for line in problems:
        print(line)
    print("shared folders match" if not problems else f"{len(problems)} problems")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()

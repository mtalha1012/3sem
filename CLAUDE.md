# Project rules

Three course projects in one repo. Read these before writing any code.

- Requirements, design and tests: `docs/SRS.md`
- Build plan for the AI project: `docs/plans/2026-12-05-ai-python-optimizer.md`
- Handoff with full context: `docs/HANDOFF.md`

## Folders

- `ai/`: Python breadboard optimizer, for the AI course (due 15 Dec 2026)
- `dsa/`: the same optimizer in C++, for the DSA course (due 23 Dec 2026)
- `cn/`: our solver inside a copy of Virne, for the CN course (due 23 Dec 2026)

Each folder is submitted on its own, so it must never import or include anything from another folder.

## Code style

- Write easy, simple code that a second-year student can read and explain in a viva.
- Prefer clear names and short functions over clever tricks.
- `dsa/` uses no STL containers. Use our own containers in `dsa/ds/`. `std::string` and file streams are allowed.
- `ai/` uses only the Python standard library, except matplotlib in `ai/experiments/`.

## Comment rules (strict)

1. Every comment starts with a capital letter.
2. The only punctuation allowed in a comment is a comma, and only when needed. No colons, semicolons, full stops, dashes, brackets or quotes.
3. Keep comments short, in simple English, and on a single line.
4. Every line holds exactly one thing, either a comment or code. Never put a comment at the end of a code line.
5. In Python, use `#` comment lines above a function instead of docstrings.

Right:

```python
# Count how many chips of each type we must buy
def chip_bill(gates, cat, morph=True):
    # Start with an empty bill
    bill = {}
    # Each chip holds four gates of one kind
    for kind, count in count_kinds(gates).items():
        bill[kind] = (count + 3) // 4
    return bill
```

```cpp
// Join the two sets that hold a and b
bool DSU::unite(int a, int b) {
    // Find the leader of each set
    int ra = find(a);
    int rb = find(b);
    // They are already in the same set
    if (ra == rb) {
        return false;
    }
    // Hang the smaller set under the bigger one
    if (size[ra] < size[rb]) {
        swap(ra, rb);
    }
    parent[rb] = ra;
    size[ra] += size[rb];
    return true;
}
```

Wrong:

```python
bill = {}  # start with an empty bill
# Note: each chip holds 4 gates; round up.
"""Count chips (morph = NOT on spare slots)."""
```

## Workflow

- Work on a short branch, open a pull request, and get one review. `main` must always pass CI.
- Write the test first, watch it fail, then write the code.
- Commit messages look like `feat(ai): placement CSP`.

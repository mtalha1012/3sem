from .model import CONST0, CONST1, Circuit, Spec
from .netlist import Builder
from .spec_io import CircuitParser, tokenize
from .truth import popcount, rows_of

# An implicant is a value and a dash mask
# Dash bits are the inputs the term does not care about, and they are always 0 in the value
Implicant = tuple[int, int]


# Rows covered by one implicant
def covered_rows(imp: Implicant, n: int) -> list[int]:
    value, dash = imp
    return [row for row in range(1 << n) if row & ~dash == value]


# Number of literals in a term
def literal_count(imp: Implicant, n: int) -> int:
    return n - popcount(imp[1])


# Quine McCluskey, find every prime implicant of the function
def prime_implicants(n: int, on: int, dc: int) -> list[Implicant]:
    # Start with one implicant per row that is 1 or dont care
    current = {(row, 0) for row in rows_of(on | dc)}
    primes = set()
    while current:
        # Group the implicants by how many 1 bits they have
        groups: dict[int, list[Implicant]] = {}
        for imp in current:
            groups.setdefault(popcount(imp[0]), []).append(imp)
        merged = set()
        used = set()
        # Combine neighbours that have the same dashes and differ in one bit
        for ones, group in groups.items():
            for a in group:
                for b in groups.get(ones + 1, []):
                    if a[1] != b[1]:
                        continue
                    diff = a[0] ^ b[0]
                    if popcount(diff) == 1:
                        merged.add((a[0], a[1] | diff))
                        used.add(a)
                        used.add(b)
        # Anything that could not be combined is prime
        primes |= current - used
        current = merged
    # Keep only primes that cover at least one row that must be 1
    useful = [p for p in primes if any(on >> r & 1 for r in covered_rows(p, n))]
    return sorted(useful)


# Sort key that prefers fewer terms, then fewer literals, then a fixed order
def cover_key(cover: list[Implicant], n: int) -> tuple:
    return (len(cover), sum(literal_count(p, n) for p in cover), sorted(cover))


# Petrick method, pick the smallest set of primes that covers every 1 row
def petrick(n: int, on: int, primes: list[Implicant]) -> list[Implicant]:
    rows = rows_of(on)
    if not rows:
        return []
    # For each row, the primes that cover it
    covers = {}
    for row in rows:
        covers[row] = frozenset(i for i, p in enumerate(primes) if row & ~p[1] == p[0])
        if not covers[row]:
            raise ValueError(f"row {row} is not covered by any prime")
    # A prime is essential when it is the only one covering some row
    chosen = set()
    for row in rows:
        if len(covers[row]) == 1:
            chosen |= covers[row]
    left = [row for row in rows if not covers[row] & chosen]
    # Multiply out the remaining clauses, each product is a set of primes
    products = {frozenset()}
    for row in left:
        clause = covers[row]
        new_products = set()
        for prod in products:
            if prod & clause:
                new_products.add(prod)
            else:
                for i in clause:
                    new_products.add(prod | {i})
        # Drop any product that contains a smaller product
        products = {p for p in new_products if not any(q < p for q in new_products)}
    # Pick the best product
    best = None
    for prod in products:
        cover = sorted(primes[i] for i in chosen | prod)
        if best is None or cover_key(cover, n) < cover_key(best, n):
            best = cover
    return best


# Minimal sum of products terms for one output
def sop_terms(n: int, on: int, dc: int) -> list[Implicant]:
    return petrick(n, on, prime_implicants(n, on, dc))


# Signal for one literal, the input itself or its NOT
def literal(b: Builder, i: int, positive: bool) -> int:
    if positive:
        return i
    return b.gate("NOT", i)


# Build a chain of two input gates of one kind over the signals
def chain(b: Builder, kind: str, signals: list[int]) -> int:
    result = signals[0]
    for sid in signals[1:]:
        result = b.gate(kind, result, sid)
    return result


# Build one term as an AND chain of its literals
def term_signal(b: Builder, n: int, imp: Implicant) -> int:
    value, dash = imp
    lits = []
    for i in range(n):
        bit = 1 << (n - 1 - i)
        if not dash & bit:
            lits.append(literal(b, i, bool(value & bit)))
    return chain(b, "AND", lits)


# Build an output from its terms, or give a constant
def output_signal(b: Builder, n: int, terms: list[Implicant]) -> int:
    if not terms:
        return CONST0
    # One term with every input dashed is always 1
    if terms == [(0, (1 << n) - 1)]:
        return CONST1
    return chain(b, "OR", [term_signal(b, n, t) for t in terms])


# Minimized AND OR NOT circuit made of two input gates
def sop_circuit(spec: Spec) -> Circuit:
    b = Builder(spec.n)
    outputs = {}
    for out in spec.outputs:
        terms = sop_terms(spec.n, spec.on[out], spec.dc[out])
        outputs[out] = output_signal(b, spec.n, terms)
    return b.circuit(outputs)


# The circuit exactly as the formulas in the file are written, sharing repeated parts
# Outputs given as minterms use their minimized terms instead
def formula_circuit(spec: Spec) -> Circuit:
    b = Builder(spec.n)
    outputs = {}
    for out in spec.outputs:
        if out in spec.exprs:
            outputs[out] = CircuitParser(tokenize(spec.exprs[out]), spec.inputs, b).parse()
        else:
            outputs[out] = output_signal(b, spec.n, sop_terms(spec.n, spec.on[out], spec.dc[out]))
    return b.circuit(outputs)


# Plain AND OR NOT circuit with one term per row, the baseline from the proposal
def canonical_circuit(spec: Spec) -> Circuit:
    b = Builder(spec.n)
    outputs = {}
    for out in spec.outputs:
        terms = [(row, 0) for row in rows_of(spec.on[out])]
        if len(terms) == 1 << spec.n:
            outputs[out] = CONST1
        else:
            outputs[out] = output_signal(b, spec.n, terms)
    return b.circuit(outputs)

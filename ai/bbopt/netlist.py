from .model import CONST0, CONST1, SYMMETRIC, Catalog, Circuit, Gate, GateKind, Spec
from .truth import full_mask, var_mask

# Chip kinds that can act as a NOT gate on a spare slot
MORPH_KINDS = ("NAND", "NOR", "XOR")


# Work out the truth table of one gate from its input tables
def gate_value(kind: str, x: int, y: int, full: int) -> int:
    if kind == "AND":
        return x & y
    if kind == "OR":
        return x | y
    if kind == "NAND":
        return full & ~(x & y)
    if kind == "NOR":
        return full & ~(x | y)
    if kind == "XOR":
        return x ^ y
    if kind == "NOT":
        return full & ~x
    raise ValueError(f"unknown gate kind {kind}")


# Truth table of every signal, inputs first then one per gate
def signal_values(c: Circuit, n: int) -> list[int]:
    full = full_mask(n)
    values = [var_mask(i, n) for i in range(n)]
    for g in c.gates:
        y = values[g.b] if g.b is not None else 0
        values.append(gate_value(g.kind, values[g.a], y, full))
    return values


# Truth table of one output signal id
def signal_mask(values: list[int], sid: int, n: int) -> int:
    if sid == CONST0:
        return 0
    if sid == CONST1:
        return full_mask(n)
    return values[sid]


# Truth table of every output
def simulate(c: Circuit, n: int) -> dict[str, int]:
    values = signal_values(c, n)
    return {name: signal_mask(values, sid, n) for name, sid in c.outputs.items()}


# True when the circuit gives the right output on every row that is not a dont care
def matches(c: Circuit, spec: Spec) -> bool:
    got = simulate(c, spec.n)
    full = full_mask(spec.n)
    for out in spec.outputs:
        if out not in got:
            return False
        care = full & ~spec.dc[out]
        if (got[out] ^ spec.on[out]) & care:
            return False
    return True


# Builds a circuit and reuses a gate when the same gate is asked for twice
class Builder:
    def __init__(self, n: int):
        self.n = n
        self.gates: list[Gate] = []
        self.seen: dict[tuple, int] = {}

    # Add a gate, or return the signal of the same gate made earlier
    def gate(self, kind: GateKind, a: int, b: int | None = None) -> int:
        if kind in SYMMETRIC and b is not None and b < a:
            a, b = b, a
        key = (kind, a, b)
        if key not in self.seen:
            self.gates.append(Gate(kind, a, b))
            self.seen[key] = self.n + len(self.gates) - 1
        return self.seen[key]

    # Finish with the given outputs
    def circuit(self, outputs: dict[str, int]) -> Circuit:
        return Circuit(self.n, list(self.gates), dict(outputs))


# Remove gates that no output uses, and renumber the rest
def prune(c: Circuit) -> Circuit:
    n = c.n_inputs
    needed = set()
    stack = [sid for sid in c.outputs.values() if sid >= n]
    while stack:
        sid = stack.pop()
        if sid in needed:
            continue
        needed.add(sid)
        g = c.gates[sid - n]
        for src in (g.a, g.b):
            if src is not None and src >= n:
                stack.append(src)
    new_id = {i: i for i in range(n)}
    gates = []
    for i, g in enumerate(c.gates):
        if n + i not in needed:
            continue
        b = new_id[g.b] if g.b is not None else None
        gates.append(Gate(g.kind, new_id[g.a], b))
        new_id[n + i] = n + len(gates) - 1
    outputs = {name: new_id.get(sid, sid) for name, sid in c.outputs.items()}
    return Circuit(n, gates, outputs)


# Count how many gates of each kind there are
def count_kinds(gates: list[Gate]) -> dict[str, int]:
    counts: dict[str, int] = {}
    for g in gates:
        counts[g.kind] = counts.get(g.kind, 0) + 1
    return counts


# The cheapest set of chips that holds these gates, as part number to count
def chip_bill(gates: list[Gate], cat: Catalog, morph: bool = True) -> dict[str, int]:
    return bill_from_counts(count_kinds(gates), cat, morph)


# The same bill worked out from how many gates of each kind there are
def bill_from_counts(counts: dict[str, int], cat: Catalog, morph: bool = True) -> dict[str, int]:
    bill: dict[str, int] = {}
    spare = 0
    # Each two input chip holds four gates of one kind
    for kind, count in counts.items():
        if kind == "NOT" or count == 0:
            continue
        chip = cat.by_kind(kind)
        chips = (count + 3) // 4
        bill[chip.part] = bill.get(chip.part, 0) + chips
        if kind in MORPH_KINDS:
            spare += chips * 4 - count
    left = counts.get("NOT", 0)
    # With morphing, NOT gates first fill spare NAND, NOR or XOR slots
    if morph:
        left = max(0, left - spare)
    if left == 0:
        return bill
    hex_chip = cat.by_kind("NOT")
    # Left over NOT gates go on 7404 chips, or on 7400 chips if that is cheaper
    use_nand = False
    if morph:
        nand_chip = cat.by_kind("NAND")
        on_hex = ((left + 5) // 6) * hex_chip.price
        on_nand = ((left + 3) // 4) * nand_chip.price
        use_nand = on_nand < on_hex
    if use_nand:
        bill[nand_chip.part] = bill.get(nand_chip.part, 0) + (left + 3) // 4
    else:
        bill[hex_chip.part] = bill.get(hex_chip.part, 0) + (left + 5) // 6
    return bill


# Total price of the chips needed for these gates
def chip_cost(gates: list[Gate], cat: Catalog, morph: bool = True) -> float:
    bill = chip_bill(gates, cat, morph)
    return sum(cat.chips[part].price * count for part, count in bill.items())

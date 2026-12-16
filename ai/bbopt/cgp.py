import random
import time

from .model import CONST0, CONST1, KINDS, Catalog, Circuit, Spec
from .netlist import Builder, chip_cost, gate_value, prune
from .truth import full_mask, var_mask

# Free nodes added after the seed are as many as the seed has, plus this many
# The free nodes give neutral drift room to build new parts of the circuit
EXTRA_NODES = 4
# Record the best cost once every this many generations
HISTORY_STEP = 100


# A genome is one row of nodes plus one gene per output
# Node j is a list of kind index, input a and input b, and its inputs point to inputs or earlier nodes
class Genome:
    def __init__(self, n: int, nodes: list[list[int]], outs: list[int]):
        self.n = n
        self.nodes = nodes
        self.outs = outs

    # A copy that can be changed without touching this one
    def copy(self) -> "Genome":
        return Genome(self.n, [list(node) for node in self.nodes], list(self.outs))

    # Node indexes that some output depends on
    def active(self) -> set[int]:
        seen = set()
        stack = [sid - self.n for sid in self.outs if sid >= self.n]
        while stack:
            j = stack.pop()
            if j in seen:
                continue
            seen.add(j)
            kind, a, b = self.nodes[j]
            for src in (a, b) if KINDS[kind] != "NOT" else (a,):
                if src >= self.n:
                    stack.append(src - self.n)
        return seen


# Put the seed circuit into the first nodes and fill the rest at random
def encode(seed: Circuit, rng: random.Random) -> Genome:
    n = seed.n_inputs
    nodes = []
    for g in seed.gates:
        b = g.b if g.b is not None else g.a
        nodes.append([KINDS.index(g.kind), g.a, b])
    for _ in range(len(seed.gates) + EXTRA_NODES):
        limit = n + len(nodes)
        nodes.append([rng.randrange(len(KINDS)), rng.randrange(limit), rng.randrange(limit)])
    return Genome(n, nodes, list(seed.outputs.values()))


# Change genes at random until one active gene has changed
def mutate(parent: Genome, active: set[int], rng: random.Random, fixed_outs: set[int]) -> Genome:
    child = parent.copy()
    n = child.n
    out_genes = [k for k in range(len(child.outs)) if k not in fixed_outs]
    total = 3 * len(child.nodes) + len(out_genes)
    while True:
        gene = rng.randrange(total)
        if gene >= 3 * len(child.nodes):
            # Point an output at another signal
            k = out_genes[gene - 3 * len(child.nodes)]
            old = child.outs[k]
            child.outs[k] = rng.randrange(n + len(child.nodes))
            if child.outs[k] != old:
                return child
            continue
        j, part = divmod(gene, 3)
        node = child.nodes[j]
        old = node[part]
        if part == 0:
            node[0] = rng.randrange(len(KINDS))
        else:
            node[part] = rng.randrange(n + j)
        if node[part] == old:
            continue
        # A change to an inactive node, or to the unused input of a NOT, is neutral so keep going
        if j not in active:
            continue
        if part == 2 and KINDS[node[0]] == "NOT":
            continue
        return child


# Turn the active part of a genome into a circuit, merging repeated gates
def decode(genome: Genome, out_names: tuple[str, ...]) -> Circuit:
    n = genome.n
    b = Builder(n)
    signal = {i: i for i in range(n)}
    active = genome.active()
    for j, (kind, x, y) in enumerate(genome.nodes):
        if j not in active:
            continue
        name = KINDS[kind]
        if name == "NOT":
            signal[n + j] = b.gate(name, signal[x])
        else:
            signal[n + j] = b.gate(name, signal[x], signal[y])
    outputs = {}
    for name, sid in zip(out_names, genome.outs):
        outputs[name] = sid if sid in (CONST0, CONST1) else signal[sid]
    return prune(b.circuit(outputs))


# Check every output of the genome against the spec using bit masks
def correct(genome: Genome, spec: Spec, targets: list[tuple[int, int]]) -> bool:
    n = genome.n
    full = full_mask(n)
    values = [var_mask(i, n) for i in range(n)] + [0] * len(genome.nodes)
    active = genome.active()
    for j in sorted(active):
        kind, x, y = genome.nodes[j]
        values[n + j] = gate_value(KINDS[kind], values[x], values[y], full)
    for k, sid in enumerate(genome.outs):
        on, care = targets[k]
        if sid == CONST0:
            got = 0
        elif sid == CONST1:
            got = full
        else:
            got = values[sid]
        if (got ^ on) & care:
            return False
    return True


# Fitness of a correct genome, chip cost first then gate count, lower is better
def fitness(genome: Genome, spec: Spec, cat: Catalog, morph: bool) -> tuple[float, int]:
    c = decode(genome, spec.outputs)
    return (chip_cost(c.gates, cat, morph), len(c.gates))


# The fast loop draws numbers the way the random generator does for a range, a few random bits and again when the number is too big
# This checks on a copy of the generator that the installed Python really does it that way, so the draws stay exactly the same
def draws_match(rng: random.Random) -> bool:
    plain = random.Random()
    plain.setstate(rng.getstate())
    inline = random.Random()
    inline.setstate(rng.getstate())
    for limit in (1, 2, 3, 6, 7, 8, 13, 40, 97, 130, 1000) * 5:
        k = limit.bit_length()
        r = inline.getrandbits(k)
        while r >= limit:
            r = inline.getrandbits(k)
        if plain.randrange(limit) != r:
            return False
    return True


# The same search as the plain loop, with the same random draws and the same choices, only quicker
# Genes live in one flat list, each node takes three places in a row, and a child is one slice copy of it
# Random numbers are drawn the way randrange does it, which the check above confirmed, so every run gives the same circuit
def evolve_fast(parent: Genome, parent_fit: tuple, fixed_outs: set[int], rng: random.Random, spec: Spec, cat: Catalog,
                targets: list[tuple[int, int]], full: int, morph: bool, generations: int, time_limit: float,
                lam: int, began: float, history: dict, stall: int = 0) -> tuple[Genome, tuple]:
    n = parent.n
    n_nodes = len(parent.nodes)
    genes = [g for node in parent.nodes for g in node]
    outs = list(parent.outs)
    out_genes = [k for k in range(len(outs)) if k not in fixed_outs]
    gene_limit = 3 * n_nodes
    total = gene_limit + len(out_genes)
    n_kinds = len(KINDS)
    not_kind = KINDS.index("NOT")
    signals = n + n_nodes
    # Number of bits to draw for each limit, as randrange does
    total_bits = total.bit_length()
    kind_bits = n_kinds.bit_length()
    signal_bits = signals.bit_length()
    input_bits = [(n + j).bit_length() for j in range(n_nodes)]
    getbits = rng.getrandbits
    target_on = [t[0] for t in targets]
    target_care = [t[1] for t in targets]
    base_values = [var_mask(i, n) for i in range(n)] + [0] * n_nodes
    out_range = range(len(outs))
    node_range = range(n_nodes)

    # The nodes some output depends on, inputs point to earlier nodes so one sweep from the top finds them
    # Then the active nodes are worked out in order, and the answer is the node marks when every output is right, otherwise None
    def check(g: list, o: list) -> bytearray | None:
        need = bytearray(n_nodes)
        for sid in o:
            if sid >= n:
                need[sid - n] = 1
        for j in range(n_nodes - 1, -1, -1):
            if need[j]:
                i = 3 * j
                a = g[i + 1]
                if a >= n:
                    need[a - n] = 1
                if g[i] != not_kind:
                    b = g[i + 2]
                    if b >= n:
                        need[b - n] = 1
        values = base_values[:]
        for j in node_range:
            if need[j]:
                i = 3 * j
                kind = g[i]
                x = values[g[i + 1]]
                if kind == 0:
                    v = x & values[g[i + 2]]
                elif kind == 1:
                    v = x | values[g[i + 2]]
                elif kind == 2:
                    v = full ^ (x & values[g[i + 2]])
                elif kind == 3:
                    v = full ^ (x | values[g[i + 2]])
                elif kind == 4:
                    v = x ^ values[g[i + 2]]
                else:
                    v = full ^ x
                values[n + j] = v
        for k in out_range:
            sid = o[k]
            if sid == CONST0:
                got = 0
            elif sid == CONST1:
                got = full
            else:
                got = values[sid]
            if (got ^ target_on[k]) & target_care[k]:
                return None
        return need

    parent_need = check(genes, outs)
    since = 0
    for gen in range(generations):
        if gen % HISTORY_STEP == 0:
            history["best_cost"].append(parent_fit[0])
            if time.perf_counter() - began > time_limit:
                break
        best_child = None
        best_fit = None
        for _ in range(lam):
            # Change genes at random until one active gene has changed, exactly like mutate
            child = genes[:]
            child_outs = outs[:]
            while True:
                gene = getbits(total_bits)
                while gene >= total:
                    gene = getbits(total_bits)
                if gene >= gene_limit:
                    k = out_genes[gene - gene_limit]
                    old = child_outs[k]
                    new = getbits(signal_bits)
                    while new >= signals:
                        new = getbits(signal_bits)
                    child_outs[k] = new
                    if new != old:
                        break
                    continue
                j, part = divmod(gene, 3)
                old = child[gene]
                if part == 0:
                    new = getbits(kind_bits)
                    while new >= n_kinds:
                        new = getbits(kind_bits)
                else:
                    limit = n + j
                    bits = input_bits[j]
                    new = getbits(bits)
                    while new >= limit:
                        new = getbits(bits)
                child[gene] = new
                if new == old:
                    continue
                # A change to an inactive node, or to the unused input of a NOT, is neutral so keep going
                if not parent_need[j]:
                    continue
                if part == 2 and child[3 * j] == not_kind:
                    continue
                break
            need = check(child, child_outs)
            if need is None:
                continue
            nodes = [child[3 * j:3 * j + 3] for j in node_range]
            fit = fitness(Genome(n, nodes, child_outs), spec, cat, morph)
            if best_fit is None or fit <= best_fit:
                best_child, best_fit = (child, child_outs, need), fit
        # Equal fitness also replaces the parent, which lets neutral drift happen
        since = 0 if best_child is not None and best_fit < parent_fit else since + 1
        if best_child is not None and best_fit <= parent_fit:
            genes, outs, parent_need = best_child
            parent_fit = best_fit
        # Stop when the cost has not got better for a long time
        if stall and since >= stall:
            break
    return Genome(n, [genes[3 * j:3 * j + 3] for j in node_range], outs), parent_fit


# Evolve cheaper circuits from a correct seed with a one plus lambda strategy
def cgp_optimize(spec: Spec, cat: Catalog, seed_circuit: Circuit, *, generations: int = 1000000,
                 time_limit: float = 20.0, lam: int = 4, rng_seed: int = 0,
                 morph: bool = True, stall: int = 0) -> tuple[Circuit, dict[str, list[float]]]:
    began = time.perf_counter()
    rng = random.Random(rng_seed)
    seed_circuit = prune(seed_circuit)
    # Keep the seed outputs in spec order so output genes line up
    ordered = Circuit(seed_circuit.n_inputs, seed_circuit.gates,
                      {o: seed_circuit.outputs[o] for o in spec.outputs})
    parent = encode(ordered, rng)
    full = full_mask(spec.n)
    targets = [(spec.on[o], full & ~spec.dc[o]) for o in spec.outputs]
    if not correct(parent, spec, targets):
        raise ValueError("the seed circuit is not correct")
    fixed_outs = {k for k, sid in enumerate(parent.outs) if sid in (CONST0, CONST1)}
    parent_fit = fitness(parent, spec, cat, morph)
    parent_active = parent.active()
    history = {"best_cost": []}
    # Nothing to evolve when every output is a constant
    if len(fixed_outs) == len(parent.outs):
        history["best_cost"].append(parent_fit[0])
        return decode(parent, spec.outputs), history
    if draws_match(rng):
        parent, parent_fit = evolve_fast(parent, parent_fit, fixed_outs, rng, spec, cat, targets, full, morph,
                                         generations, time_limit, lam, began, history, stall)
    else:
        since = 0
        for gen in range(generations):
            if gen % HISTORY_STEP == 0:
                history["best_cost"].append(parent_fit[0])
                if time.perf_counter() - began > time_limit:
                    break
            if stall and since >= stall:
                break
            best_child = None
            best_fit = None
            for _ in range(lam):
                child = mutate(parent, parent_active, rng, fixed_outs)
                if not correct(child, spec, targets):
                    continue
                fit = fitness(child, spec, cat, morph)
                if best_fit is None or fit <= best_fit:
                    best_child, best_fit = child, fit
            since = 0 if best_child is not None and best_fit < parent_fit else since + 1
            # Equal fitness also replaces the parent, which lets neutral drift happen
            if best_child is not None and best_fit <= parent_fit:
                parent, parent_fit = best_child, best_fit
                parent_active = parent.active()
    history["best_cost"].append(parent_fit[0])
    return decode(parent, spec.outputs), history

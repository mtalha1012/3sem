#include "src/cgp.h"

#include <stdexcept>

#include "ds/stack.h"
#include "src/clock.h"
#include "src/netlist.h"
#include "src/truth.h"

Vec<bool> Genome::active() const {
    Vec<bool> seen;
    seen.resize(nodes.size(), false);
    Stack<int> todo;
    for (int sid : outs) {
        if (sid >= n) {
            todo.push(sid - n);
        }
    }
    while (!todo.empty()) {
        int j = todo.pop();
        if (seen[j]) {
            continue;
        }
        seen[j] = true;
        const GeneNode& node = nodes[j];
        if (node.a >= n) {
            todo.push(node.a - n);
        }
        if (node.kind != NOT && node.b >= n) {
            todo.push(node.b - n);
        }
    }
    return seen;
}

Genome encode(const Circuit& seed, Rng& rng) {
    Genome g;
    g.n = seed.n_inputs;
    for (const Gate& gate : seed.gates) {
        int b = gate.b == NO_INPUT ? gate.a : gate.b;
        g.nodes.push(GeneNode{gate.kind, gate.a, b});
    }
    int extra = seed.gates.size() + EXTRA_NODES;
    for (int k = 0; k < extra; k++) {
        int limit = g.n + g.nodes.size();
        GeneNode node;
        node.kind = rng.randrange(KIND_COUNT);
        node.a = rng.randrange(limit);
        node.b = rng.randrange(limit);
        g.nodes.push(node);
    }
    g.outs = seed.outputs;
    return g;
}

Genome mutate(const Genome& parent, const Vec<bool>& active, Rng& rng, const Vec<bool>& fixed_outs) {
    Genome child = parent;
    int n = child.n;
    int node_genes = 3 * child.nodes.size();
    Vec<int> out_genes;
    for (int k = 0; k < child.outs.size(); k++) {
        if (!fixed_outs[k]) {
            out_genes.push(k);
        }
    }
    int total = node_genes + out_genes.size();
    while (true) {
        int gene = rng.randrange(total);
        if (gene >= node_genes) {
            // Point an output at another signal
            int k = out_genes[gene - node_genes];
            int old = child.outs[k];
            child.outs[k] = rng.randrange(n + child.nodes.size());
            if (child.outs[k] != old) {
                return child;
            }
            continue;
        }
        int j = gene / 3;
        int part = gene % 3;
        GeneNode& node = child.nodes[j];
        int* field = part == 0 ? &node.kind : (part == 1 ? &node.a : &node.b);
        int old = *field;
        *field = part == 0 ? rng.randrange(KIND_COUNT) : rng.randrange(n + j);
        if (*field == old) {
            continue;
        }
        // A change to an inactive node, or to the unused input of a NOT, is neutral so keep going
        if (!active[j]) {
            continue;
        }
        if (part == 2 && node.kind == NOT) {
            continue;
        }
        return child;
    }
}

Circuit decode(const Genome& genome) {
    int n = genome.n;
    Builder b(n);
    Vec<int> signal;
    signal.resize(n + genome.nodes.size(), -1);
    for (int i = 0; i < n; i++) {
        signal[i] = i;
    }
    Vec<bool> active = genome.active();
    for (int j = 0; j < genome.nodes.size(); j++) {
        if (!active[j]) {
            continue;
        }
        const GeneNode& node = genome.nodes[j];
        Kind kind = static_cast<Kind>(node.kind);
        if (kind == NOT) {
            signal[n + j] = b.gate(kind, signal[node.a]);
        } else {
            signal[n + j] = b.gate(kind, signal[node.a], signal[node.b]);
        }
    }
    Vec<int> outputs;
    for (int sid : genome.outs) {
        outputs.push(sid == CONST0 || sid == CONST1 ? sid : signal[sid]);
    }
    return prune(b.circuit(outputs));
}

// Check every output of the genome against the spec using bit masks
static bool correct(const Genome& genome, const Vec<uint64_t>& on, const Vec<uint64_t>& care, Vec<uint64_t>& values) {
    int n = genome.n;
    uint64_t full = full_mask(n);
    values.resize(n + genome.nodes.size(), 0);
    for (int i = 0; i < n; i++) {
        values[i] = var_mask(i, n);
    }
    Vec<bool> active = genome.active();
    for (int j = 0; j < genome.nodes.size(); j++) {
        if (active[j]) {
            const GeneNode& node = genome.nodes[j];
            values[n + j] = gate_value(static_cast<Kind>(node.kind), values[node.a], values[node.b], full);
        }
    }
    for (int k = 0; k < genome.outs.size(); k++) {
        int sid = genome.outs[k];
        uint64_t got = sid == CONST0 ? 0 : (sid == CONST1 ? full : values[sid]);
        if ((got ^ on[k]) & care[k]) {
            return false;
        }
    }
    return true;
}

// Fitness of a correct genome, chip cost first then gate count, lower is better
struct Fitness {
    double cost = 0;
    int gates = 0;

    bool operator<=(const Fitness& o) const { return cost != o.cost ? cost < o.cost : gates <= o.gates; }
    bool operator<(const Fitness& o) const { return cost != o.cost ? cost < o.cost : gates < o.gates; }
};

static Fitness fitness(const Genome& genome, const Catalog& cat, bool morph) {
    Circuit c = decode(genome);
    return Fitness{chip_cost(c.gates, cat, morph), c.gates.size()};
}

CgpResult cgp_optimize(const Spec& spec, const Catalog& cat, const Circuit& seed_circuit, const CgpOptions& opt) {
    double began = now_seconds();
    Rng rng(static_cast<uint32_t>(opt.rng_seed));
    Genome parent = encode(prune(seed_circuit), rng);
    uint64_t full = full_mask(spec.n());
    Vec<uint64_t> on;
    Vec<uint64_t> care;
    for (int k = 0; k < spec.outputs.size(); k++) {
        on.push(spec.on[k]);
        care.push(full & ~spec.dc[k]);
    }
    Vec<uint64_t> values;
    if (!correct(parent, on, care, values)) {
        throw std::runtime_error("the seed circuit is not correct");
    }
    Vec<bool> fixed_outs;
    int fixed = 0;
    for (int sid : parent.outs) {
        bool is_const = sid == CONST0 || sid == CONST1;
        fixed_outs.push(is_const);
        fixed += is_const ? 1 : 0;
    }
    Fitness parent_fit = fitness(parent, cat, opt.morph);
    Vec<bool> parent_active = parent.active();
    CgpResult r;
    // Nothing to evolve when every output is a constant
    if (fixed == parent.outs.size()) {
        r.best_cost.push(parent_fit.cost);
        r.best = decode(parent);
        return r;
    }
    long long gen = 0;
    int since_gain = 0;
    for (; gen < opt.generations; gen++) {
        if (gen % HISTORY_STEP == 0) {
            r.best_cost.push(parent_fit.cost);
            if (now_seconds() - began > opt.time_limit) {
                break;
            }
        }
        bool have_child = false;
        Genome best_child;
        Fitness best_fit;
        for (int k = 0; k < opt.lam; k++) {
            Genome child = mutate(parent, parent_active, rng, fixed_outs);
            if (!correct(child, on, care, values)) {
                continue;
            }
            Fitness fit = fitness(child, cat, opt.morph);
            if (!have_child || fit <= best_fit) {
                best_child = child;
                best_fit = fit;
                have_child = true;
            }
        }
        since_gain = have_child && best_fit < parent_fit ? 0 : since_gain + 1;
        // Equal fitness also replaces the parent, which lets neutral drift happen
        if (have_child && best_fit <= parent_fit) {
            parent = best_child;
            parent_fit = best_fit;
            parent_active = parent.active();
        }
        // Stop when the cost has not got better for a long time
        if (opt.stall > 0 && since_gain >= opt.stall) {
            break;
        }
    }
    r.best_cost.push(parent_fit.cost);
    r.best = decode(parent);
    r.generations = gen;
    return r;
}

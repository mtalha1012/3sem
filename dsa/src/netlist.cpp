#include "src/netlist.h"

#include <stdexcept>

#include "ds/hash_set.h"
#include "ds/stack.h"
#include "src/truth.h"

bool is_morph_kind(Kind kind) {
    return kind == NAND || kind == NOR || kind == XOR;
}

uint32_t gate_value(Kind kind, uint32_t x, uint32_t y, uint32_t full) {
    switch (kind) {
        case AND:
            return x & y;
        case OR:
            return x | y;
        case NAND:
            return full & ~(x & y);
        case NOR:
            return full & ~(x | y);
        case XOR:
            return x ^ y;
        case NOT:
            return full & ~x;
    }
    throw std::runtime_error("unknown gate kind");
}

Vec<uint32_t> signal_values(const Circuit& c, int n) {
    uint32_t full = full_mask(n);
    Vec<uint32_t> values;
    values.reserve(n + c.gates.size());
    for (int i = 0; i < n; i++) {
        values.push(var_mask(i, n));
    }
    for (const Gate& g : c.gates) {
        uint32_t y = g.b == NO_INPUT ? 0 : values[g.b];
        values.push(gate_value(g.kind, values[g.a], y, full));
    }
    return values;
}

uint32_t signal_mask(const Vec<uint32_t>& values, int sid, int n) {
    if (sid == CONST0) {
        return 0;
    }
    if (sid == CONST1) {
        return full_mask(n);
    }
    return values[sid];
}

Vec<uint32_t> simulate(const Circuit& c, int n) {
    Vec<uint32_t> values = signal_values(c, n);
    Vec<uint32_t> out;
    for (int sid : c.outputs) {
        out.push(signal_mask(values, sid, n));
    }
    return out;
}

bool matches(const Circuit& c, const Spec& spec) {
    if (c.outputs.size() != spec.outputs.size()) {
        return false;
    }
    Vec<uint32_t> got = simulate(c, spec.n());
    uint32_t full = full_mask(spec.n());
    for (int k = 0; k < spec.outputs.size(); k++) {
        uint32_t care = full & ~spec.dc[k];
        if ((got[k] ^ spec.on[k]) & care) {
            return false;
        }
    }
    return true;
}

int Builder::gate(Kind kind, int a, int b) {
    // Put the smaller input first on symmetric gates so both orders match
    if (is_symmetric(kind) && b != NO_INPUT && b < a) {
        int t = a;
        a = b;
        b = t;
    }
    Gate g{kind, a, b};
    const int* found = seen_.find(g);
    if (found != nullptr) {
        return *found;
    }
    gates_.push(g);
    int sid = n_ + gates_.size() - 1;
    seen_.put(g, sid);
    return sid;
}

Circuit Builder::circuit(const Vec<int>& outputs) const {
    Circuit c;
    c.n_inputs = n_;
    c.gates = gates_;
    c.outputs = outputs;
    return c;
}

Circuit prune(const Circuit& c) {
    int n = c.n_inputs;
    // Walk back from the outputs and mark every gate they need
    HashSet<int> needed;
    Stack<int> todo;
    for (int sid : c.outputs) {
        if (sid >= n) {
            todo.push(sid);
        }
    }
    while (!todo.empty()) {
        int sid = todo.pop();
        if (!needed.insert(sid)) {
            continue;
        }
        const Gate& g = c.gates[sid - n];
        if (g.a >= n) {
            todo.push(g.a);
        }
        if (g.b != NO_INPUT && g.b >= n) {
            todo.push(g.b);
        }
    }
    // Copy the needed gates in order with their new ids
    Vec<int> new_id;
    new_id.resize(n + c.gates.size(), -1);
    for (int i = 0; i < n; i++) {
        new_id[i] = i;
    }
    Circuit out;
    out.n_inputs = n;
    for (int i = 0; i < c.gates.size(); i++) {
        if (!needed.contains(n + i)) {
            continue;
        }
        const Gate& g = c.gates[i];
        int b = g.b == NO_INPUT ? NO_INPUT : new_id[g.b];
        out.gates.push(Gate{g.kind, new_id[g.a], b});
        new_id[n + i] = n + out.gates.size() - 1;
    }
    for (int sid : c.outputs) {
        out.outputs.push(sid >= 0 ? new_id[sid] : sid);
    }
    return out;
}

Vec<int> count_kinds(const Vec<Gate>& gates) {
    Vec<int> counts;
    counts.resize(KIND_COUNT, 0);
    for (const Gate& g : gates) {
        counts[g.kind]++;
    }
    return counts;
}

HashMap<std::string, int> chip_bill(const Vec<Gate>& gates, const Catalog& cat, bool morph) {
    return bill_from_counts(count_kinds(gates), cat, morph);
}

HashMap<std::string, int> bill_from_counts(const Vec<int>& counts, const Catalog& cat, bool morph) {
    HashMap<std::string, int> bill;
    int spare = 0;
    // Each two input chip holds four gates of one kind
    for (int k = 0; k < KIND_COUNT; k++) {
        Kind kind = static_cast<Kind>(k);
        if (kind == NOT || counts[k] == 0) {
            continue;
        }
        const ChipType& chip = cat.by_kind(kind);
        int chips = (counts[k] + 3) / 4;
        bill[chip.part] += chips;
        if (is_morph_kind(kind)) {
            spare += chips * 4 - counts[k];
        }
    }
    int left = counts[NOT];
    // With morphing, NOT gates first fill spare NAND, NOR or XOR slots
    if (morph) {
        left = left - spare > 0 ? left - spare : 0;
    }
    if (left == 0) {
        return bill;
    }
    const ChipType& hex_chip = cat.by_kind(NOT);
    // Left over NOT gates go on 7404 chips, or on 7400 chips if that is cheaper
    if (morph) {
        const ChipType& nand_chip = cat.by_kind(NAND);
        double on_hex = ((left + 5) / 6) * hex_chip.price;
        double on_nand = ((left + 3) / 4) * nand_chip.price;
        if (on_nand < on_hex) {
            bill[nand_chip.part] += (left + 3) / 4;
            return bill;
        }
    }
    bill[hex_chip.part] += (left + 5) / 6;
    return bill;
}

int bill_chips(const HashMap<std::string, int>& bill) {
    int total = 0;
    for (int count : bill.values()) {
        total += count;
    }
    return total;
}

double bill_price(const HashMap<std::string, int>& bill, const Catalog& cat) {
    double total = 0;
    for (int s = 0; s < bill.slots(); s++) {
        if (bill.alive(s)) {
            total += cat.chips.get(bill.key_at(s)).price * bill.value_at(s);
        }
    }
    return total;
}

double chip_cost(const Vec<Gate>& gates, const Catalog& cat, bool morph) {
    return bill_price(chip_bill(gates, cat, morph), cat);
}

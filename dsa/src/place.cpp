#include "src/place.h"

#include "ds/perm.h"
#include "ds/sort.h"
#include "src/netlist.h"

int first_chip_col(const Spec& spec) {
    return spec.n() + 2;
}

int board_capacity(const Spec& spec) {
    int room = COLUMNS - spec.outputs.size() - 1 - (first_chip_col(spec) + 6);
    if (room < 0) {
        return 0;
    }
    return room / 9 + 1;
}

Vec<int> chip_columns(const Spec& spec, int count) {
    Vec<int> cols;
    for (int k = 0; k < count; k++) {
        cols.push(first_chip_col(spec) + 9 * k);
    }
    return cols;
}

HashMap<std::string, Strip> default_io(const Spec& spec) {
    HashMap<std::string, Strip> io;
    for (int i = 0; i < spec.inputs.size(); i++) {
        io.put(spec.inputs[i], Strip{i + 1, 't'});
    }
    int first_led = COLUMNS - spec.outputs.size() + 1;
    for (int j = 0; j < spec.outputs.size(); j++) {
        io.put(spec.outputs[j], Strip{first_led + j, 't'});
    }
    return io;
}

Vec<int> input_pins(const Slot& slot, bool swapped) {
    if (swapped && slot.inputs.size() == 2) {
        return Vec<int>{slot.inputs[1], slot.inputs[0]};
    }
    return slot.inputs;
}

HashMap<int, int> pin_nets(const Circuit& c, const Placement& p, const Catalog& cat) {
    HashMap<int, int> nets;
    for (int ci = 0; ci < p.chips.size(); ci++) {
        nets.put(pin_key(ci, 14), NET_VCC);
        nets.put(pin_key(ci, 7), NET_GND);
        for (const Slot& slot : cat.chips.get(p.chips[ci].part).slots) {
            for (int pin : slot.inputs) {
                nets.put(pin_key(ci, pin), NET_GND);
            }
        }
    }
    for (int s = 0; s < p.slot_of.slots(); s++) {
        if (!p.slot_of.alive(s)) {
            continue;
        }
        int gi = p.slot_of.key_at(s);
        SlotRef ref = p.slot_of.value_at(s);
        const Gate& gate = c.gates[gi];
        const ChipType& chip = cat.chips.get(p.chips[ref.chip].part);
        const Slot& slot = chip.slots[ref.slot];
        Vec<int> pins = input_pins(slot, p.swapped.contains(gi));
        nets.put(pin_key(ref.chip, slot.output), c.n_inputs + gi);
        if (slot.inputs.size() == 1) {
            nets.put(pin_key(ref.chip, slot.inputs[0]), gate.a);
        } else if (gate.kind == NOT && chip.kind == XOR) {
            // A XOR with one input on VCC works as a NOT
            nets.put(pin_key(ref.chip, pins[0]), gate.a);
            nets.put(pin_key(ref.chip, pins[1]), NET_VCC);
        } else if (gate.kind == NOT) {
            // A NAND or NOR with both inputs joined works as a NOT
            nets.put(pin_key(ref.chip, slot.inputs[0]), gate.a);
            nets.put(pin_key(ref.chip, slot.inputs[1]), gate.a);
        } else {
            nets.put(pin_key(ref.chip, pins[0]), gate.a);
            nets.put(pin_key(ref.chip, pins[1]), gate.b);
        }
    }
    return nets;
}

// True when two gates touch a common signal, an input or the output
static bool share_signal(const Circuit& c, int gi, int gj) {
    const Gate& g = c.gates[gi];
    const Gate& h = c.gates[gj];
    int mine[3] = {g.a, c.n_inputs + gi, g.b};
    int theirs[3] = {h.a, c.n_inputs + gj, h.b};
    for (int x : mine) {
        if (x == NO_INPUT) {
            continue;
        }
        for (int y : theirs) {
            if (x == y) {
                return true;
            }
        }
    }
    return false;
}

Vec<Vec<SlotRef>> slot_domains(const Circuit& c, const Vec<PlacedChip>& chips, const Catalog& cat, bool morph) {
    Vec<Vec<SlotRef>> domains;
    for (const Gate& gate : c.gates) {
        Vec<SlotRef> values;
        for (int ci = 0; ci < chips.size(); ci++) {
            const ChipType& ct = cat.chips.get(chips[ci].part);
            bool fits = ct.kind == gate.kind;
            if (gate.kind == NOT && morph && is_morph_kind(ct.kind)) {
                fits = true;
            }
            if (fits) {
                for (int si = 0; si < ct.slots.size(); si++) {
                    values.push(SlotRef{ci, si});
                }
            }
        }
        domains.push(values);
    }
    return domains;
}

// Backtracking search with MRV and forward checking that gives each gate its own slot
class SlotSearch {
public:
    HashMap<int, SlotRef> assigned;
    int nodes = 0;
    int backtracks = 0;

    SlotSearch(const Circuit& c, const Vec<PlacedChip>& chips, const Catalog& cat, bool morph, bool strip_aware)
        : c_(c), chips_(chips), cat_(cat), strip_aware_(strip_aware) {
        domains_ = slot_domains(c, chips, cat, morph);
    }

    // Try to assign every gate, true when it worked
    bool solve() {
        if (assigned.size() == domains_.size()) {
            return true;
        }
        int gi = pick_gate();
        for (const SlotRef& value : ordered_values(gi)) {
            nodes++;
            assigned.put(gi, value);
            // Forward checking, no other gate may use this slot now
            Vec<int> removed;
            bool dead_end = false;
            for (int other = 0; other < domains_.size(); other++) {
                if (assigned.contains(other)) {
                    continue;
                }
                int at = domains_[other].index_of(value);
                if (at == -1) {
                    continue;
                }
                domains_[other].remove_at(at);
                removed.push(other);
                if (domains_[other].empty()) {
                    dead_end = true;
                }
            }
            if (!dead_end && solve()) {
                return true;
            }
            // Undo and try the next value
            for (int other : removed) {
                domains_[other].push(value);
            }
            assigned.erase(gi);
            backtracks++;
        }
        return false;
    }

private:
    const Circuit& c_;
    const Vec<PlacedChip>& chips_;
    const Catalog& cat_;
    bool strip_aware_;
    Vec<Vec<SlotRef>> domains_;

    // Pick the unassigned gate with the fewest values left, lowest index on ties
    int pick_gate() const {
        int best = -1;
        for (int g = 0; g < domains_.size(); g++) {
            if (assigned.contains(g)) {
                continue;
            }
            if (best == -1 || domains_[g].size() < domains_[best].size()) {
                best = g;
            }
        }
        return best;
    }

    // How many gates on this chip share a signal with the gate
    int neighbours_on_chip(int gi, int ci) const {
        int count = 0;
        for (int s = 0; s < assigned.slots(); s++) {
            if (assigned.alive(s) && assigned.value_at(s).chip == ci && share_signal(c_, gi, assigned.key_at(s))) {
                count++;
            }
        }
        return count;
    }

    // A value with the sort key that decides when it is tried
    struct Candidate {
        int near;
        int morphed;
        SlotRef value;
    };

    // Order the values to try, real slots before morphed ones
    Vec<SlotRef> ordered_values(int gi) const {
        Vec<Candidate> options;
        for (const SlotRef& value : domains_[gi]) {
            int morphed = cat_.chips.get(chips_[value.chip].part).kind != c_.gates[gi].kind ? 1 : 0;
            int near = strip_aware_ ? -neighbours_on_chip(gi, value.chip) : 0;
            options.push(Candidate{near, morphed, value});
        }
        sort_vec(options, [](const Candidate& a, const Candidate& b) {
            if (a.near != b.near) {
                return a.near < b.near;
            }
            if (a.morphed != b.morphed) {
                return a.morphed < b.morphed;
            }
            return a.value < b.value;
        });
        Vec<SlotRef> out;
        for (const Candidate& o : options) {
            out.push(o.value);
        }
        return out;
    }
};

// Holes of every pin on each net, for a given chip order, nets in first seen order
static HashMap<int, Vec<Hole>> net_holes(const HashMap<int, int>& nets, const Vec<int>& cols) {
    HashMap<int, Vec<Hole>> holes;
    for (int s = 0; s < nets.slots(); s++) {
        if (nets.alive(s)) {
            int key = nets.key_at(s);
            holes[nets.value_at(s)].push(pin_hole(cols[key_chip(key)], key_pin(key)));
        }
    }
    return holes;
}

int layout_score(const HashMap<int, int>& nets, const Vec<int>& cols) {
    int total = 0;
    HashMap<int, Vec<Hole>> holes = net_holes(nets, cols);
    for (int s = 0; s < holes.slots(); s++) {
        int net = holes.key_at(s);
        if (!holes.alive(s) || net == NET_VCC || net == NET_GND) {
            continue;
        }
        Vec<Hole> list = holes.value_at(s);
        sort_vec(list, [](const Hole& a, const Hole& b) { return a.col < b.col; });
        for (int i = 1; i < list.size(); i++) {
            total += hole_distance(list[0], list[i]);
        }
    }
    return total;
}

// How many signals two sets share
static int shared_count(const HashSet<int>& a, const HashSet<int>& b) {
    int count = 0;
    for (int x : a.items()) {
        if (b.contains(x)) {
            count++;
        }
    }
    return count;
}

Vec<int> best_chip_order(const HashMap<int, int>& nets, int count, const Vec<int>& cols) {
    Vec<int> order;
    for (int i = 0; i < count; i++) {
        order.push(i);
    }
    if (count <= 1) {
        return order;
    }
    if (count <= 6) {
        // Try every order, keeping the first one with the best score
        Vec<int> best;
        int best_score = -1;
        do {
            Vec<int> placed;
            placed.resize(count, 0);
            for (int pos = 0; pos < count; pos++) {
                placed[order[pos]] = cols[pos];
            }
            int score = layout_score(nets, placed);
            if (best_score == -1 || score < best_score) {
                best = order;
                best_score = score;
            }
        } while (next_permutation(order));
        return best;
    }
    // Too many orders to try, so chain chips that share the most signals
    Vec<HashSet<int>> signals;
    signals.resize(count);
    for (int s = 0; s < nets.slots(); s++) {
        int net = nets.value_at(s);
        if (nets.alive(s) && net != NET_VCC && net != NET_GND) {
            signals[key_chip(nets.key_at(s))].insert(net);
        }
    }
    Vec<int> chain;
    int first = 0;
    for (int ci = 1; ci < count; ci++) {
        if (signals[ci].size() > signals[first].size()) {
            first = ci;
        }
    }
    chain.push(first);
    while (chain.size() < count) {
        int last = chain.back();
        int pick = -1;
        int pick_shared = -1;
        for (int ci = 0; ci < count; ci++) {
            if (chain.contains(ci)) {
                continue;
            }
            int shared = shared_count(signals[ci], signals[last]);
            // Ties go to the lowest chip index, like the minus ci key in Python
            if (pick == -1 || shared > pick_shared) {
                pick = ci;
                pick_shared = shared;
            }
        }
        chain.push(pick);
    }
    return chain;
}

HashMap<std::string, Strip> attach_io(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat,
                                      bool strip_aware) {
    HashMap<std::string, Strip> io = default_io(spec);
    if (!strip_aware) {
        return io;
    }
    HashMap<int, int> nets = pin_nets(c, p, cat);
    // Find the leftmost pin of each net
    HashMap<int, Hole> first_pin;
    for (int s = 0; s < nets.slots(); s++) {
        if (!nets.alive(s)) {
            continue;
        }
        int key = nets.key_at(s);
        int net = nets.value_at(s);
        Hole hole = pin_hole(p.chips[key_chip(key)].col, key_pin(key));
        const Hole* seen = first_pin.find(net);
        if (seen == nullptr || hole.col < seen->col) {
            first_pin.put(net, hole);
        }
    }
    for (int i = 0; i < spec.inputs.size(); i++) {
        const Hole* h = first_pin.find(i);
        if (h != nullptr) {
            io.put(spec.inputs[i], strip_of(*h));
        }
    }
    for (int k = 0; k < spec.outputs.size(); k++) {
        int sid = c.outputs[k];
        if (sid == CONST0 || sid == CONST1) {
            continue;
        }
        if (sid < c.n_inputs) {
            io.put(spec.outputs[k], io.get(spec.inputs[sid]));
        } else if (first_pin.contains(sid)) {
            io.put(spec.outputs[k], strip_of(first_pin.get(sid)));
        }
    }
    return io;
}

Placement place(const Circuit& c, const Spec& spec, const Catalog& cat, bool morph, bool strip_aware,
                HashMap<std::string, double>* stats) {
    HashMap<std::string, int> bill = chip_bill(c.gates, cat, morph);
    int count = bill_chips(bill);
    int room = board_capacity(spec);
    if (count > room) {
        throw BoardFullError("the circuit needs " + std::to_string(count) + " chips but only " + std::to_string(room) +
                             " chips fit on one board");
    }
    Vec<std::string> parts = bill.keys();
    sort_vec(parts);
    Placement p;
    for (const std::string& part : parts) {
        for (int k = 0; k < bill.get(part); k++) {
            p.chips.push(PlacedChip{part, 0});
        }
    }
    SlotSearch search(c, p.chips, cat, morph, strip_aware);
    if (!search.solve()) {
        throw BoardFullError("no slot assignment exists for these chips");
    }
    if (stats != nullptr) {
        stats->put("nodes", search.nodes);
        stats->put("backtracks", search.backtracks);
    }
    Vec<int> cols = chip_columns(spec, count);
    p.slot_of = search.assigned;
    for (int s = 0; s < p.slot_of.slots(); s++) {
        if (!p.slot_of.alive(s)) {
            continue;
        }
        int gi = p.slot_of.key_at(s);
        if (cat.chips.get(p.chips[p.slot_of.value_at(s).chip].part).kind != c.gates[gi].kind) {
            p.morphed.insert(gi);
        }
    }
    Vec<int> order;
    if (strip_aware) {
        order = best_chip_order(pin_nets(c, p, cat), count, cols);
    } else {
        for (int i = 0; i < count; i++) {
            order.push(i);
        }
    }
    for (int pos = 0; pos < count; pos++) {
        p.chips[order[pos]].col = cols[pos];
    }
    p.io_strip = attach_io(c, spec, p, cat, strip_aware);
    return p;
}

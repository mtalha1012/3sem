#include "src/synth.h"

#include <cstdint>
#include <limits>
#include <stdexcept>

#include "ds/hash_set.h"
#include "ds/min_heap.h"
#include "ds/sort.h"
#include "src/clock.h"
#include "src/netlist.h"
#include "src/truth.h"

// One search state, stored in one big array and linked to its parent by index
// Only the newest gate is stored, the rest come from walking the parents
struct Node {
    int parent = -1;
    Gate gate;
    // Truth table of the signal the newest gate drives
    uint64_t mask = 0;
    // Gates of each kind, in Kind order
    uint8_t counts[KIND_COUNT] = {0, 0, 0, 0, 0, 0};
    // Bit i is set when signal i feeds a later gate
    uint32_t used = 0;
    // Bit j is set when output j already has a signal
    uint32_t present = 0;
    // Number of gates so far
    int depth = 0;
    // Chip cost so far
    double g = 0;
};

// One frontier entry, compared like the Python tuple of priority, tie counter and node
struct Entry {
    double p0 = 0;
    double p1 = 0;
    double p2 = 0;
    long long tie = 0;
    int node = 0;

    bool operator<(const Entry& o) const {
        if (p0 != o.p0) {
            return p0 < o.p0;
        }
        if (p1 != o.p1) {
            return p1 < o.p1;
        }
        if (p2 != o.p2) {
            return p2 < o.p2;
        }
        return tie < o.tie;
    }
};

// Chip cost and number of chip slots for a count of gate kinds
struct BillInfo {
    double price = 0;
    int slots = 0;
};

// Search over circuits that adds one gate at a time
class GateSearch {
public:
    Vec<Node> nodes;

    GateSearch(const Spec& spec, const Catalog& cat, const std::string& strategy, bool morph)
        : spec_(spec), cat_(cat), strategy_(strategy), morph_(morph), n_(spec.n()), full_(full_mask(spec.n())) {
        for (int k = 0; k < spec.outputs.size(); k++) {
            on_.push(spec.on[k]);
            care_.push(full_ & ~spec.dc[k]);
        }
        min_price = -1;
        for (const ChipType& c : cat.chips.values()) {
            if (min_price < 0 || c.price < min_price) {
                min_price = c.price;
            }
        }
    }

    double min_price;

    // Pack the kind counts into one number for the cache, each count fits in five bits
    static int pack(const uint8_t* counts) {
        int key = 0;
        for (int k = 0; k < KIND_COUNT; k++) {
            key = key * 32 + counts[k];
        }
        return key;
    }

    BillInfo bill_info(const uint8_t* counts) {
        int key = pack(counts);
        const BillInfo* hit = cache_.find(key);
        if (hit != nullptr) {
            return *hit;
        }
        Vec<int> list;
        for (int k = 0; k < KIND_COUNT; k++) {
            list.push(counts[k]);
        }
        HashMap<std::string, int> bill = bill_from_counts(list, cat_, morph_);
        BillInfo info;
        for (int s = 0; s < bill.slots(); s++) {
            if (bill.alive(s)) {
                const ChipType& chip = cat_.chips.get(bill.key_at(s));
                info.price += chip.price * bill.value_at(s);
                info.slots += chip.slots.size() * bill.value_at(s);
            }
        }
        cache_.put(key, info);
        return info;
    }

    // Bit mask of the outputs that this truth table gives correctly
    uint32_t outputs_matched(uint64_t mask) const {
        uint32_t bits = 0;
        for (int j = 0; j < on_.size(); j++) {
            if (((mask ^ on_[j]) & care_[j]) == 0) {
                bits |= uint32_t(1) << j;
            }
        }
        return bits;
    }

    // Truth table of every signal of a node, inputs first
    void masks_of(int index, Vec<uint64_t>& masks) const {
        int depth = nodes[index].depth;
        masks.resize(n_ + depth);
        for (int i = 0; i < n_; i++) {
            masks[i] = var_mask(i, n_);
        }
        for (int at = index; at != -1 && nodes[at].depth > 0; at = nodes[at].parent) {
            masks[n_ + nodes[at].depth - 1] = nodes[at].mask;
        }
    }

    // Gates of a node in order
    Vec<Gate> gates_of(int index) const {
        Vec<Gate> gates;
        gates.resize(nodes[index].depth);
        for (int at = index; at != -1 && nodes[at].depth > 0; at = nodes[at].parent) {
            gates[nodes[at].depth - 1] = nodes[at].gate;
        }
        return gates;
    }

    // The starting state, outputs that are constant or equal to an input are already present
    int start() {
        Node root;
        root.present = outputs_matched(0) | outputs_matched(full_);
        for (int i = 0; i < n_; i++) {
            root.present |= outputs_matched(var_mask(i, n_));
        }
        nodes.push(root);
        return nodes.size() - 1;
    }

    // Gates still needed at least, from missing outputs and gates nobody uses yet
    int gates_needed(const Node& node, const Vec<uint64_t>& masks) const {
        int missing = on_.size() - popcount(node.present);
        int dangling = 0;
        for (int sid = n_; sid < masks.size(); sid++) {
            if (!((node.used >> sid) & 1) && outputs_matched(masks[sid]) == 0) {
                dangling++;
            }
        }
        return missing > dangling - missing ? missing : dangling - missing;
    }

    // Admissible estimate of the extra chip cost to finish
    double heuristic(const Node& node, int needed) {
        int free = bill_info(node.counts).slots - node.depth;
        if (needed <= free) {
            return 0.0;
        }
        int extra_chips = (needed - free + MAX_SLOTS_PER_CHIP - 1) / MAX_SLOTS_PER_CHIP;
        return extra_chips * min_price;
    }

    // How many output rows are still wrong, used only to break ties
    int wrong_rows(const Node& node, const Vec<uint64_t>& masks) const {
        int total = 0;
        for (int j = 0; j < on_.size(); j++) {
            if ((node.present >> j) & 1) {
                continue;
            }
            int best = -1;
            for (uint64_t m : masks) {
                uint64_t diff = (m ^ on_[j]) & care_[j];
                int a = popcount(diff);
                int b = popcount(care_[j] & ~diff);
                int d = a < b ? a : b;
                if (best == -1 || d < best) {
                    best = d;
                }
            }
            total += best;
        }
        return total;
    }

    // Heap key for a node, depends on the strategy
    Entry priority(const Node& node, double h, const Vec<uint64_t>& masks) const {
        Entry e;
        if (strategy_ == "astar") {
            e.p0 = node.g + h;
            e.p1 = wrong_rows(node, masks);
            e.p2 = node.depth;
        } else if (strategy_ == "ucs") {
            e.p0 = node.g;
            e.p1 = node.depth;
        } else {
            e.p0 = h;
            e.p1 = wrong_rows(node, masks);
            e.p2 = node.g;
        }
        return e;
    }

    // Every state one gate away, in the same order as the Python generator
    void children(int index, const Vec<uint64_t>& masks, Vec<Node>& out) {
        out.clear();
        int count = masks.size();
        for (int ki = 0; ki < KIND_COUNT; ki++) {
            Kind kind = static_cast<Kind>(ki);
            for (int a = 0; a < count; a++) {
                if (kind == NOT) {
                    add_child(index, masks, kind, a, NO_INPUT, out);
                    continue;
                }
                for (int b = a + 1; b < count; b++) {
                    add_child(index, masks, kind, a, b, out);
                }
            }
        }
    }

    // Add the state with one more gate, unless its truth table is constant or already present
    void add_child(int index, const Vec<uint64_t>& masks, Kind kind, int a, int b, Vec<Node>& out) {
        uint64_t y = b == NO_INPUT ? 0 : masks[b];
        uint64_t mask = gate_value(kind, masks[a], y, full_);
        if (mask == 0 || mask == full_ || masks.contains(mask)) {
            return;
        }
        const Node& parent = nodes[index];
        Node child;
        child.parent = index;
        child.gate = Gate{kind, a, b};
        child.mask = mask;
        for (int k = 0; k < KIND_COUNT; k++) {
            child.counts[k] = parent.counts[k];
        }
        child.counts[kind]++;
        child.used = parent.used | (uint32_t(1) << a);
        if (b != NO_INPUT) {
            child.used |= uint32_t(1) << b;
        }
        child.depth = parent.depth + 1;
        child.present = parent.present | outputs_matched(mask);
        child.g = bill_info(child.counts).price;
        out.push(child);
    }

    // Turn a goal state into a circuit
    Circuit to_circuit(int index) const {
        Vec<uint64_t> masks;
        masks_of(index, masks);
        Circuit c;
        c.n_inputs = n_;
        c.gates = gates_of(index);
        for (int j = 0; j < on_.size(); j++) {
            uint64_t on = on_[j];
            uint64_t care = care_[j];
            if ((on & care) == 0) {
                c.outputs.push(CONST0);
            } else if (((on | ~care) & full_) == full_) {
                c.outputs.push(CONST1);
            } else {
                int pick = 0;
                while (((masks[pick] ^ on) & care) != 0) {
                    pick++;
                }
                c.outputs.push(pick);
            }
        }
        return prune(c);
    }

    int n() const { return n_; }

private:
    const Spec& spec_;
    const Catalog& cat_;
    std::string strategy_;
    bool morph_;
    int n_;
    uint64_t full_;
    Vec<uint64_t> on_;
    Vec<uint64_t> care_;
    HashMap<int, BillInfo> cache_;
};

// The visited key, the sorted gate masks then the kind counts
static Vec<uint64_t> visit_key(const Node& node, const Vec<uint64_t>& masks, int n) {
    Vec<uint64_t> key;
    for (int sid = n; sid < masks.size(); sid++) {
        key.push(masks[sid]);
    }
    sort_vec(key);
    for (int k = 0; k < KIND_COUNT; k++) {
        key.push(0x80000000u + node.counts[k]);
    }
    return key;
}

// Best chip cost seen for each visited key, in a hash map or, for the benchmark only, a plain list
class Visited {
public:
    explicit Visited(bool linear) : linear_(linear) {}

    const double* find(const Vec<uint64_t>& key) const {
        if (!linear_) {
            return map_.find(key);
        }
        for (int i = 0; i < keys_.size(); i++) {
            if (keys_[i] == key) {
                return &costs_[i];
            }
        }
        return nullptr;
    }

    void put(const Vec<uint64_t>& key, double g) {
        if (!linear_) {
            map_.put(key, g);
            return;
        }
        for (int i = 0; i < keys_.size(); i++) {
            if (keys_[i] == key) {
                costs_[i] = g;
                return;
            }
        }
        keys_.push(key);
        costs_.push(g);
    }

private:
    bool linear_;
    HashMap<Vec<uint64_t>, double> map_;
    Vec<Vec<uint64_t>> keys_;
    Vec<double> costs_;
};

SynthResult synthesize(const Spec& spec, const Catalog& cat, const SynthOptions& opt) {
    if (opt.strategy != "astar" && opt.strategy != "ucs" && opt.strategy != "greedy") {
        throw std::runtime_error("unknown strategy " + opt.strategy);
    }
    bool greedy = opt.strategy == "greedy";
    double began = now_seconds();
    GateSearch search(spec, cat, opt.strategy, opt.morph);
    int root = search.start();
    Vec<uint64_t> masks;
    search.masks_of(root, masks);
    long long tie = 0;
    MinHeap<Entry> frontier;
    double root_h = search.heuristic(search.nodes[root], search.gates_needed(search.nodes[root], masks));
    Entry first = search.priority(search.nodes[root], root_h, masks);
    first.tie = tie;
    first.node = root;
    frontier.push(first);
    Visited best_g(opt.linear_visited);
    HashSet<Vec<uint64_t>> found_keys;
    SynthResult r;
    Vec<Circuit> found;
    bool have_best = false;
    double best_cost = 0;
    bool proven = false;
    long long expanded = 0;
    long long generated = 0;
    int max_frontier = 1;
    bool timed_out = false;
    Vec<Node> kids;
    Vec<uint64_t> child_masks;
    while (!frontier.empty()) {
        if (expanded % 128 == 0 && now_seconds() - began > opt.time_limit) {
            timed_out = true;
            break;
        }
        if (search.nodes.size() >= MAX_SEARCH_NODES) {
            timed_out = true;
            break;
        }
        Entry top = frontier.pop();
        int index = top.node;
        search.masks_of(index, masks);
        Node node = search.nodes[index];
        int needed = search.gates_needed(node, masks);
        double f = node.g + search.heuristic(node, needed);
        // Only collect other circuits that are as cheap as the best one
        if (have_best && f > best_cost + 1e-9) {
            if (!greedy) {
                break;
            }
            continue;
        }
        if (needed == 0) {
            Vec<uint64_t> key = masks;
            sort_vec(key);
            if (!found_keys.insert(key)) {
                continue;
            }
            found.push(search.to_circuit(index));
            if (!have_best || node.g < best_cost) {
                best_cost = node.g;
                have_best = true;
            }
            if (!greedy && found.size() == 1) {
                proven = true;
            }
            if (found.size() >= opt.k) {
                break;
            }
            continue;
        }
        expanded++;
        search.children(index, masks, kids);
        for (const Node& child : kids) {
            generated++;
            masks.push(child.mask);
            child_masks = masks;
            masks.pop();
            int child_needed = search.gates_needed(child, child_masks);
            if (child.depth + child_needed > opt.max_gates) {
                continue;
            }
            double h = search.heuristic(child, child_needed);
            double cf = child.g + h;
            if (opt.upper_bound >= 0 && cf >= opt.upper_bound - 1e-9) {
                continue;
            }
            if (have_best && cf > best_cost + 1e-9) {
                continue;
            }
            Vec<uint64_t> key = visit_key(child, child_masks, search.n());
            const double* old = best_g.find(key);
            if (old != nullptr && *old <= child.g) {
                continue;
            }
            best_g.put(key, child.g);
            tie++;
            search.nodes.push(child);
            Entry e = search.priority(child, h, child_masks);
            e.tie = tie;
            e.node = search.nodes.size() - 1;
            frontier.push(e);
        }
        if (frontier.size() > max_frontier) {
            max_frontier = frontier.size();
        }
    }
    if (frontier.empty() && !timed_out) {
        proven = true;
    }
    // Greedy finds circuits in no cost order, so sort them by chip cost, keeping ties in order found
    Vec<int> order;
    Vec<double> price;
    for (int i = 0; i < found.size(); i++) {
        order.push(i);
        price.push(chip_cost(found[i].gates, cat, opt.morph));
    }
    sort_vec(order, [&](int a, int b) { return price[a] < price[b]; });
    for (int i = 0; i < order.size() && i < opt.k; i++) {
        r.circuits.push(found[order[i]]);
    }
    // The gate limit can hide a cheaper circuit unless no cheaper bill has more slots than the limit
    if (proven) {
        bool have_limit = have_best || opt.upper_bound >= 0;
        double limit_cost = have_best ? best_cost : opt.upper_bound;
        if (!have_limit || static_cast<int>(limit_cost / search.min_price) * MAX_SLOTS_PER_CHIP > opt.max_gates) {
            proven = false;
        }
    }
    r.proven = proven;
    r.stats.put("expanded", static_cast<double>(expanded));
    r.stats.put("generated", static_cast<double>(generated));
    r.stats.put("max_frontier", max_frontier);
    r.stats.put("seconds", now_seconds() - began);
    return r;
}

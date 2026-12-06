#include "src/improve.h"

#include <cmath>
#include <limits>
#include <stdexcept>

#include "ds/hash_set.h"
#include "ds/sort.h"
#include "src/clock.h"
#include "src/cost.h"
#include "src/netlist.h"
#include "src/rng.h"
#include "src/wire.h"

// Stands for a placement that cannot be wired
static const double INF = std::numeric_limits<double>::infinity();

// The net key that each switch or LED belongs to
static int io_net(const Circuit& c, const Spec& spec, const std::string& name) {
    int i = spec.inputs.index_of(name);
    if (i != -1) {
        return i;
    }
    return c.outputs[spec.output_index(name)];
}

// Every switch and LED name, inputs first
static Vec<std::string> io_names(const Spec& spec) {
    Vec<std::string> names = spec.inputs;
    for (const std::string& out : spec.outputs) {
        names.push(out);
    }
    return names;
}

HashMap<std::string, Vec<Strip>> legal_io_strips(const Circuit& c, const Spec& spec, const Placement& p,
                                                 const Catalog& cat, bool strip_aware) {
    HashMap<std::string, Strip> defaults = default_io(spec);
    HashMap<int, Vec<Strip>> by_net;
    if (strip_aware) {
        HashMap<int, int> pins = pin_nets(c, p, cat);
        for (int s = 0; s < pins.slots(); s++) {
            int net = pins.value_at(s);
            if (pins.alive(s) && net != NET_VCC && net != NET_GND) {
                int key = pins.key_at(s);
                by_net[net].push(strip_of(pin_hole(p.chips[key_chip(key)].col, key_pin(key))));
            }
        }
    }
    HashMap<std::string, Vec<Strip>> legal;
    for (const std::string& name : io_names(spec)) {
        // Pin strips of the same net, each once and sorted
        Vec<Strip> options;
        const Vec<Strip>* found = by_net.find(io_net(c, spec, name));
        if (found != nullptr) {
            for (const Strip& s : *found) {
                if (!options.contains(s)) {
                    options.push(s);
                }
            }
        }
        sort_vec(options);
        Vec<Strip> list = {defaults.get(name)};
        for (const Strip& s : options) {
            list.push(s);
        }
        legal.put(name, list);
    }
    return legal;
}

void repair_io(const Circuit& c, const Spec& spec, Placement& p, const Catalog& cat, bool strip_aware) {
    HashMap<std::string, Vec<Strip>> legal = legal_io_strips(c, spec, p, cat, strip_aware);
    for (const std::string& name : legal.keys()) {
        const Vec<Strip>& strips = legal.get(name);
        if (!strips.contains(p.io_strip.get(name))) {
            p.io_strip.put(name, strip_aware ? strips.back() : strips[0]);
        }
    }
}

// Mark which NOT gates now sit on a NAND, NOR or XOR slot
static void refresh_morphed(const Circuit& c, Placement& p, const Catalog& cat) {
    p.morphed.clear();
    for (int s = 0; s < p.slot_of.slots(); s++) {
        if (!p.slot_of.alive(s)) {
            continue;
        }
        int gi = p.slot_of.key_at(s);
        if (cat.chips.get(p.chips[p.slot_of.value_at(s).chip].part).kind != c.gates[gi].kind) {
            p.morphed.insert(gi);
        }
    }
}

// Every slot a gate may use
static Vec<SlotRef> compatible_slots(const Circuit& c, const Placement& p, const Catalog& cat, int gi, bool morph) {
    Kind kind = c.gates[gi].kind;
    Vec<SlotRef> slots;
    for (int ci = 0; ci < p.chips.size(); ci++) {
        const ChipType& ct = cat.chips.get(p.chips[ci].part);
        if (ct.kind == kind || (kind == NOT && morph && is_morph_kind(ct.kind))) {
            for (int si = 0; si < ct.slots.size(); si++) {
                slots.push(SlotRef{ci, si});
            }
        }
    }
    return slots;
}

// One move result, the new placement and a label for what it moved
struct Move {
    double cost = 0;
    Placement q;
    std::string touched;
};

// Make one random move, false if the move was not possible
static bool random_move(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, Rng& rng,
                        bool morph, bool strip_aware, Move& out) {
    Vec<std::string> kinds;
    if (p.chips.size() >= 2) {
        kinds.push("swap_chips");
    }
    if (!c.gates.empty()) {
        kinds.push("move_gate");
        kinds.push("swap_gates");
    }
    if (strip_aware) {
        kinds.push("move_io");
    }
    if (kinds.empty()) {
        return false;
    }
    std::string move = kinds[rng.randrange(kinds.size())];
    Placement q = p;
    if (move == "swap_chips") {
        int a = 0;
        int b = 0;
        rng.sample_two(q.chips.size(), a, b);
        int t = q.chips[a].col;
        q.chips[a].col = q.chips[b].col;
        q.chips[b].col = t;
        out.touched = "chip " + std::to_string(a < b ? a : b);
    } else if (move == "move_gate") {
        int gi = rng.randrange(c.gates.size());
        Vec<SlotRef> taken = q.slot_of.values();
        Vec<SlotRef> free;
        for (const SlotRef& s : compatible_slots(c, q, cat, gi, morph)) {
            if (!taken.contains(s)) {
                free.push(s);
            }
        }
        if (free.empty()) {
            return false;
        }
        q.slot_of.put(gi, free[rng.randrange(free.size())]);
        out.touched = "gate " + std::to_string(gi);
    } else if (move == "swap_gates") {
        int gi = rng.randrange(c.gates.size());
        Vec<int> same;
        for (int gj = 0; gj < c.gates.size(); gj++) {
            if (gj != gi && c.gates[gj].kind == c.gates[gi].kind) {
                same.push(gj);
            }
        }
        if (same.empty()) {
            return false;
        }
        int gj = same[rng.randrange(same.size())];
        SlotRef t = q.slot_of.get(gi);
        q.slot_of.put(gi, q.slot_of.get(gj));
        q.slot_of.put(gj, t);
        out.touched = "gate " + std::to_string(gi);
    } else {
        Vec<std::string> names = io_names(spec);
        std::string name = names[rng.randrange(names.size())];
        // Keep the map in a variable, a loop over a reference into a temporary would read freed memory
        HashMap<std::string, Vec<Strip>> legal = legal_io_strips(c, spec, q, cat, strip_aware);
        Vec<Strip> options;
        for (const Strip& s : legal.get(name)) {
            if (s != q.io_strip.get(name)) {
                options.push(s);
            }
        }
        if (options.empty()) {
            return false;
        }
        q.io_strip.put(name, options[rng.randrange(options.size())]);
        out.touched = "io " + name;
    }
    refresh_morphed(c, q, cat);
    repair_io(c, spec, q, cat, strip_aware);
    out.q = q;
    return true;
}

double objective(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, const std::string& mode) {
    try {
        return cost(p, wire(c, spec, p, cat, false), cat, mode).total();
    } catch (const std::runtime_error&) {
        return INF;
    }
}

// Look at several random moves and return them with their costs
static Vec<Move> sample_moves(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, Rng& rng,
                              bool morph, bool strip_aware, const std::string& mode, int count) {
    Vec<Move> moves;
    for (int k = 0; k < count; k++) {
        Move m;
        if (random_move(c, spec, p, cat, rng, morph, strip_aware, m)) {
            m.cost = objective(c, spec, m.q, cat, mode);
            moves.push(m);
        }
    }
    return moves;
}

// Index of the cheapest move among those marked usable, or minus one
static int cheapest(const Vec<Move>& moves, const Vec<bool>& usable) {
    int best = -1;
    for (int i = 0; i < moves.size(); i++) {
        if (usable[i] && (best == -1 || moves[i].cost < moves[best].cost)) {
            best = i;
        }
    }
    return best;
}

ImproveResult improve(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat,
                      const std::string& method, int iters, int seed, const std::string& mode, bool morph,
                      bool strip_aware, double time_limit) {
    if (method != "hc" && method != "sa" && method != "tabu") {
        throw std::runtime_error("unknown improvement method " + method);
    }
    double began = now_seconds();
    Rng rng(static_cast<uint32_t>(seed));
    Placement current = p;
    double current_cost = objective(c, spec, current, cat, mode);
    ImproveResult r;
    r.best = current;
    double best_cost = current_cost;
    r.history.push(current_cost);
    double temp = START_TEMP_SHARE * current_cost;
    HashMap<std::string, int> tabu_until;
    for (int step = 0; step < iters; step++) {
        if (time_limit >= 0 && now_seconds() - began > time_limit) {
            break;
        }
        if (method == "hc") {
            // Take the best improving move, or stop at a local optimum
            Vec<Move> moves = sample_moves(c, spec, current, cat, rng, morph, strip_aware, mode, SAMPLE);
            Vec<bool> better;
            for (const Move& m : moves) {
                better.push(m.cost < current_cost - 1e-9);
            }
            int pick = cheapest(moves, better);
            if (pick == -1) {
                break;
            }
            current_cost = moves[pick].cost;
            current = moves[pick].q;
        } else if (method == "sa") {
            // Accept a worse move with a chance that shrinks as the temperature falls
            Move m;
            if (random_move(c, spec, current, cat, rng, morph, strip_aware, m)) {
                double q_cost = objective(c, spec, m.q, cat, mode);
                double delta = q_cost - current_cost;
                if (delta <= 0 || (temp > 0 && rng.random() < std::exp(-delta / temp))) {
                    current = m.q;
                    current_cost = q_cost;
                }
            }
            temp *= COOLING;
        } else {
            // Take the best move that is not tabu, unless a tabu move beats the best so far
            Vec<Move> moves = sample_moves(c, spec, current, cat, rng, morph, strip_aware, mode, SAMPLE);
            Vec<bool> allowed;
            for (const Move& m : moves) {
                allowed.push(tabu_until.get_or(m.touched, -1) < step || m.cost < best_cost - 1e-9);
            }
            int pick = cheapest(moves, allowed);
            if (pick != -1) {
                current_cost = moves[pick].cost;
                current = moves[pick].q;
                tabu_until.put(moves[pick].touched, step + TENURE);
            }
        }
        if (current_cost < best_cost - 1e-9) {
            r.best = current;
            best_cost = current_cost;
        }
        r.history.push(current_cost);
    }
    return r;
}

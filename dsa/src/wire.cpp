#include "src/wire.h"

#include <stdexcept>

#include "ds/dsu.h"
#include "ds/min_heap.h"
#include "ds/sort.h"

// The hole in row c at column 1, where strip distances are measured from
static const Hole ORIGIN = {ROW_A + 2, 1};

// Text for a strip in error messages
static std::string strip_text(const Strip& s) {
    return "(" + std::to_string(s.col) + ", " + std::string(1, s.half) + ")";
}

int wire_length(const Wire& w) {
    int total = 0;
    for (int i = 1; i < w.path.size(); i++) {
        total += hole_distance(w.path[i - 1], w.path[i]);
    }
    return total;
}

HashMap<int, std::string> signal_names(const Circuit& c, const Spec& spec) {
    HashMap<int, std::string> names;
    names.put(NET_VCC, "VCC");
    names.put(NET_GND, "GND");
    for (int i = 0; i < spec.inputs.size(); i++) {
        names.put(i, spec.inputs[i]);
    }
    for (int k = 0; k < spec.outputs.size(); k++) {
        int sid = c.outputs[k];
        if (sid >= c.n_inputs && !names.contains(sid)) {
            names.put(sid, spec.outputs[k]);
        }
    }
    for (int gi = 0; gi < c.gates.size(); gi++) {
        int sid = c.n_inputs + gi;
        if (!names.contains(sid)) {
            names.put(sid, "n" + std::to_string(sid));
        }
    }
    return names;
}

int output_net(const Circuit& c, int k) {
    return c.outputs[k];
}

HashMap<std::string, Vec<Strip>> nets(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat) {
    HashMap<int, std::string> names = signal_names(c, spec);
    HashMap<int, Vec<Strip>> by_key;
    by_key[NET_VCC].push(VCC_STRIP);
    by_key[NET_GND].push(GND_STRIP);
    // Chip pins in order of chip index and then pin number
    HashMap<int, int> pins = pin_nets(c, p, cat);
    Vec<int> keys = pins.keys();
    sort_vec(keys);
    for (int key : keys) {
        by_key[pins.get(key)].push(strip_of(pin_hole(p.chips[key_chip(key)].col, key_pin(key))));
    }
    for (int i = 0; i < spec.inputs.size(); i++) {
        by_key[i].push(p.io_strip.get(spec.inputs[i]));
    }
    for (int k = 0; k < spec.outputs.size(); k++) {
        by_key[output_net(c, k)].push(p.io_strip.get(spec.outputs[k]));
    }
    HashMap<std::string, Vec<Strip>> result;
    for (int s = 0; s < by_key.slots(); s++) {
        if (!by_key.alive(s)) {
            continue;
        }
        int key = by_key.key_at(s);
        // Keep each strip once, in first seen order
        Vec<Strip> unique;
        for (const Strip& st : by_key.value_at(s)) {
            if (!unique.contains(st)) {
                unique.push(st);
            }
        }
        if ((key == NET_VCC || key == NET_GND) && unique.size() == 1) {
            continue;
        }
        result.put(names.get(key), unique);
    }
    return result;
}

void Board::take(const Hole& h) {
    taken.insert(h);
    Strip s = strip_of(h);
    if (!is_rail(s)) {
        used[s] += 1;
    }
}

int Board::room(const Strip& s) const {
    if (is_rail(s)) {
        return COLUMNS;
    }
    return STRIP_SIZE - used.get_or(s, 0);
}

Hole Board::free_hole_near(const Strip& s, const Hole& target) const {
    bool found = false;
    Hole best;
    int best_d = 0;
    for (const Hole& h : strip_holes(s)) {
        if (taken.contains(h)) {
            continue;
        }
        int d = hole_distance(h, target);
        if (!found || d < best_d || (d == best_d && h < best)) {
            best = h;
            best_d = d;
            found = true;
        }
    }
    if (!found) {
        throw std::runtime_error("strip " + strip_text(s) + " has no free hole");
    }
    return best;
}

Hole Board::outer_hole(const Strip& s) const {
    if (s.half == 't') {
        for (int r = ROW_A; r <= ROW_E; r++) {
            if (!taken.contains(Hole{r, s.col})) {
                return Hole{r, s.col};
            }
        }
    } else {
        for (int r = ROW_J; r >= ROW_F; r--) {
            if (!taken.contains(Hole{r, s.col})) {
                return Hole{r, s.col};
            }
        }
    }
    throw std::runtime_error("strip " + strip_text(s) + " has no room for a switch or LED");
}

Hole strip_centre(const Strip& s, const Hole& near) {
    if (is_rail(s)) {
        Hole top = s == VCC_STRIP ? Hole{ROW_TP, near.col} : Hole{ROW_TM, near.col};
        Hole bottom = s == VCC_STRIP ? Hole{ROW_BP, near.col} : Hole{ROW_BM, near.col};
        return hole_distance(bottom, near) < hole_distance(top, near) ? bottom : top;
    }
    return s.half == 't' ? Hole{ROW_A + 2, s.col} : Hole{ROW_F + 2, s.col};
}

int strip_distance(const Strip& s_in, const Strip& t_in) {
    Strip s = s_in;
    Strip t = t_in;
    if (is_rail(s)) {
        s = t_in;
        t = s_in;
    }
    Hole a = strip_centre(s, ORIGIN);
    return hole_distance(a, strip_centre(t, a));
}

Strip junction_strip(const Board& board, const Hole& near) {
    bool found = false;
    Strip best;
    int best_d = 0;
    for (int col = 1; col <= COLUMNS; col++) {
        // Top before bottom, the same order as the Python loop
        char halves[2] = {'t', 'b'};
        for (char half : halves) {
            Strip s{col, half};
            if (board.used.get_or(s, 0) != 0) {
                continue;
            }
            int d = hole_distance(strip_centre(s, near), near);
            if (!found || d < best_d || (d == best_d && s < best)) {
                best = s;
                best_d = d;
                found = true;
            }
        }
    }
    if (!found) {
        throw std::runtime_error("no empty strip left for a junction");
    }
    return best;
}

void add_wire(Board& board, Vec<Wire>& wires, const Strip& s, const Strip& t, const std::string& net) {
    Hole a = board.free_hole_near(s, strip_centre(t, strip_centre(s, ORIGIN)));
    Hole b = board.free_hole_near(t, a);
    a = board.free_hole_near(s, b);
    board.take(a);
    board.take(b);
    wires.push(Wire{a, b, Vec<Hole>{a, b}, net});
}

// One possible wire for Kruskal, compared like the Python tuple of distance and both strips
struct Edge {
    int dist;
    Strip s;
    Strip t;

    bool operator<(const Edge& o) const {
        if (dist != o.dist) {
            return dist < o.dist;
        }
        if (s != o.s) {
            return s < o.s;
        }
        return t < o.t;
    }
};

void connect_net(Board& board, Vec<Wire>& wires, const std::string& name, const Vec<Strip>& strips) {
    // Number each strip for the union find, junctions get new numbers as they are added
    HashMap<Strip, int> id;
    Vec<Strip> members = strips;
    for (const Strip& s : members) {
        if (!id.contains(s)) {
            id.put(s, id.size());
        }
    }
    DSU dsu(strips.size() + 2 * COLUMNS + 2);
    int groups_before = -1;
    while (true) {
        MinHeap<Edge> edges;
        for (int i = 0; i < members.size(); i++) {
            for (int j = i + 1; j < members.size(); j++) {
                edges.push(Edge{strip_distance(members[i], members[j]), members[i], members[j]});
            }
        }
        while (!edges.empty()) {
            Edge e = edges.pop();
            if (dsu.find(id.get(e.s)) == dsu.find(id.get(e.t))) {
                continue;
            }
            // A strip with no free hole cannot take another wire
            if (board.room(e.s) < 1 || board.room(e.t) < 1) {
                continue;
            }
            add_wire(board, wires, e.s, e.t, name);
            dsu.unite(id.get(e.s), id.get(e.t));
        }
        HashSet<int> groups;
        for (const Strip& s : strips) {
            groups.insert(dsu.find(id.get(s)));
        }
        if (groups.size() == 1) {
            return;
        }
        // The last junction did not help, so the net cannot be joined
        if (groups_before != -1 && groups.size() >= groups_before) {
            throw std::runtime_error("net " + name + " cannot be joined, its strips are full");
        }
        groups_before = groups.size();
        // Some strips are full, so add an empty strip as a junction
        Strip junction = junction_strip(board, strip_centre(strips[0], ORIGIN));
        members.push(junction);
        if (!id.contains(junction)) {
            id.put(junction, id.size());
        }
    }
}

void connect_power(Board& board, Vec<Wire>& wires, const std::string& name, const Vec<Strip>& strips) {
    Strip rail = name == "VCC" ? VCC_STRIP : GND_STRIP;
    for (const Strip& s : strips) {
        if (is_rail(s)) {
            continue;
        }
        if (board.room(s) < 1) {
            throw std::runtime_error("strip " + strip_text(s) + " has no room for a " + name + " wire");
        }
        Hole a = board.free_hole_near(s, strip_centre(rail, strip_centre(s, ORIGIN)));
        Hole b = board.free_hole_near(rail, a);
        board.take(a);
        board.take(b);
        wires.push(Wire{a, b, Vec<Hole>{a, b}, name});
    }
}

// The holes next to a hole, up, down, left and right
static Vec<Hole> neighbours(const Hole& h) {
    Vec<Hole> steps;
    if (h.row > 0) {
        steps.push(Hole{h.row - 1, h.col});
    }
    if (h.row + 1 < ROW_COUNT) {
        steps.push(Hole{h.row + 1, h.col});
    }
    if (h.col > 1) {
        steps.push(Hole{h.row, h.col - 1});
    }
    if (h.col < COLUMNS) {
        steps.push(Hole{h.row, h.col + 1});
    }
    return steps;
}

// One frontier entry, compared like the Python tuple of f, g and hole
struct RouteNode {
    int f;
    int g;
    Hole h;

    bool operator<(const RouteNode& o) const {
        if (f != o.f) {
            return f < o.f;
        }
        if (g != o.g) {
            return g < o.g;
        }
        return h < o.h;
    }
};

Vec<Hole> route_path(const Hole& a, const Hole& b, const HashSet<Hole>& blocked) {
    MinHeap<RouteNode> frontier;
    frontier.push(RouteNode{hole_distance(a, b), 0, a});
    HashMap<Hole, Hole> came_from;
    HashMap<Hole, int> best_g;
    best_g.put(a, 0);
    while (!frontier.empty()) {
        RouteNode node = frontier.pop();
        if (node.h == b) {
            // Walk back to the start, then reverse
            Vec<Hole> back;
            Hole h = node.h;
            back.push(h);
            while (h != a) {
                h = came_from.get(h);
                back.push(h);
            }
            Vec<Hole> path;
            for (int i = back.size() - 1; i >= 0; i--) {
                path.push(back[i]);
            }
            return path;
        }
        if (node.g > best_g.get(node.h)) {
            continue;
        }
        for (const Hole& next : neighbours(node.h)) {
            if (blocked.contains(next) && next != b) {
                continue;
            }
            int ng = node.g + hole_distance(node.h, next);
            const int* old = best_g.find(next);
            if (old == nullptr || ng < *old) {
                best_g.put(next, ng);
                came_from.put(next, node.h);
                frontier.push(RouteNode{ng + hole_distance(next, b), ng, next});
            }
        }
    }
    return Vec<Hole>();
}

Wiring wire(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, bool route) {
    Board board;
    // Every chip pin takes its hole
    for (const PlacedChip& chip : p.chips) {
        for (int pin = 1; pin <= 14; pin++) {
            board.take(pin_hole(chip.col, pin));
        }
    }
    // Each switch and LED lead takes the outer free hole of its strip
    Wiring w;
    Vec<std::string> io_names = spec.inputs;
    for (const std::string& out : spec.outputs) {
        io_names.push(out);
    }
    for (const std::string& name : io_names) {
        Hole h = board.outer_hole(p.io_strip.get(name));
        board.take(h);
        w.io_hole.put(name, h);
    }
    HashMap<std::string, Vec<Strip>> all_nets = nets(c, spec, p, cat);
    const char* rails[2] = {"VCC", "GND"};
    for (const char* name : rails) {
        const Vec<Strip>* strips = all_nets.find(name);
        if (strips != nullptr) {
            connect_power(board, w.wires, name, *strips);
        }
    }
    Vec<std::string> names;
    for (const std::string& name : all_nets.keys()) {
        if (name != "VCC" && name != "GND") {
            names.push(name);
        }
    }
    sort_vec(names);
    for (const std::string& name : names) {
        connect_net(board, w.wires, name, all_nets.get(name));
    }
    if (route) {
        for (Wire& wr : w.wires) {
            Vec<Hole> path = route_path(wr.a, wr.b, board.taken);
            if (!path.empty()) {
                wr.path = path;
            }
        }
    }
    w.used = board.used;
    return w;
}

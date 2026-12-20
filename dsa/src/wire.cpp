#include "src/wire.h"

#include <stdexcept>

#include "ds/dsu.h"
#include "ds/hash_set.h"
#include "ds/min_heap.h"
#include "ds/sort.h"
#include "src/router.h"

// The hole in row c at column 1, where strip distances are measured from
static const Hole ORIGIN = {ROW_A + 2, 1};

// Text for a strip in error messages
static std::string strip_text(const Strip& s) {
    return "(" + std::to_string(s.col) + ", " + std::string(1, s.half) + ")";
}

Wire straight_wire(const Hole& a, const Hole& b, const std::string& net) {
    Wire w;
    w.a = a;
    w.b = b;
    w.path = Vec<int>{point_of(a), point_of(b)};
    w.net = net;
    return w;
}

double wire_length(const Wire& w) {
    return path_length(w.path);
}

double total_length(const Wiring& w) {
    double total = 0;
    for (const Wire& x : w.wires) {
        total += wire_length(x);
    }
    return total;
}

bool is_power(const Wire& w) {
    return w.net == "VCC" || w.net == "GND";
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
    taken.set(point_of(h));
    Strip s = strip_of(h);
    if (!is_rail(s)) {
        used[s] += 1;
    }
}

bool Board::is_taken(const Hole& h) const {
    return taken.test(point_of(h));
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
        if (is_taken(h)) {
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
            if (!is_taken(Hole{r, s.col})) {
                return Hole{r, s.col};
            }
        }
    } else {
        for (int r = ROW_J; r >= ROW_F; r--) {
            if (!is_taken(Hole{r, s.col})) {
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
    wires.push(straight_wire(a, b, net));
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
        wires.push(straight_wire(a, b, name));
    }
}

// A board with every chip, switch and LED on it and the two end holes of every wire picked
struct Layout {
    Board board;
    Vec<Wire> wires;
    HashMap<std::string, Hole> io_hole;
};

static Layout lay_out(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat) {
    Layout out;
    // Every chip pin takes its hole
    for (const PlacedChip& chip : p.chips) {
        for (int pin = 1; pin <= 14; pin++) {
            out.board.take(pin_hole(chip.col, pin));
        }
    }
    // Each switch and LED lead takes the outer free hole of its strip
    Vec<std::string> io_names = spec.inputs;
    for (const std::string& name : spec.outputs) {
        io_names.push(name);
    }
    for (const std::string& name : io_names) {
        Hole h = out.board.outer_hole(p.io_strip.get(name));
        out.board.take(h);
        out.io_hole.put(name, h);
    }
    HashMap<std::string, Vec<Strip>> all_nets = nets(c, spec, p, cat);
    const char* rails[2] = {"VCC", "GND"};
    for (const char* name : rails) {
        const Vec<Strip>* strips = all_nets.find(name);
        if (strips != nullptr) {
            connect_power(out.board, out.wires, name, *strips);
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
        connect_net(out.board, out.wires, name, all_nets.get(name));
    }
    return out;
}

// Count the used holes of each strip again, wires may have moved to other holes of their net
static HashMap<Strip, int> count_used(const Bitset& taken) {
    HashMap<Strip, int> used;
    for (int k = 0; k < POINT_COUNT; k++) {
        if (taken.test(k) && !is_rail(strip_of(hole_at(k)))) {
            used[strip_of(hole_at(k))] += 1;
        }
    }
    return used;
}

// Write the routed paths into the wires and pack everything into one answer
static Wiring finish_wiring(Router& router, const HashMap<std::string, Hole>& io_hole, int unrouted) {
    Meetings met = router.finish();
    Wiring w;
    w.wires = router.wires;
    w.used = count_used(router.taken);
    w.io_hole = io_hole;
    w.unrouted = unrouted;
    w.crossings = met.crossings;
    w.overlaps = met.overlaps;
    return w;
}

Wiring wire(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, bool route, bool fast,
            int seed) {
    Layout lay = lay_out(c, spec, p, cat);
    if (!route) {
        Wiring w;
        w.wires = lay.wires;
        w.used = lay.board.used;
        w.io_hole = lay.io_hole;
        return w;
    }
    Router router(lay.wires, lay.board.taken, p);
    router.route_all(fast, seed);
    return finish_wiring(router, lay.io_hole, router.missing());
}

// True when two wires belong to the same net and join the same two strips, in either direction
static bool same_job(const Wire& x, const Wire& y) {
    if (x.net != y.net) {
        return false;
    }
    Strip xa = strip_of(x.a);
    Strip xb = strip_of(x.b);
    Strip ya = strip_of(y.a);
    Strip yb = strip_of(y.b);
    return (xa == ya && xb == yb) || (xa == yb && xb == ya);
}

// The hole itself when it is free, otherwise the first free hole of its strip
static Hole free_hole(const Hole& h, const Bitset& taken) {
    if (!taken.test(point_of(h))) {
        return h;
    }
    for (const Hole& other : strip_holes(strip_of(h))) {
        if (!taken.test(point_of(other))) {
            return other;
        }
    }
    return h;
}

// The holes taken by chips, switches and LEDs alone, without any wire end
static Bitset without_wires(const Layout& lay) {
    Bitset base = lay.board.taken;
    for (const Wire& w : lay.wires) {
        base.reset(point_of(w.a));
        base.reset(point_of(w.b));
    }
    return base;
}

// The old wire each new wire can reuse, or minus one, and the holes those old wires plug into are marked as taken
static Vec<int> match_old_wires(const Vec<Wire>& wires, const Vec<Wire>& old, Bitset& taken) {
    Vec<int> match;
    Vec<bool> gone;
    gone.resize(old.size(), false);
    for (const Wire& w : wires) {
        int found = -1;
        for (int k = 0; k < old.size() && found == -1; k++) {
            bool free = !taken.test(point_of(old[k].a)) && !taken.test(point_of(old[k].b));
            if (!gone[k] && !old[k].steps.empty() && free && same_job(w, old[k])) {
                found = k;
            }
        }
        if (found != -1) {
            gone[found] = true;
            taken.set(point_of(old[found].a));
            taken.set(point_of(old[found].b));
        }
        match.push(found);
    }
    return match;
}

// True when a path still runs clear of every plugged hole
static bool still_clear(const Vec<int>& steps, const Bitset& taken) {
    for (int i = 1; i + 1 < steps.size(); i++) {
        if (taken.test(steps[i])) {
            return false;
        }
    }
    return true;
}

Wiring rewire(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, const Wiring& old,
              double give_up_at) {
    Layout lay = lay_out(c, spec, p, cat);
    Vec<Wire>& wires = lay.wires;
    Bitset taken = without_wires(lay);
    Vec<int> match = match_old_wires(wires, old.wires, taken);
    for (int i = 0; i < wires.size(); i++) {
        if (match[i] != -1) {
            wires[i].a = old.wires[match[i]].a;
            wires[i].b = old.wires[match[i]].b;
            continue;
        }
        // Wires without an old path keep their own ends when free, or move to another free hole of the same strip
        wires[i].a = free_hole(wires[i].a, taken);
        wires[i].b = free_hole(wires[i].b, taken);
        taken.set(point_of(wires[i].a));
        taken.set(point_of(wires[i].b));
    }
    Router router(wires, taken, p);
    router.give_up_at = give_up_at;
    // An old path is kept only when nothing plugged now touches its way
    for (int i = 0; i < wires.size(); i++) {
        if (match[i] != -1 && still_clear(old.wires[match[i]].steps, taken)) {
            router.paths[i] = old.wires[match[i]].steps;
        }
    }
    router.route_missing();
    // A wire that found no way now gets none later, so the count is taken here
    int unrouted = router.missing();
    router.flatten();
    return finish_wiring(router, lay.io_hole, unrouted);
}

Wiring polish(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, const Wiring& old) {
    Layout lay = lay_out(c, spec, p, cat);
    // The pins and leads stay, the wire ends are the ones of the finished board
    Bitset taken = without_wires(lay);
    Vec<Wire> wires = old.wires;
    for (const Wire& w : wires) {
        taken.set(point_of(w.a));
        taken.set(point_of(w.b));
    }
    Router router(wires, taken, p);
    for (int i = 0; i < wires.size(); i++) {
        router.paths[i] = wires[i].steps;
    }
    // Each wire is judged on its own, so one wire that finds nothing better never spoils the others
    router.straighten(true);
    router.flatten();
    return finish_wiring(router, lay.io_hole, old.unrouted);
}

// One straight piece of a wire with both ends in half steps
struct Piece {
    int wire = 0;
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;
};

// Which side of the line from one point to another a third point lies on, zero means on the line
static int side_of(int ax, int ay, int bx, int by, int cx, int cy) {
    int v = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    return (v > 0) - (v < 0);
}

// True when a point lies inside the box around a piece
static bool in_box(const Piece& p, int x, int y) {
    bool x_fits = (p.x1 <= x && x <= p.x2) || (p.x2 <= x && x <= p.x1);
    bool y_fits = (p.y1 <= y && y <= p.y2) || (p.y2 <= y && y <= p.y1);
    return x_fits && y_fits;
}

// Add one contact when two pieces cross each other or share a point
static void count_contact(const Piece& p, const Piece& q, Contacts& total) {
    int d1 = side_of(q.x1, q.y1, q.x2, q.y2, p.x1, p.y1);
    int d2 = side_of(q.x1, q.y1, q.x2, q.y2, p.x2, p.y2);
    int d3 = side_of(p.x1, p.y1, p.x2, p.y2, q.x1, q.y1);
    int d4 = side_of(p.x1, p.y1, p.x2, p.y2, q.x2, q.y2);
    if (d1 * d2 < 0 && d3 * d4 < 0) {
        total.crossings++;
    } else if ((d1 == 0 && in_box(q, p.x1, p.y1)) || (d2 == 0 && in_box(q, p.x2, p.y2)) ||
               (d3 == 0 && in_box(p, q.x1, q.y1)) || (d4 == 0 && in_box(p, q.x2, q.y2))) {
        total.overlaps++;
    }
}

Contacts wire_overlaps(const Vec<Wire>& wires) {
    const Grid& g = grid();
    Vec<Piece> pieces;
    for (int k = 0; k < wires.size(); k++) {
        const Vec<int>& path = wires[k].path;
        for (int i = 1; i < path.size(); i++) {
            int a = path[i - 1];
            int b = path[i];
            pieces.push(Piece{k, g.col2[a], g.y2[a], g.col2[b], g.y2[b]});
        }
    }
    Contacts total;
    for (int i = 0; i < pieces.size(); i++) {
        for (int j = i + 1; j < pieces.size(); j++) {
            // Wires of one net may meet
            if (wires[pieces[i].wire].net != wires[pieces[j].wire].net) {
                count_contact(pieces[i], pieces[j], total);
            }
        }
    }
    return total;
}

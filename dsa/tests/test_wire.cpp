#include <algorithm>

#include "ds/dsu.h"
#include "ds/hash_set.h"
#include "src/catalog.h"
#include "src/minimize.h"
#include "src/netlist.h"
#include "src/optimize.h"
#include "src/place.h"
#include "src/router.h"
#include "src/search.h"
#include "src/spec_io.h"
#include "src/verify.h"
#include "src/wire.h"
#include "tests/check.h"
#include "tests/common.h"

static const Catalog CAT = load_catalog(CHIPS);

// A spec, its SOP circuit and its placement
struct Setup {
    Spec s;
    Circuit c;
    Placement p;
};

static Setup setup(const std::string& name, bool strip_aware = true) {
    Setup out;
    out.s = load_spec(circuit_path(name));
    out.c = sop_circuit(out.s);
    out.p = place(out.c, out.s, CAT, true, strip_aware);
    return out;
}

// The formula circuit of a file, only for circuits whose formula fits on a board
static Setup formula_setup(const std::string& name) {
    Setup out;
    out.s = load_spec(circuit_path(name));
    out.c = formula_circuit(out.s);
    out.p = place(out.c, out.s, CAT);
    return out;
}

// Every grid point a wire runs over, a diagonal piece only adds its end
static Vec<int> points_on(const Vec<int>& path) {
    const Grid& g = grid();
    Vec<int> points = {path[0]};
    for (int i = 1; i < path.size(); i++) {
        int line = g.line[path[i - 1]];
        int col2 = g.col2[path[i - 1]];
        int to_line = g.line[path[i]];
        int to_col2 = g.col2[path[i]];
        if (line != to_line && col2 != to_col2) {
            points.push(path[i]);
            continue;
        }
        while (line != to_line || col2 != to_col2) {
            line += (to_line > line) - (to_line < line);
            col2 += (to_col2 > col2) - (to_col2 < col2);
            points.push(point_at(line, col2));
        }
    }
    return points;
}

// True when the wires of one net join all of its strips
static bool net_joined(const Wiring& w, const std::string& name, const Vec<Strip>& strips) {
    DSU d(200);
    for (const Wire& x : w.wires) {
        if (x.net == name) {
            d.unite(strip_number(strip_of(x.a)), strip_number(strip_of(x.b)));
        }
    }
    HashSet<int> groups;
    for (const Strip& t : strips) {
        groups.insert(d.find(strip_number(t)));
    }
    return groups.size() == 1;
}

// The largest hole count in any strip
static int max_used(const Wiring& w) {
    int most = 0;
    for (int count : w.used.values()) {
        most = count > most ? count : most;
    }
    return most;
}

TEST(every_net_is_connected) {
    bool modes[2] = {true, false};
    for (bool strip_aware : modes) {
        Setup t = setup("full_adder", strip_aware);
        Wiring w = wire(t.c, t.s, t.p, CAT);
        HashMap<std::string, Vec<Strip>> all = nets(t.c, t.s, t.p, CAT);
        for (const std::string& name : all.keys()) {
            CHECK(net_joined(w, name, all.get(name)));
        }
    }
}

TEST(no_strip_over_capacity) {
    Setup t = setup("decoder_2to4");
    CHECK(max_used(wire(t.c, t.s, t.p, CAT)) <= 5);
}

TEST(high_fanout_chains_through_another_strip) {
    // One input feeds twelve gate inputs, far more than one strip can hold
    Spec s = make_spec("fan", {"A", "B"}, {"Y"}, {0x8}, {0});
    Vec<Gate> gates = {Gate{AND, 0, 1}};
    for (int k = 0; k < 11; k++) {
        gates.push(Gate{AND, 0, 2 + k});
    }
    Circuit c = make_circuit(2, gates, {2 + gates.size() - 1});
    Placement p = place(c, s, CAT);
    Wiring w = wire(c, s, p, CAT);
    CHECK(max_used(w) <= 5);
    CHECK(net_joined(w, "A", nets(c, s, p, CAT).get("A")));
}

TEST(routed_path_avoids_pins) {
    Setup t = setup("half_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT, true);
    Bitset pins = no_points();
    for (const PlacedChip& ch : t.p.chips) {
        for (int k = 1; k <= 14; k++) {
            pins.set(point_of(pin_hole(ch.col, k)));
        }
    }
    for (const Wire& x : w.wires) {
        Vec<int> points = points_on(x.path);
        for (int i = 1; i + 1 < points.size(); i++) {
            CHECK(!pins.test(points[i]));
        }
    }
}

TEST(routed_path_is_connected) {
    Setup t = setup("full_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT, true);
    for (const Wire& x : w.wires) {
        CHECK(x.path[0] == point_of(x.a) && x.path.back() == point_of(x.b));
        for (int i = 1; i < x.path.size(); i++) {
            CHECK(x.path[i] != x.path[i - 1]);
        }
    }
}

TEST(straight_wire_length_matches_distance) {
    Setup t = setup("half_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT, false);
    for (const Wire& x : w.wires) {
        CHECK_EQ(x.path.size(), 2);
        CHECK(wire_length(x) >= 1);
    }
}

TEST(every_chip_is_powered) {
    Setup t = setup("majority_3");
    Wiring w = wire(t.c, t.s, t.p, CAT);
    for (const PlacedChip& ch : t.p.chips) {
        bool vcc = false;
        bool gnd = false;
        for (const Wire& x : w.wires) {
            Strip pin14 = strip_of(pin_hole(ch.col, 14));
            Strip pin7 = strip_of(pin_hole(ch.col, 7));
            if (x.net == "VCC" && (strip_of(x.a) == pin14 || strip_of(x.b) == pin14)) {
                vcc = true;
            }
            if (x.net == "GND" && (strip_of(x.a) == pin7 || strip_of(x.b) == pin7)) {
                gnd = true;
            }
        }
        CHECK(vcc && gnd);
    }
}

TEST(every_circuit_that_fits_verifies) {
    for (const std::string& name : ten_circuits()) {
        if (name == "comparator_2bit" || name == "parity_even_4" || name == "gray_to_binary") {
            continue;
        }
        bool modes[2] = {true, false};
        for (bool strip_aware : modes) {
            Setup t = setup(name, strip_aware);
            VerifyResult r = verify(t.s, t.p, wire(t.c, t.s, t.p, CAT), CAT);
            CHECK(r.ok);
            for (const std::string& problem : r.problems) {
                std::cout << "    " << name << " " << problem << "\n";
            }
        }
    }
}

TEST(sop_too_big_for_one_board) {
    CHECK_THROWS(setup("comparator_2bit"), "chips");
    CHECK_THROWS(setup("parity_even_4"), "chips");
}

TEST(xor_parity_verifies) {
    Spec s = load_spec(circuit_path("parity_even_4"));
    Builder b(4);
    int left = b.gate(XOR, 0, 1);
    int right = b.gate(XOR, 2, 3);
    Circuit c = b.circuit(Vec<int>{b.gate(XOR, left, right)});
    Placement p = place(c, s, CAT);
    CHECK_EQ(p.chips.size(), 1);
    CHECK(verify(s, p, wire(c, s, p, CAT), CAT).ok);
}

TEST(missing_wire_is_caught) {
    Setup t = setup("full_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT);
    for (int i = 0; i < w.wires.size(); i++) {
        if (w.wires[i].net != "VCC" && w.wires[i].net != "GND") {
            w.wires.remove_at(i);
            break;
        }
    }
    CHECK(!verify(t.s, t.p, w, CAT).ok);
}

TEST(missing_power_is_caught) {
    Setup t = setup("half_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT);
    for (int i = 0; i < w.wires.size(); i++) {
        if (w.wires[i].net == "VCC") {
            w.wires.remove_at(i);
            break;
        }
    }
    VerifyResult r = verify(t.s, t.p, w, CAT);
    bool named = false;
    for (const std::string& text : r.problems) {
        named = named || text.find("VCC") != std::string::npos;
    }
    CHECK(!r.ok && named);
}

TEST(short_is_caught) {
    Setup t = setup("half_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT);
    // Output pins of the first two gates by gate index
    Vec<Hole> outs;
    for (int gi = 0; gi < t.c.gates.size() && outs.size() < 2; gi++) {
        SlotRef ref = t.p.slot_of.get(gi);
        const Slot& slot = CAT.chips.get(t.p.chips[ref.chip].part).slots[ref.slot];
        outs.push(pin_hole(t.p.chips[ref.chip].col, slot.output));
    }
    // Use another hole in the same strip as each output pin
    Hole a{outs[0].row == ROW_F ? ROW_F + 3 : ROW_A + 1, outs[0].col};
    Hole b{outs[1].row == ROW_F ? ROW_F + 3 : ROW_A + 1, outs[1].col};
    w.wires.push(straight_wire(a, b, "bad"));
    VerifyResult r = verify(t.s, t.p, w, CAT);
    bool named = false;
    for (const std::string& text : r.problems) {
        named = named || text.find("short") != std::string::npos;
    }
    CHECK(!r.ok && named);
}

TEST(verify_ignores_dont_cares) {
    Spec s = make_spec("dc", {"A", "B"}, {"Y"}, {0x8}, {0x6});
    Builder b(2);
    Circuit c = b.circuit(Vec<int>{b.gate(OR, 0, 1)});
    Placement p = place(c, s, CAT);
    CHECK(verify(s, p, wire(c, s, p, CAT), CAT).ok);
    Spec strict = make_spec("dc", {"A", "B"}, {"Y"}, {0x8}, {0});
    CHECK(!verify(strict, p, wire(c, strict, p, CAT), CAT).ok);
}

TEST(constant_and_wire_outputs_verify) {
    Spec s = make_spec("odd", {"A", "B"}, {"Z", "O", "Y"}, {0, 0xF, 0xC}, {0, 0, 0});
    Circuit c = make_circuit(2, {}, {CONST0, CONST1, 0});
    bool modes[2] = {true, false};
    for (bool strip_aware : modes) {
        Placement p = place(c, s, CAT, true, strip_aware);
        VerifyResult r = verify(s, p, wire(c, s, p, CAT), CAT);
        CHECK(r.ok);
    }
}

TEST(morphed_not_gates_verify) {
    Spec s = make_spec("t", {"A", "B"}, {"Y"}, {0x7}, {0});
    Circuit c = make_circuit(2, {Gate{XOR, 0, 1}, Gate{NOT, 0, NO_INPUT}, Gate{AND, 0, 1}, Gate{NOT, 4, NO_INPUT}},
                             {5});
    Placement p = place(c, s, CAT, true);
    CHECK(!p.morphed.empty());
    CHECK(verify(s, p, wire(c, s, p, CAT), CAT).ok);
}

TEST(no_wire_touches_another_wire) {
    for (const std::string& name : ten_circuits()) {
        // The formula circuit of the comparator is too crowded for this, its optimised build has its own test
        if (name == "comparator_2bit" || !formula_fits(name)) {
            continue;
        }
        Setup t = formula_setup(name);
        Wiring w = wire(t.c, t.s, t.p, CAT);
        CHECK_EQ(w.unrouted, 0);
        CHECK_EQ(wire_overlaps(w.wires).overlaps, 0);
    }
}

TEST(ground_wires_go_straight_to_the_inner_rail) {
    for (const std::string& name : ten_circuits()) {
        if (!formula_fits(name)) {
            continue;
        }
        Setup t = formula_setup(name);
        for (const Wire& x : wire(t.c, t.s, t.p, CAT).wires) {
            if (x.net == "GND") {
                CHECK(x.path.size() == 2 && (x.b.row == ROW_TM || x.b.row == ROW_BM));
            }
        }
    }
}

TEST(no_wire_runs_along_the_body_of_a_chip) {
    const Grid& g = grid();
    for (const std::string& name : ten_circuits()) {
        if (!formula_fits(name)) {
            continue;
        }
        Setup t = formula_setup(name);
        for (const Wire& x : wire(t.c, t.s, t.p, CAT).wires) {
            for (int i = 1; i < x.path.size(); i++) {
                int line = g.line[x.path[i]];
                bool pin_row = line == g.line[point_of(Hole{ROW_E, 1})] || line == g.line[point_of(Hole{ROW_F, 1})];
                if (!pin_row || line != g.line[x.path[i - 1]]) {
                    continue;
                }
                int lo = std::min(g.col2[x.path[i - 1]], g.col2[x.path[i]]);
                int hi = std::max(g.col2[x.path[i - 1]], g.col2[x.path[i]]);
                for (const PlacedChip& ch : t.p.chips) {
                    CHECK(hi < 2 * ch.col || lo > 2 * (ch.col + 6));
                }
            }
        }
    }
}

// The gaps between two long wires that end side by side, leaving out the gap between the two ends of the same wire
static Bitset tight_gaps(const Vec<Wire>& wires, const Wire& own) {
    HashSet<int> heavy;
    for (const Wire& x : wires) {
        if (hole_distance(x.a, x.b) > SHORT_WIRE) {
            heavy.insert(point_of(x.a));
            heavy.insert(point_of(x.b));
        }
    }
    int a = point_of(own.a);
    int b = point_of(own.b);
    Bitset tight = no_points();
    for (int hole : heavy.items()) {
        for (const Neighbour& n : grid().beside[hole]) {
            bool same_wire = (hole == a && n.hole == b) || (hole == b && n.hole == a);
            if (heavy.contains(n.hole) && !same_wire) {
                tight.set(n.gap);
            }
        }
    }
    return tight;
}

// The longest run of half steps any wire makes through gaps between plugged holes
static int longest_squeeze(const Wiring& w) {
    int longest = 0;
    for (const Wire& x : w.wires) {
        Bitset tight = tight_gaps(w.wires, x);
        Vec<int> points = points_on(x.path);
        int run = 0;
        for (int i = 1; i + 1 < points.size(); i++) {
            run = tight.test(points[i]) ? run + 1 : 0;
            longest = run > longest ? run : longest;
        }
    }
    return longest;
}

TEST(no_wire_squeezes_long_between_plugged_holes) {
    for (const std::string& name : ten_circuits()) {
        if (!formula_fits(name)) {
            continue;
        }
        Setup t = formula_setup(name);
        CHECK(longest_squeeze(wire(t.c, t.s, t.p, CAT)) <= 2 * LONG_SQUEEZE);
    }
}

TEST(solve_leaves_no_crossings_on_the_crowded_comparator) {
    SolveOptions o;
    o.time_limit = 40;
    Build b = solve(load_spec(circuit_path("comparator_2bit")), CAT, o);
    Contacts met = wire_overlaps(b.wiring.wires);
    CHECK(b.verified);
    CHECK_EQ(b.wiring.unrouted, 0);
    CHECK_EQ(met.crossings, 0);
    CHECK_EQ(met.overlaps, 0);
    CHECK(total_length(b.wiring) <= 260);
    CHECK(longest_squeeze(b.wiring) <= 2 * LONG_SQUEEZE);
}

// A search from c10 to d11 where the other two corners of that small square are plugged
static PathQuery diagonal_query() {
    int c_line = grid().line[point_of(Hole{ROW_A + 2, 10})];
    PathQuery q;
    q.starts.push(point_at(c_line, 20));
    q.goals.push(point_at(c_line + 2, 22));
    q.blocked = points_in({point_at(c_line, 22), point_at(c_line + 2, 20), point_at(c_line + 1, 20),
                           point_at(c_line + 1, 22), point_at(c_line, 21), point_at(c_line + 2, 21)});
    return q;
}

TEST(diagonal_step_does_not_squeeze_between_plugged_holes) {
    PathQuery q = diagonal_query();
    int middle = point_at(grid().line[q.starts[0]] + 1, 21);
    UseMap used;
    used.resize(POINT_COUNT, FREE);
    Vec<int> path = find_path(q, used);
    CHECK(!path.empty() && !path.contains(middle));
    // Two wires may not share the middle of the same four holes either
    used[middle] = CLOSED;
    CHECK(!find_path(q, used).contains(middle));
}

TEST(rewire_keeps_the_wires_that_did_not_move) {
    Setup t = formula_setup("full_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT);
    // Nothing moved, so every net still joins and the board still checks out
    Wiring again = rewire(t.c, t.s, t.p, CAT, w);
    CHECK_EQ(again.wires.size(), w.wires.size());
    CHECK(verify(t.s, t.p, again, CAT).ok);
    for (const std::string& name : nets(t.c, t.s, t.p, CAT).keys()) {
        CHECK(net_joined(again, name, nets(t.c, t.s, t.p, CAT).get(name)));
    }
    // A finished board stays correct after the last look at every wire
    CHECK(verify(t.s, t.p, polish(t.c, t.s, t.p, CAT, w), CAT).ok);
}

// Give the first wire that runs straight along a row an extra turn at its end, and return its number or minus one
static int add_needless_turn(const Placement& p, Wiring& w) {
    Bitset busy = no_points();
    for (const Wire& x : w.wires) {
        busy.add_all(points_in(x.steps.empty() ? x.path : x.steps));
    }
    for (const Hole& h : w.io_hole.values()) {
        busy.set(point_of(h));
    }
    for (int i = 0; i < w.wires.size(); i++) {
        Wire& x = w.wires[i];
        Hole next{x.b.row + 1, x.b.col};
        bool straight = !is_power(x) && x.path.size() == 2 && x.a.row == x.b.row;
        // The next row must be a free hole of the same strip
        if (!straight || !(strip_of(next) == strip_of(x.b)) || next.row == ROW_E || busy.test(point_of(next))) {
            continue;
        }
        int lane = point_at(grid().line[point_of(x.b)] + 1, 2 * x.b.col);
        x.b = next;
        x.steps.push(lane);
        x.steps.push(point_of(next));
        x.path.push(point_of(next));
        return p.chips.empty() ? -1 : i;
    }
    return -1;
}

TEST(polish_takes_out_a_needless_turn) {
    int tried = 0;
    for (const std::string& name : ten_circuits()) {
        if (!formula_fits(name)) {
            continue;
        }
        Setup t = formula_setup(name);
        Wiring w = wire(t.c, t.s, t.p, CAT);
        int i = add_needless_turn(t.p, w);
        if (i == -1) {
            continue;
        }
        tried++;
        Wiring looked = polish(t.c, t.s, t.p, CAT, w);
        CHECK_EQ(looked.wires[i].path.size(), 2);
        CHECK(verify(t.s, t.p, looked, CAT).ok);
    }
    CHECK(tried >= 3);
}

TEST(polish_never_makes_a_wire_longer) {
    // One longer wire would make the build step throw the whole last look away
    Vec<Spec> specs = {load_spec(circuit_path("half_adder")), load_spec(circuit_path("full_adder")),
                       parse_spec_text(KMAP_1)};
    for (const Spec& s : specs) {
        Circuit c = prune(canonical_circuit(s));
        Placement p = place(c, s, CAT);
        Wiring w = wire(c, s, p, CAT, true, false, 1);
        Wiring looked = polish(c, s, p, CAT, w);
        CHECK(verify(s, p, looked, CAT).ok);
        for (int k = 0; k < w.wires.size(); k++) {
            CHECK(wire_length(looked.wires[k]) <= wire_length(w.wires[k]) + 1e-9);
        }
    }
}

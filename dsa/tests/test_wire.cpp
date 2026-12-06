#include "ds/dsu.h"
#include "ds/hash_set.h"
#include "src/catalog.h"
#include "src/minimize.h"
#include "src/netlist.h"
#include "src/place.h"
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
    HashSet<Hole> pins;
    for (const PlacedChip& ch : t.p.chips) {
        for (int k = 1; k <= 14; k++) {
            pins.insert(pin_hole(ch.col, k));
        }
    }
    for (const Wire& x : w.wires) {
        for (int i = 1; i + 1 < x.path.size(); i++) {
            CHECK(!pins.contains(x.path[i]));
        }
    }
}

TEST(routed_path_is_connected) {
    Setup t = setup("full_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT, true);
    for (const Wire& x : w.wires) {
        CHECK(x.path[0] == x.a && x.path.back() == x.b);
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
        if (name == "comparator_2bit" || name == "parity_even_4") {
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
    w.wires.push(Wire{a, b, Vec<Hole>{a, b}, "bad"});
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

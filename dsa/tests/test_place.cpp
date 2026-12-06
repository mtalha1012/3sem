#include "ds/hash_set.h"
#include "ds/sort.h"
#include "src/board.h"
#include "src/catalog.h"
#include "src/minimize.h"
#include "src/place.h"
#include "src/spec_io.h"
#include "tests/check.h"
#include "tests/common.h"

static const Catalog CAT = load_catalog(CHIPS);
static const Spec SPEC2 = make_spec("two", {"A", "B"}, {"Y"}, {0x6}, {0});

// Every strip that holds a pin of some chip
static HashSet<Strip> chip_strips(const Placement& p) {
    HashSet<Strip> out;
    for (const PlacedChip& ch : p.chips) {
        for (int k = 1; k <= 14; k++) {
            out.insert(strip_of(pin_hole(ch.col, k)));
        }
    }
    return out;
}

TEST(pin_holes_follow_the_chip) {
    CHECK(pin_hole(10, 1) == (Hole{ROW_F, 10}));
    CHECK(pin_hole(10, 7) == (Hole{ROW_F, 16}));
    CHECK(pin_hole(10, 8) == (Hole{ROW_E, 16}));
    CHECK(pin_hole(10, 14) == (Hole{ROW_E, 10}));
    CHECK(strip_of(pin_hole(10, 14)) == (Strip{10, 't'}));
    CHECK(hole_name(Hole{ROW_A + 2, 12}) == "c12");
    CHECK(hole_name(Hole{ROW_TP, 3}) == "top plus rail 3");
}

TEST(centre_gap_counts_two) {
    CHECK_EQ(hole_distance(Hole{ROW_E, 5}, Hole{ROW_F, 5}), 2);
    CHECK_EQ(hole_distance(Hole{ROW_A, 1}, Hole{ROW_A, 4}), 3);
}

TEST(holes_compare_like_python_row_names) {
    CHECK(Hole{ROW_BP, 5} < Hole{ROW_TP, 1});
    CHECK(Hole{ROW_TM, 9} < Hole{ROW_A, 1});
    CHECK(Hole{ROW_E, 9} < Hole{ROW_F, 1});
    CHECK(Strip{3, '+'} < Strip{3, 'b'});
    CHECK(Strip{3, 'b'} < Strip{3, 't'});
}

TEST(every_gate_gets_its_own_slot) {
    Spec s = load_spec(circuit_path("full_adder"));
    Circuit c = sop_circuit(s);
    Placement p = place(c, s, CAT);
    CHECK_EQ(p.slot_of.size(), c.gates.size());
    HashSet<int> used;
    for (const SlotRef& r : p.slot_of.values()) {
        used.insert(r.chip * 100 + r.slot);
    }
    CHECK_EQ(used.size(), c.gates.size());
}

TEST(slots_match_gate_kinds) {
    Spec s = load_spec(circuit_path("kmap_2"));
    Circuit c = sop_circuit(s);
    Placement p = place(c, s, CAT, false);
    for (int gi : p.slot_of.keys()) {
        CHECK(CAT.chips.get(p.chips[p.slot_of.get(gi).chip].part).kind == c.gates[gi].kind);
    }
}

TEST(morph_saves_a_chip) {
    Circuit c = make_circuit(2, {Gate{NAND, 0, 1}, Gate{NAND, 0, 2}, Gate{NAND, 1, 3}, Gate{NOT, 4, NO_INPUT}}, {5});
    Placement with_morph = place(c, SPEC2, CAT, true);
    CHECK_EQ(with_morph.chips.size(), 1);
    CHECK(with_morph.morphed.size() == 1 && with_morph.morphed.contains(3));
    CHECK_EQ(place(c, SPEC2, CAT, false).chips.size(), 2);
}

TEST(chips_do_not_overlap) {
    Spec s = load_spec(circuit_path("full_adder"));
    Placement p = place(sop_circuit(s), s, CAT);
    Vec<int> cols;
    for (const PlacedChip& ch : p.chips) {
        cols.push(ch.col);
    }
    sort_vec(cols);
    CHECK_EQ(cols.size(), 6);
    for (int i = 1; i < cols.size(); i++) {
        CHECK(cols[i] - cols[i - 1] >= 8);
    }
    CHECK(cols[0] > s.n() && cols.back() + 6 < 63 - s.outputs.size() + 1);
}

TEST(board_full_reports_error) {
    Vec<Gate> gates;
    for (int i = 0; i < 40; i++) {
        gates.push(Gate{AND, 0, 1});
    }
    Circuit c = make_circuit(2, gates, {2});
    CHECK_THROWS(place(c, SPEC2, CAT), "chips");
    bool right_type = false;
    try {
        place(c, SPEC2, CAT);
    } catch (const BoardFullError&) {
        right_type = true;
    }
    CHECK(right_type);
}

TEST(capacity_shrinks_with_more_pins) {
    CHECK_EQ(board_capacity(SPEC2), 7);
    CHECK_EQ(board_capacity(load_spec(circuit_path("comparator_2bit"))), 6);
}

TEST(strip_aware_plugs_io_into_pin_strips) {
    Spec s = load_spec(circuit_path("half_adder"));
    Circuit b = sop_circuit(s);
    Placement p = place(b, s, CAT, true, true);
    HashSet<Strip> strips = chip_strips(p);
    for (const std::string& name : p.io_strip.keys()) {
        CHECK(strips.contains(p.io_strip.get(name)));
    }
    Placement plain = place(b, s, CAT, true, false);
    HashSet<Strip> plain_strips = chip_strips(plain);
    for (const std::string& name : plain.io_strip.keys()) {
        CHECK(!plain_strips.contains(plain.io_strip.get(name)));
    }
    CHECK_EQ(p.io_strip.size(), s.inputs.size() + s.outputs.size());
}

TEST(output_equal_to_input_shares_the_switch_strip) {
    Spec s = make_spec("wire", {"A"}, {"Y"}, {0x2}, {0});
    Placement p = place(make_circuit(1, {}, {0}), s, CAT, true, true);
    CHECK(p.chips.empty());
    CHECK(p.io_strip.get("Y") == p.io_strip.get("A"));
}

TEST(search_records_stats) {
    Spec s = load_spec(circuit_path("full_adder"));
    HashMap<std::string, double> stats;
    place(sop_circuit(s), s, CAT, true, true, &stats);
    CHECK(stats.get("nodes") >= 1 && stats.get("backtracks") >= 0);
}

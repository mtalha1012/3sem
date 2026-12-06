#include <cstdio>
#include <fstream>

#include "src/catalog.h"
#include "src/spec_io.h"
#include "src/truth.h"
#include "tests/check.h"
#include "tests/common.h"

TEST(var_masks_three_inputs) {
    CHECK_EQ(var_mask(0, 3), 0xF0u);
    CHECK_EQ(var_mask(1, 3), 0xCCu);
    CHECK_EQ(var_mask(2, 3), 0xAAu);
}

TEST(full_mask_five_inputs) {
    CHECK_EQ(full_mask(1), 0x3u);
    CHECK_EQ(full_mask(3), 0xFFu);
    CHECK_EQ(full_mask(5), 0xFFFFFFFFu);
}

TEST(full_mask_six_inputs_sets_all_64_bits) {
    CHECK_EQ(full_mask(6), 0xFFFFFFFFFFFFFFFFull);
    CHECK_EQ(popcount(full_mask(6)), 64);
    // The first input is 1 on the top half of the 64 rows
    CHECK_EQ(var_mask(0, 6), 0xFFFFFFFF00000000ull);
    CHECK_EQ(var_mask(5, 6), 0xAAAAAAAAAAAAAAAAull);
    CHECK(rows_of(mask_from_rows(Vec<int>{0, 40, 63})) == (Vec<int>{0, 40, 63}));
}

TEST(six_input_parity_expr_has_the_high_rows) {
    Vec<std::string> names = {"A", "B", "C", "D", "E", "F"};
    CHECK_EQ(parse_expr("A ^ B ^ C ^ D ^ E ^ F", names), 0x6996966996696996ull);
    CHECK_EQ(parse_expr("!A", names), 0x00000000FFFFFFFFull);
}

TEST(rows_round_trip) {
    CHECK_EQ(mask_from_rows(Vec<int>{1, 2, 4, 7}), 0x96u);
    CHECK(rows_of(0x96) == (Vec<int>{1, 2, 4, 7}));
    CHECK_EQ(popcount(0x96), 4);
    CHECK_EQ(popcount(0xFFFFFFFFu), 32);
}

TEST(load_full_adder) {
    Spec s = load_spec(circuit_path("full_adder"));
    CHECK(s.inputs == (Vec<std::string>{"A", "B", "Cin"}));
    CHECK_EQ(s.n(), 3);
    CHECK_EQ(s.on[s.output_index("S")], 0x96u);
    CHECK_EQ(s.on[s.output_index("Cout")], 0xE8u);
}

TEST(expr_matches_minterms) {
    CHECK_EQ(parse_expr("A ^ B ^ Cin", Vec<std::string>{"A", "B", "Cin"}), 0x96u);
    CHECK_EQ(parse_expr("!(A & B)", Vec<std::string>{"A", "B"}), 0x7u);
}

TEST(expr_precedence) {
    Vec<std::string> names = {"A", "B", "C"};
    CHECK_EQ(parse_expr("A | B & C", names), parse_expr("A | (B & C)", names));
    CHECK_EQ(parse_expr("A ^ B & C", names), parse_expr("A ^ (B & C)", names));
    CHECK_EQ(parse_expr("A | B ^ C", names), parse_expr("A | (B ^ C)", names));
    CHECK_EQ(parse_expr("!A & B", names), parse_expr("(!A) & B", names));
}

TEST(expr_constants) {
    CHECK_EQ(parse_expr("0", Vec<std::string>{"A"}), 0u);
    CHECK_EQ(parse_expr("1", Vec<std::string>{"A"}), 0x3u);
}

TEST(bad_expr_raises) {
    Vec<std::string> names = {"A", "B"};
    CHECK_THROWS(parse_expr("A & ", names), "ends too early");
    CHECK_THROWS(parse_expr("A & Q", names), "unknown name");
    CHECK_THROWS(parse_expr("(A", names), "");
    CHECK_THROWS(parse_expr("A $ B", names), "unexpected character");
}

TEST(all_ten_circuits_load) {
    for (const std::string& name : ten_circuits()) {
        Spec s = load_spec(circuit_path(name));
        CHECK(s.n() >= 1 && s.n() <= 6);
        CHECK(s.outputs.size() >= 1 && s.outputs.size() <= 8);
        CHECK(s.name == name);
    }
}

TEST(dont_cares_are_read) {
    Spec s = load_spec(circuit_path("kmap_1"));
    int f = s.output_index("F");
    CHECK_EQ(s.dc[f], 0x25u);
    CHECK_EQ(s.on[f] & s.dc[f], 0u);
}

TEST(bad_line_names_the_line) {
    CHECK_THROWS(parse_spec_text("name x\ninputs A B\noutputs Y\nminterms Y 1 9\n"), "line 4");
}

TEST(six_inputs_parse_and_seven_are_refused) {
    Spec s = parse_spec_text("name p\ninputs A B C D E F\noutputs P\nminterms P 0 63\n");
    CHECK_EQ(s.n(), 6);
    CHECK_EQ(s.on[0], 0x8000000000000001ull);
    CHECK_THROWS(parse_spec_text("name p\ninputs A B C D E F G\noutputs P\nminterms P 1\n"),
                 "a circuit needs 1 to 6 inputs");
    CHECK_THROWS(parse_spec_text("name p\ninputs A B C D E F\noutputs P\nminterms P 64\n"), "too big");
}

TEST(eight_outputs_parse_and_nine_are_refused) {
    std::string eight = "name w\ninputs A B\noutputs Q R S T U V W X\n";
    for (const char* out : {"Q", "R", "S", "T", "U", "V", "W", "X"}) {
        eight += std::string("expr ") + out + " = A & B\n";
    }
    Spec s = parse_spec_text(eight);
    CHECK_EQ(s.outputs.size(), 8);
    CHECK_EQ(s.on[7], 0x8u);
    CHECK_THROWS(parse_spec_text("name w\ninputs A B\noutputs Q R S T U V W X Y\n"),
                 "a circuit needs 1 to 8 outputs");
}

TEST(output_without_definition_is_an_error) {
    CHECK_THROWS(parse_spec_text("name x\ninputs A B\noutputs Y Z\nminterms Y 1\n"), "Z");
}

TEST(crlf_file_loads) {
    const char* path = "crlf_test_circuit.txt";
    {
        std::ofstream out(path, std::ios::binary);
        out << "name fa\r\ninputs A B Cin\r\noutputs S Cout\r\nminterms S 1 2 4 7\r\n";
        out << "expr Cout = A&B | Cin&(A^B)\r\n";
    }
    Spec s = load_spec(path);
    std::remove(path);
    CHECK_EQ(s.on[0], 0x96u);
    CHECK_EQ(s.on[1], 0xE8u);
    CHECK(s.exprs[1] == "A&B | Cin&(A^B)");
}

TEST(catalog_pinouts) {
    Catalog c = load_catalog(CHIPS);
    CHECK(c.chips.get("7402").slots[0] == (Slot{Vec<int>{2, 3}, 1}));
    CHECK_EQ(c.chips.get("7404").slots.size(), 6);
    CHECK(c.by_kind(XOR).part == "7486");
}

TEST(all_six_chips_present) {
    Catalog c = load_catalog(CHIPS);
    CHECK(c.chips.keys() == (Vec<std::string>{"7400", "7402", "7404", "7408", "7432", "7486"}));
    for (const ChipType& chip : c.chips.values()) {
        CHECK(chip.price > 0 && chip.p_fail >= 0 && chip.p_fail < 1);
    }
}

TEST(wire_params) {
    Catalog c = load_catalog(CHIPS);
    CHECK(c.wire.price_per_wire >= 0 && c.wire.repair_cost > 0);
}

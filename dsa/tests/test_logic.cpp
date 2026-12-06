#include "src/catalog.h"
#include "src/minimize.h"
#include "src/netlist.h"
#include "src/spec_io.h"
#include "src/truth.h"
#include "tests/check.h"
#include "tests/common.h"

static const Catalog CAT = load_catalog(CHIPS);

// A gate list with count copies of one gate
static Vec<Gate> repeat(Gate g, int count) {
    Vec<Gate> out;
    for (int i = 0; i < count; i++) {
        out.push(g);
    }
    return out;
}

// Join two gate lists
static Vec<Gate> join(Vec<Gate> a, const Vec<Gate>& b) {
    for (const Gate& g : b) {
        a.push(g);
    }
    return a;
}

TEST(structural_hashing_shares_gates) {
    Builder b(2);
    int x = b.gate(AND, 0, 1);
    int y = b.gate(AND, 1, 0);
    CHECK_EQ(x, y);
    CHECK_EQ(b.circuit(Vec<int>{x}).gates.size(), 1);
}

TEST(simulate_half_adder) {
    Builder b(2);
    int s = b.gate(XOR, 0, 1);
    int c = b.gate(AND, 0, 1);
    CHECK(simulate(b.circuit(Vec<int>{s, c}), 2) == (Vec<uint64_t>{0x6, 0x8}));
}

TEST(simulate_constants) {
    Circuit c;
    c.n_inputs = 2;
    c.outputs = {CONST0, CONST1};
    CHECK(simulate(c, 2) == (Vec<uint64_t>{0, 0xF}));
}

TEST(matches_ignores_dont_cares) {
    Spec spec;
    spec.name = "t";
    spec.inputs = {"A", "B"};
    spec.outputs = {"Y"};
    spec.on = {0x8};
    spec.dc = {0x6};
    spec.exprs = {""};
    Builder b(2);
    int y_or = b.gate(OR, 0, 1);
    int y_nor = b.gate(NOR, 0, 1);
    CHECK(matches(b.circuit(Vec<int>{y_or}), spec));
    CHECK(!matches(b.circuit(Vec<int>{y_nor}), spec));
}

TEST(chip_bill_morph_fills_spare_nand) {
    Vec<Gate> gates = join(repeat(Gate{NAND, 0, 1}, 3), Vec<Gate>{Gate{NOT, 0, NO_INPUT}});
    HashMap<std::string, int> morph = chip_bill(gates, CAT, true);
    HashMap<std::string, int> plain = chip_bill(gates, CAT, false);
    CHECK_EQ(morph.size(), 1);
    CHECK_EQ(morph.get("7400"), 1);
    CHECK_EQ(plain.size(), 2);
    CHECK_EQ(plain.get("7404"), 1);
}

TEST(chip_bill_rounds_up) {
    Vec<Gate> gates = join(repeat(Gate{XOR, 0, 1}, 5), repeat(Gate{NOT, 0, NO_INPUT}, 7));
    HashMap<std::string, int> plain = chip_bill(gates, CAT, false);
    HashMap<std::string, int> morph = chip_bill(gates, CAT, true);
    CHECK_EQ(plain.get("7486"), 2);
    CHECK_EQ(plain.get("7404"), 2);
    CHECK_EQ(morph.get("7486"), 2);
    CHECK_EQ(morph.get("7404"), 1);
}

TEST(chip_cost_sums_prices) {
    Vec<Gate> gates = {Gate{AND, 0, 1}, Gate{OR, 0, 1}};
    CHECK_EQ(chip_cost(gates, CAT), CAT.chips.get("7408").price + CAT.chips.get("7432").price);
}

TEST(prune_drops_dead_gates) {
    Circuit c;
    c.n_inputs = 2;
    c.gates = {Gate{AND, 0, 1}, Gate{OR, 0, 1}, Gate{NOT, 3, NO_INPUT}};
    c.outputs = {4};
    Circuit p = prune(c);
    CHECK(p.gates == (Vec<Gate>{Gate{OR, 0, 1}, Gate{NOT, 2, NO_INPUT}}));
    CHECK(p.outputs == (Vec<int>{3}));
    CHECK(simulate(p, 2) == simulate(c, 2));
}

TEST(majority_primes) {
    Vec<Implicant> expected = {Implicant{3, 4}, Implicant{5, 2}, Implicant{6, 1}};
    CHECK(prime_implicants(3, 0xE8, 0) == expected);
}

TEST(petrick_cyclic_needs_three_terms) {
    uint64_t on = mask_from_rows(Vec<int>{0, 1, 2, 5, 6, 7});
    CHECK_EQ(petrick(3, on, prime_implicants(3, on, 0)).size(), 3);
}

TEST(sop_canonical_and_formula_are_correct) {
    for (const std::string& name : ten_circuits()) {
        Spec s = load_spec(circuit_path(name));
        CHECK(matches(sop_circuit(s), s));
        CHECK(matches(canonical_circuit(s), s));
        CHECK(matches(formula_circuit(s), s));
    }
}

TEST(dont_cares_shrink_cover) {
    uint64_t on = mask_from_rows(Vec<int>{1, 3});
    uint64_t dc = mask_from_rows(Vec<int>{5, 7});
    CHECK(petrick(3, on, prime_implicants(3, on, dc)) == (Vec<Implicant>{Implicant{1, 6}}));
}

TEST(known_minimal_covers) {
    Spec s = load_spec(circuit_path("kmap_2"));
    Vec<Implicant> terms = sop_terms(s.n(), s.on[0], s.dc[0]);
    CHECK_EQ(terms.size(), 3);
    int literals = 0;
    for (const Implicant& t : terms) {
        literals += literal_count(t, s.n());
    }
    CHECK_EQ(literals, 9);
}

TEST(constant_and_wire_outputs) {
    Spec s;
    s.name = "t";
    s.inputs = {"A", "B"};
    s.outputs = {"Z", "O", "Y"};
    s.on = {0, 0xF, 0xC};
    s.dc = {0, 0, 0};
    s.exprs = {"", "", ""};
    Circuit c = sop_circuit(s);
    CHECK(c.outputs == (Vec<int>{CONST0, CONST1, 0}));
    CHECK(c.gates.empty());
}

TEST(sop_beats_canonical_on_gate_count) {
    for (const std::string& name : ten_circuits()) {
        Spec s = load_spec(circuit_path(name));
        CHECK(sop_circuit(s).gates.size() <= canonical_circuit(s).gates.size());
    }
}

TEST(formula_circuit_shares_parts) {
    Spec s = load_spec(circuit_path("comparator_2bit"));
    Circuit c = formula_circuit(s);
    CHECK(bill_chips(chip_bill(c.gates, CAT)) <= 5);
    CHECK(bill_chips(chip_bill(c.gates, CAT, false)) <= 6);
    int xors = 0;
    for (const Gate& g : c.gates) {
        xors += g.kind == XOR ? 1 : 0;
    }
    CHECK_EQ(xors, 2);
}

TEST(formula_folds_constants) {
    Spec s = parse_spec_text(
        "name k\ninputs A B\noutputs W X Y Z\nexpr W = A & 1\nexpr X = A ^ A\nexpr Y = B | 1\nexpr Z = A ^ 1\n");
    Circuit c = formula_circuit(s);
    CHECK_EQ(c.outputs[0], 0);
    CHECK_EQ(c.outputs[1], CONST0);
    CHECK_EQ(c.outputs[2], CONST1);
    CHECK_EQ(c.gates.size(), 1);
    CHECK(c.gates[0].kind == NOT);
    CHECK(matches(c, s));
}

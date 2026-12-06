#include "ds/hash_set.h"
#include "src/catalog.h"
#include "src/cgp.h"
#include "src/minimize.h"
#include "src/netlist.h"
#include "src/spec_io.h"
#include "src/synth.h"
#include "tests/check.h"
#include "tests/common.h"

static const Catalog CAT = load_catalog(CHIPS);

// Number of chips needed for a circuit
static int chips(const Circuit& c) {
    return bill_chips(chip_bill(c.gates, CAT));
}

// Gate search options with a strategy and a time limit
static SynthOptions with(const std::string& strategy, double time_limit) {
    SynthOptions o;
    o.strategy = strategy;
    o.time_limit = time_limit;
    return o;
}

TEST(half_adder_two_chips_proven) {
    SynthResult r = synthesize(load_spec(circuit_path("half_adder")), CAT);
    CHECK(r.proven);
    CHECK_EQ(chips(r.circuits[0]), 2);
}

TEST(parity_one_chip) {
    Spec s = load_spec(circuit_path("parity_even_4"));
    SynthResult r = synthesize(s, CAT, with("astar", 30));
    CHECK(!r.circuits.empty() && chips(r.circuits[0]) == 1 && matches(r.circuits[0], s));
}

TEST(mux_one_chip) {
    Spec s = load_spec(circuit_path("mux_2to1"));
    SynthResult r = synthesize(s, CAT, with("astar", 30));
    CHECK(!r.circuits.empty() && chips(r.circuits[0]) == 1 && matches(r.circuits[0], s));
}

TEST(results_are_correct_and_ucs_expands_more) {
    Spec s = load_spec(circuit_path("full_adder"));
    SynthResult a = synthesize(s, CAT, with("astar", 20));
    SynthResult u = synthesize(s, CAT, with("ucs", 5));
    CHECK(!a.circuits.empty());
    for (const Circuit& c : a.circuits) {
        CHECK(matches(c, s));
    }
    for (const Circuit& c : u.circuits) {
        CHECK(matches(c, s));
    }
    CHECK(u.stats.get("expanded") >= a.stats.get("expanded"));
}

TEST(full_adder_two_chips_proven) {
    SynthResult r = synthesize(load_spec(circuit_path("full_adder")), CAT, with("astar", 30));
    CHECK(r.proven);
    CHECK_EQ(chips(r.circuits[0]), 2);
}

TEST(greedy_finds_a_correct_circuit) {
    Spec s = load_spec(circuit_path("majority_3"));
    SynthResult r = synthesize(s, CAT, with("greedy", 10));
    CHECK(!r.circuits.empty() && matches(r.circuits[0], s));
}

TEST(upper_bound_prunes_everything_when_too_low) {
    Spec s = load_spec(circuit_path("half_adder"));
    SynthOptions o;
    o.upper_bound = CAT.chips.get("7486").price;
    SynthResult r = synthesize(s, CAT, o);
    CHECK(r.circuits.empty() && r.proven);
}

TEST(returns_at_most_k_distinct) {
    Spec s = load_spec(circuit_path("half_subtractor"));
    SynthResult r = synthesize(s, CAT, with("astar", 10));
    CHECK(r.circuits.size() >= 1 && r.circuits.size() <= 3);
    HashSet<Vec<Gate>> keys;
    for (const Circuit& c : r.circuits) {
        keys.insert(c.gates);
    }
    CHECK_EQ(keys.size(), r.circuits.size());
}

// CGP options with a generation cap, a seed and a high time limit so results do not depend on the machine
static CgpOptions evolve(long long generations, int seed) {
    CgpOptions o;
    o.generations = generations;
    o.time_limit = 600;
    o.rng_seed = seed;
    return o;
}

TEST(cgp_never_worse_than_seed) {
    Spec s = load_spec(circuit_path("full_adder"));
    Circuit seed = sop_circuit(s);
    CgpResult r = cgp_optimize(s, CAT, seed, evolve(3000, 1));
    CHECK(matches(r.best, s));
    CHECK(chip_cost(r.best.gates, CAT) <= chip_cost(seed.gates, CAT));
    for (int i = 1; i < r.best_cost.size(); i++) {
        CHECK(r.best_cost[i] <= r.best_cost[i - 1]);
    }
}

TEST(same_seed_same_result) {
    Spec s = load_spec(circuit_path("majority_3"));
    CgpResult a = cgp_optimize(s, CAT, sop_circuit(s), evolve(2000, 3));
    CgpResult b = cgp_optimize(s, CAT, sop_circuit(s), evolve(2000, 3));
    CHECK(a.best.gates == b.best.gates && a.best.outputs == b.best.outputs);
}

TEST(cgp_keeps_constant_outputs) {
    Spec s = parse_spec_text("name c\ninputs A B\noutputs Z Y\nminterms Z\nexpr Y = A ^ B\n");
    CgpResult r = cgp_optimize(s, CAT, sop_circuit(s), evolve(500, 0));
    CHECK(matches(r.best, s));
}

// In the C version all five seeds reach two chips within 20 seconds, Python reached it on three of five
TEST(cgp_finds_xor_full_adder) {
    Spec s = load_spec(circuit_path("full_adder"));
    bool found = false;
    for (int seed = 0; seed < 5 && !found; seed++) {
        CgpOptions o;
        o.time_limit = 30;
        o.rng_seed = seed;
        CgpResult r = cgp_optimize(s, CAT, sop_circuit(s), o);
        CHECK(matches(r.best, s));
        found = chips(r.best) <= 2;
    }
    CHECK(found);
}

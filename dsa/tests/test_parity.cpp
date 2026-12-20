#include "src/catalog.h"
#include "src/cgp.h"
#include "src/cost.h"
#include "src/improve.h"
#include "src/minimize.h"
#include "src/netlist.h"
#include "src/place.h"
#include "src/spec_io.h"
#include "src/synth.h"
#include "src/text.h"
#include "src/wire.h"
#include "tests/check.h"
#include "tests/common.h"

static const Catalog CAT = load_catalog(CHIPS);

// Fixed amounts of work for the random searches, the same as in the Python export script
static const int IMPROVE_STEPS = 40;
static const int CGP_GENERATIONS = 2000;
static const int RANDOM_SEED = 1;

// One line of the expected results written by the Python export script
struct Expected {
    std::string circuit;
    std::string method;
    int chips = 0;
    int gates = 0;
    std::string chip_cost;
    // Cost with wires and the number of crossings, dashes when there is no board
    std::string total;
    std::string crossings;
    bool proven = false;
};

// Read every line of the expected results
static Vec<Expected> load_expected() {
    Vec<Expected> rows;
    for (const std::string& raw : read_lines("tests/expected.txt")) {
        std::string line = drop_comment(raw);
        if (line.empty()) {
            continue;
        }
        Vec<std::string> w = split_words(line);
        rows.push(Expected{w[0], w[1], parse_int(w[2]), parse_int(w[3]), w[4], w[5], w[6], w[7] == "true"});
    }
    return rows;
}

// True for the three ways to make a circuit without any search
static bool is_fixed(const std::string& method) {
    return method == "canonical" || method == "sop" || method == "formula";
}

// The circuit one method makes without any search
static Circuit fixed_circuit(const std::string& method, const Spec& s) {
    if (method == "canonical") {
        return canonical_circuit(s);
    }
    if (method == "sop") {
        return sop_circuit(s);
    }
    return formula_circuit(s);
}

TEST(expected_file_covers_every_circuit) {
    // Three methods without search for each circuit, plus A star wherever Python found a circuit in time
    int fixed_rows = 0;
    int astar_rows = 0;
    int random_rows = 0;
    for (const Expected& e : load_expected()) {
        if (is_fixed(e.method)) {
            fixed_rows++;
        } else if (e.method == "astar") {
            astar_rows++;
        } else {
            random_rows++;
        }
    }
    CHECK_EQ(fixed_rows, 30);
    CHECK(astar_rows >= 8);
    CHECK(random_rows >= 30);
}

TEST(routed_boards_match_python) {
    for (const Expected& e : load_expected()) {
        if (!is_fixed(e.method)) {
            continue;
        }
        Spec s = load_spec(circuit_path(e.circuit));
        Circuit c = prune(fixed_circuit(e.method, s));
        CHECK_EQ(bill_chips(chip_bill(c.gates, CAT)), e.chips);
        CHECK_EQ(c.gates.size(), e.gates);
        CHECK_EQ(fixed(chip_cost(c.gates, CAT), 2), e.chip_cost);
        std::string total = "-";
        std::string crossings = "-";
        try {
            Placement p = place(c, s, CAT);
            Wiring w = wire(c, s, p, CAT);
            total = fixed(cost(p, w, CAT).total(), 2);
            crossings = std::to_string(w.crossings);
        } catch (const BoardFullError&) {
            total = "-";
        }
        CHECK_EQ(total, e.total);
        CHECK_EQ(crossings, e.crossings);
    }
}

TEST(random_searches_match_python) {
    // Both versions draw the same random numbers, so the same amount of work gives the same answer
    for (const Expected& e : load_expected()) {
        if (is_fixed(e.method) || e.method == "astar") {
            continue;
        }
        Spec s = load_spec(circuit_path(e.circuit));
        Circuit c = prune(sop_circuit(s));
        if (e.method == "cgp") {
            CgpOptions o;
            o.generations = CGP_GENERATIONS;
            o.time_limit = 600;
            o.rng_seed = RANDOM_SEED;
            c = prune(cgp_optimize(s, CAT, c, o).best);
        } else {
            Placement p = place(c, s, CAT);
            Placement better = improve(c, s, p, CAT, e.method, IMPROVE_STEPS, RANDOM_SEED).best;
            CHECK_EQ(fixed(objective(c, s, better, CAT, "price"), 2), e.total);
        }
        CHECK_EQ(bill_chips(chip_bill(c.gates, CAT)), e.chips);
        CHECK_EQ(c.gates.size(), e.gates);
        CHECK_EQ(fixed(chip_cost(c.gates, CAT), 2), e.chip_cost);
    }
}

TEST(astar_matches_python_where_python_proved_it) {
    for (const Expected& e : load_expected()) {
        if (e.method != "astar") {
            continue;
        }
        Spec s = load_spec(circuit_path(e.circuit));
        SynthOptions o;
        o.time_limit = 20;
        SynthResult r = synthesize(s, CAT, o);
        CHECK(!r.circuits.empty());
        if (r.circuits.empty()) {
            continue;
        }
        double ours = chip_cost(r.circuits[0].gates, CAT);
        double theirs = parse_double(e.chip_cost);
        if (e.proven) {
            // Both proved the lowest chip cost, so the costs must be equal
            CHECK(r.proven);
            CHECK_EQ(fixed(ours, 2), e.chip_cost);
        } else {
            // Python ran out of time, the faster C version must do at least as well
            CHECK(ours <= theirs + 1e-9);
        }
        std::cout << "  " << e.circuit << " astar " << fixed(ours, 2) << (r.proven ? " proven" : "") << ", Python "
                  << e.chip_cost << (e.proven ? " proven" : "") << "\n";
    }
}

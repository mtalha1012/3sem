#include "src/build.h"
#include "src/catalog.h"
#include "src/minimize.h"
#include "src/netlist.h"
#include "src/place.h"
#include "src/spec_io.h"
#include "src/synth.h"
#include "src/text.h"
#include "tests/check.h"
#include "tests/common.h"

static const Catalog CAT = load_catalog(CHIPS);

// One line of the expected results written by the Python export script
struct Expected {
    std::string circuit;
    std::string method;
    int chips = 0;
    std::string chip_cost;
    std::string total;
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
        rows.push(Expected{w[0], w[1], parse_int(w[2]), w[3], w[4], w[5] == "true"});
    }
    return rows;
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
    for (const Expected& e : load_expected()) {
        fixed_rows += e.method != "astar" ? 1 : 0;
        astar_rows += e.method == "astar" ? 1 : 0;
    }
    CHECK_EQ(fixed_rows, 30);
    CHECK(astar_rows >= 8);
}

TEST(methods_without_search_match_python) {
    int soft_mismatches = 0;
    for (const Expected& e : load_expected()) {
        if (e.method == "astar") {
            continue;
        }
        Spec s = load_spec(circuit_path(e.circuit));
        Circuit c = prune(fixed_circuit(e.method, s));
        // Hard checks, the chips must be exactly the same
        CHECK_EQ(bill_chips(chip_bill(c.gates, CAT)), e.chips);
        CHECK_EQ(fixed(chip_cost(c.gates, CAT), 2), e.chip_cost);
        // Soft check, routing ties may differ, so a different full cost is only printed
        std::string total = "-";
        try {
            total = fixed(build_circuit(c, s, CAT).cost.total(), 2);
        } catch (const BoardFullError&) {
            total = "-";
        }
        if (total != e.total) {
            soft_mismatches++;
            std::cout << "  note " << e.circuit << " " << e.method << " full cost " << total << " in C++ and "
                      << e.total << " in Python\n";
        }
        CHECK((total == "-") == (e.total == "-"));
    }
    std::cout << "  " << soft_mismatches << " full cost differences\n";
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

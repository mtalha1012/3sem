#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "src/build.h"
#include "src/catalog.h"
#include "src/cost.h"
#include "src/guide.h"
#include "src/improve.h"
#include "src/minimize.h"
#include "src/optimize.h"
#include "src/parallel.h"
#include "src/place.h"
#include "src/spec_io.h"
#include "src/svg.h"
#include "src/text.h"
#include "src/verify.h"
#include "src/wire.h"
#include "tests/check.h"
#include "tests/common.h"

static const Catalog CAT = load_catalog(CHIPS);

// Whole text of a file
static std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// How many times a piece of text appears
static int count_of(const std::string& text, const std::string& piece) {
    int count = 0;
    for (size_t at = text.find(piece); at != std::string::npos; at = text.find(piece, at + 1)) {
        count++;
    }
    return count;
}

// A spec, its SOP circuit and its placement
struct Setup {
    Spec s;
    Circuit c;
    Placement p;
};

static Setup setup(const std::string& name) {
    Setup out;
    out.s = load_spec(circuit_path(name));
    out.c = sop_circuit(out.s);
    out.p = place(out.c, out.s, CAT);
    return out;
}

TEST(price_mode_has_no_risk) {
    Setup t = setup("full_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT);
    CostBreakdown b = cost(t.p, w, CAT, "price");
    CHECK_EQ(b.risk, 0.0);
    CHECK_EQ(b.chips, 6 * CAT.chips.get("7408").price);
    double expected = CAT.wire.price_per_wire * w.wires.size() + CAT.wire.price_per_hole * total_length(w);
    CHECK(b.wires - expected < 1e-9 && expected - b.wires < 1e-9);
}

TEST(expected_mode_adds_risk) {
    Setup t = setup("full_adder");
    Wiring w = wire(t.c, t.s, t.p, CAT);
    CostBreakdown price = cost(t.p, w, CAT, "price");
    CostBreakdown expected = cost(t.p, w, CAT, "expected");
    CHECK(expected.total() > price.total());
    double risk = 6 * 0.02 * CAT.wire.repair_cost + w.wires.size() * CAT.wire.p_fail * CAT.wire.repair_cost;
    CHECK(expected.risk - risk < 1e-9 && risk - expected.risk < 1e-9);
}

TEST(tidy_search_never_makes_a_board_worse) {
    Spec s = load_spec(circuit_path("full_adder"));
    Circuit c = formula_circuit(s);
    RoutedBoard start;
    start.placement = place(c, s, CAT);
    start.wiring = wire(c, s, start.placement, CAT);
    TidyOptions o;
    o.seconds = 600;
    o.tries = 40;
    RoutedBoard better = swap_search(c, s, start, CAT, o);
    CHECK(!(route_key(start, CAT, "price") < route_key(better, CAT, "price")));
    CHECK(verify(s, better.placement, better.wiring, CAT).ok);
    // A fixed number of tries gives the same board every time
    RoutedBoard again = swap_search(c, s, start, CAT, o);
    CHECK(again.placement.slot_of == better.placement.slot_of && again.placement.io_strip == better.placement.io_strip);
    CHECK_EQ(total_length(again.wiring), total_length(better.wiring));
}

TEST(swapped_pins_still_verify) {
    Spec s = load_spec(circuit_path("full_adder"));
    Circuit c = formula_circuit(s);
    Placement p = place(c, s, CAT);
    Wiring w = wire(c, s, p, CAT);
    for (const SwapMove& m : swap_moves(c, s, p, CAT, true, true)) {
        if (m.kind == PIN_SWAP) {
            Placement q = apply_move(c, s, p, CAT, m, true);
            CHECK(q.swapped.contains(m.gate));
            CHECK(verify(s, q, wire(c, s, q, CAT, false), CAT).ok);
            // The same swap again puts the pins back
            CHECK(apply_move(c, s, q, CAT, m, true).swapped.empty());
        }
    }
}

TEST(jobs_give_the_same_answers_on_many_threads) {
    auto square = [](int k) { return k * k; };
    Vec<int> one_by_one = run_jobs<int>(50, square);
    use_threads = true;
    Vec<int> together = run_jobs<int>(50, square);
    CHECK_THROWS(run_jobs<int>(8, [](int k) { return k == 5 ? throw std::runtime_error("job failed") : k; }), "failed");
    use_threads = false;
    CHECK(one_by_one == together);
}

TEST(constant_output) {
    Spec s = parse_spec_text("name const\ninputs A B\noutputs Z Y\nminterms Z\nexpr Y = A & B\n");
    Circuit c = sop_circuit(s);
    CHECK_EQ(c.outputs[0], CONST0);
    bool modes[2] = {true, false};
    for (bool strip_aware : modes) {
        BuildOptions o;
        o.strip_aware = strip_aware;
        Build b = build_circuit(c, s, CAT, o);
        CHECK(b.verified);
        CHECK(nets(b.circuit, s, b.placement, CAT).get("GND").contains(b.placement.io_strip.get("Z")));
    }
}

TEST(output_is_input) {
    Spec s = make_spec("wire", {"A", "B"}, {"Y"}, {0xC}, {0});
    Circuit c = make_circuit(2, {}, {0});
    Build b = build_circuit(c, s, CAT);
    CHECK(b.verified && b.placement.chips.empty() && b.wiring.wires.empty());
    BuildOptions plain_options;
    plain_options.strip_aware = false;
    Build plain = build_circuit(c, s, CAT, plain_options);
    CHECK(plain.verified && plain.wiring.wires.size() == 1);
}

TEST(svg_is_well_formed) {
    Spec s = load_spec(circuit_path("full_adder"));
    Build b = build_circuit(sop_circuit(s), s, CAT);
    write_svg(b, "test_board.svg");
    std::string text = read_text("test_board.svg");
    std::remove("test_board.svg");
    CHECK(text.find("<svg xmlns=\"http://www.w3.org/2000/svg\"") == 0);
    CHECK(text.find("</svg>") != std::string::npos);
    CHECK_EQ(count_of(text, "<rect"), b.placement.chips.size());
    CHECK_EQ(count_of(text, "<polyline"), b.wiring.wires.size());
    CHECK_EQ(count_of(text, "<"), count_of(text, ">"));
}

TEST(guide_lists_every_wire) {
    Spec s = load_spec(circuit_path("majority_3"));
    Build b = build_circuit(sop_circuit(s), s, CAT);
    write_guide(b, "test_guide.txt");
    std::string text = read_text("test_guide.txt");
    std::remove("test_guide.txt");
    CHECK_EQ(count_of(text, "wire ("), b.wiring.wires.size());
    CHECK_EQ(count_of(text, "Chip "), b.placement.chips.size());
    CHECK(text.find("Switch A") != std::string::npos && text.find("LED M") != std::string::npos);
}

TEST(stats_has_the_keys) {
    Spec s = load_spec(circuit_path("half_adder"));
    Build b = build_circuit(sop_circuit(s), s, CAT);
    write_stats(b, "test_stats.txt");
    std::string text = read_text("test_stats.txt");
    std::remove("test_stats.txt");
    const char* keys[8] = {"\nverified=", "\nproven_cheapest=", "\ncost_total=",     "\nchips=",
                           "\nwires=",    "\nnote=",            "\nwire_crossings=", "\nunrouted="};
    for (const char* key : keys) {
        CHECK(text.find(key) != std::string::npos);
    }
}

TEST(every_small_circuit_builds_and_verifies) {
    for (const std::string& name : ten_circuits()) {
        if (name == "comparator_2bit" || name == "parity_even_4" || name == "gray_to_binary") {
            continue;
        }
        Spec s = load_spec(circuit_path(name));
        CHECK(build_circuit(sop_circuit(s), s, CAT).verified);
    }
}

TEST(improve_never_worse_than_start) {
    Setup t = setup("decoder_2to4");
    double start = objective(t.c, t.s, t.p, CAT, "price");
    const char* methods[3] = {"hc", "sa", "tabu"};
    for (const char* method : methods) {
        ImproveResult r = improve(t.c, t.s, t.p, CAT, method, 150, 0);
        CHECK(objective(t.c, t.s, r.best, CAT, "price") <= start + 1e-9);
        CHECK_EQ(r.history[0], start);
    }
}

TEST(improve_result_still_verifies) {
    const char* names[2] = {"full_adder", "dice"};
    const char* methods[3] = {"hc", "sa", "tabu"};
    for (const char* name : names) {
        Setup t = setup(name);
        for (const char* method : methods) {
            ImproveResult r = improve(t.c, t.s, t.p, CAT, method, 100, 1);
            CHECK(verify(t.s, r.best, wire(t.c, t.s, r.best, CAT), CAT).ok);
        }
    }
}

TEST(improve_deterministic_with_seed) {
    Setup t = setup("majority_3");
    const char* methods[3] = {"hc", "sa", "tabu"};
    for (const char* method : methods) {
        ImproveResult a = improve(t.c, t.s, t.p, CAT, method, 80, 7);
        ImproveResult b = improve(t.c, t.s, t.p, CAT, method, 80, 7);
        CHECK(a.history == b.history);
        CHECK(a.best.slot_of == b.best.slot_of && a.best.io_strip == b.best.io_strip);
    }
}

TEST(improvement_finds_something_on_a_big_board) {
    Setup t = setup("full_adder");
    double start = objective(t.c, t.s, t.p, CAT, "price");
    ImproveResult r = improve(t.c, t.s, t.p, CAT, "tabu", 100, 0);
    CHECK(objective(t.c, t.s, r.best, CAT, "price") < start);
}

// The SOP build total, or a huge number when it does not fit on one board
static double sop_total(const Spec& s) {
    try {
        return build_circuit(sop_circuit(s), s, CAT).cost.total();
    } catch (const BoardFullError&) {
        return 1e18;
    }
}

TEST(best_verifies_and_never_worse_than_sop) {
    for (const std::string& name : ten_circuits()) {
        Spec s = load_spec(circuit_path(name));
        SolveOptions o;
        o.time_limit = 8;
        Build b = solve(s, CAT, o);
        CHECK(b.verified);
        CHECK(b.cost.total() <= sop_total(s) + 1e-9);
    }
}

TEST(branch_and_bound_skips) {
    SolveOptions o;
    o.time_limit = 8;
    Build b = solve(load_spec(circuit_path("full_adder")), CAT, o);
    CHECK(b.stats.get("skipped").value >= 1);
    CHECK(b.placement.chips.size() == 2 && b.proven_cheapest);
}

TEST(expected_mode_is_never_proven) {
    SolveOptions o;
    o.time_limit = 4;
    o.mode = "expected";
    Build b = solve(load_spec(circuit_path("half_adder")), CAT, o);
    CHECK(b.verified && !b.proven_cheapest && b.cost.risk > 0);
}

TEST(comparator_fits_without_morphing) {
    SolveOptions o;
    o.time_limit = 4;
    o.morph = false;
    Build b = solve(load_spec(circuit_path("comparator_2bit")), CAT, o);
    CHECK(b.verified && b.placement.chips.size() <= 6);
}

#ifdef BBOPT_EXE
// Run the built command and return its exit code
static int run_cli(const std::string& args) {
    std::string command = std::string("\"") + BBOPT_EXE + "\" " + args + " > cli_out.txt 2> cli_err.txt";
#ifdef _WIN32
    command = "\"" + command + "\"";
#endif
    int code = std::system(command.c_str());
#ifndef _WIN32
    if (code != -1) {
        code = WEXITSTATUS(code);
    }
#endif
    return code;
}

TEST(cli_half_adder) {
    CHECK_EQ(run_cli("solve data/circuits/half_adder.txt --out cli_test_out --gates sop"), 0);
    CHECK(read_text("cli_test_out/stats.txt").find("verified=true") != std::string::npos);
    CHECK(!read_text("cli_test_out/guide.txt").empty());
    CHECK(!read_text("cli_test_out/board.svg").empty());
}

TEST(cli_bad_file_gives_code_2) {
    {
        std::ofstream bad("cli_bad.txt", std::ios::binary);
        bad << "name bad\ninputs A\noutputs Y\nexpr Y = A &\n";
    }
    CHECK_EQ(run_cli("solve cli_bad.txt --out cli_test_out --gates sop"), 2);
    CHECK(read_text("cli_err.txt").find("line 4") != std::string::npos);
    std::remove("cli_bad.txt");
}

TEST(cli_board_full_gives_code_1) {
    CHECK_EQ(run_cli("solve data/circuits/parity_even_4.txt --out cli_test_out --gates sop"), 1);
    CHECK(read_text("cli_err.txt").find("chips") != std::string::npos);
}

TEST(cli_expected_mode_notes_assumptions) {
    CHECK_EQ(run_cli("solve data/circuits/full_adder.txt --out cli_test_out --gates sop --mode expected"), 0);
    std::string stats = read_text("cli_test_out/stats.txt");
    CHECK(stats.find("mode=expected") != std::string::npos && stats.find("assumptions") != std::string::npos);
    CHECK(read_text("cli_test_out/guide.txt").find("assumptions") != std::string::npos);
    std::remove("cli_out.txt");
    std::remove("cli_err.txt");
}
#endif

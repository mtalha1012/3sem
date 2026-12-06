#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#include "src/build.h"
#include "src/catalog.h"
#include "src/cgp.h"
#include "src/guide.h"
#include "src/minimize.h"
#include "src/optimize.h"
#include "src/place.h"
#include "src/spec_io.h"
#include "src/svg.h"
#include "src/synth.h"
#include "src/text.h"

// Everything the command line can set
struct Args {
    std::string circuit;
    std::string out = "out";
    std::string mode = "price";
    bool morph = true;
    bool strip_aware = true;
    std::string gates = "best";
    // Empty means tabu for best and none otherwise
    std::string improve;
    double time = 60.0;
    int seed = 0;
    std::string catalog = DEFAULT_CHIPS;
};

// Print how to use the command
static void usage() {
    std::cerr << "usage: bbopt solve CIRCUIT [--out DIR] [--mode price|expected] [--no-morph] [--no-strip-aware]\n"
                 "                    [--gates sop|canonical|formula|astar|ucs|greedy|cgp|best]\n"
                 "                    [--improve none|hc|sa|tabu] [--time SECONDS] [--seed N] [--catalog FILE]\n";
}

// True when the word is one of the allowed choices
static bool one_of(const std::string& word, const Vec<std::string>& choices) {
    return choices.contains(word);
}

// Read the command line, throws on anything it does not understand
static Args parse_args(int argc, char** argv) {
    if (argc < 3 || std::string(argv[1]) != "solve") {
        throw std::runtime_error("expected the solve command and a circuit file");
    }
    Args a;
    a.circuit = argv[2];
    for (int i = 3; i < argc; i++) {
        std::string flag = argv[i];
        // The value after a flag that needs one
        auto value = [&]() {
            if (i + 1 >= argc) {
                throw std::runtime_error(flag + " needs a value");
            }
            return std::string(argv[++i]);
        };
        if (flag == "--out") {
            a.out = value();
        } else if (flag == "--mode") {
            a.mode = value();
            if (!one_of(a.mode, {"price", "expected"})) {
                throw std::runtime_error("bad --mode " + a.mode);
            }
        } else if (flag == "--no-morph") {
            a.morph = false;
        } else if (flag == "--no-strip-aware") {
            a.strip_aware = false;
        } else if (flag == "--gates") {
            a.gates = value();
            if (!one_of(a.gates, {"sop", "canonical", "formula", "astar", "ucs", "greedy", "cgp", "best"})) {
                throw std::runtime_error("bad --gates " + a.gates);
            }
        } else if (flag == "--improve") {
            a.improve = value();
            if (!is_improve_method(a.improve)) {
                throw std::runtime_error("bad --improve " + a.improve);
            }
        } else if (flag == "--time") {
            a.time = parse_double(value());
        } else if (flag == "--seed") {
            a.seed = parse_int(value());
        } else if (flag == "--catalog") {
            a.catalog = value();
        } else {
            throw std::runtime_error("unknown option " + flag);
        }
    }
    return a;
}

// Pick the logic circuit for one gate method, and say if its chip cost is proven lowest
static Circuit choose_circuit(const Spec& spec, const Catalog& cat, const Args& a, bool& proven) {
    proven = false;
    if (a.gates == "sop") {
        return sop_circuit(spec);
    }
    if (a.gates == "canonical") {
        return canonical_circuit(spec);
    }
    if (a.gates == "formula") {
        return formula_circuit(spec);
    }
    if (a.gates == "cgp") {
        CgpOptions co;
        co.time_limit = a.time;
        co.rng_seed = a.seed;
        co.morph = a.morph;
        return cgp_optimize(spec, cat, sop_circuit(spec), co).best;
    }
    SynthOptions so;
    so.strategy = a.gates;
    so.time_limit = a.time;
    so.morph = a.morph;
    SynthResult r = synthesize(spec, cat, so);
    if (!r.circuits.empty()) {
        proven = r.proven && a.gates != "greedy";
        return r.circuits[0];
    }
    std::cerr << a.gates << " found no circuit in time, using the SOP circuit\n";
    return sop_circuit(spec);
}

// Solve one circuit with the chosen options
static Build run_solve(const Spec& spec, const Catalog& cat, const Args& a) {
    if (a.gates == "best") {
        SolveOptions so;
        so.time_limit = a.time;
        so.mode = a.mode;
        so.morph = a.morph;
        so.strip_aware = a.strip_aware;
        so.improve = a.improve.empty() ? "tabu" : a.improve;
        so.seed = a.seed;
        return solve(spec, cat, so);
    }
    bool proven = false;
    Circuit c = choose_circuit(spec, cat, a, proven);
    BuildOptions bo;
    bo.morph = a.morph;
    bo.strip_aware = a.strip_aware;
    bo.improve = a.improve.empty() ? "none" : a.improve;
    bo.mode = a.mode;
    bo.seed = a.seed;
    Build b = build_circuit(c, spec, cat, bo);
    b.proven_cheapest = proven && a.mode == "price";
    return b;
}

// Run the command and return the exit code
int main(int argc, char** argv) {
    Args a;
    Spec spec;
    Catalog cat;
    try {
        a = parse_args(argc, argv);
        spec = load_spec(a.circuit);
        cat = load_catalog(a.catalog);
    } catch (const std::exception& err) {
        std::cerr << "bad input: " << err.what() << "\n";
        usage();
        return 2;
    }
    Build b;
    try {
        b = run_solve(spec, cat, a);
    } catch (const BoardFullError& err) {
        std::cerr << "cannot build " << spec.name << ": " << err.what() << "\n";
        return 1;
    }
    std::filesystem::create_directories(a.out);
    write_guide(b, a.out + "/guide.txt");
    write_svg(b, a.out + "/board.svg");
    write_stats(b, a.out + "/stats.txt");
    std::string status = b.verified ? "verified" : "NOT verified";
    std::string proven = b.proven_cheapest ? ", chip cost proven lowest" : "";
    std::cout << spec.name << ": " << b.placement.chips.size() << " chips, " << b.wiring.wires.size() << " wires, "
              << fixed(b.cost.total(), 2) << " PKR, " << status << proven << "\n";
    std::cout << "wrote guide.txt, board.svg and stats.txt to " << a.out << "\n";
    for (const std::string& problem : b.problems) {
        std::cout << "problem: " << problem << "\n";
    }
    return b.verified ? 0 : 1;
}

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
#include "src/parallel.h"
#include "src/place.h"
#include "src/spec_io.h"
#include "src/studio.h"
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
                 "                    [--improve none|hc|sa|tabu] [--time SECONDS] [--seed N] [--catalog FILE]\n"
                 "       bbopt studio [--port N] [--no-browser] [--precompute] [--time SECONDS] [--ui DIR]\n";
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

// Everything the studio command can set
struct StudioArgs {
    int port = STUDIO_PORT;
    bool open_browser = true;
    bool precompute = false;
    // Search time per circuit for precompute
    double time = 60.0;
    StudioPaths paths;
};

// Read the studio options, throws on anything it does not understand
static StudioArgs parse_studio_args(int argc, char** argv) {
    StudioArgs s;
    for (int i = 2; i < argc; i++) {
        std::string flag = argv[i];
        // The value after a flag that needs one
        auto value = [&]() {
            if (i + 1 >= argc) {
                throw std::runtime_error(flag + " needs a value");
            }
            return std::string(argv[++i]);
        };
        if (flag == "--port") {
            s.port = parse_int(value());
            if (s.port < 0 || s.port > 65535) {
                throw std::runtime_error("bad --port " + std::to_string(s.port));
            }
        } else if (flag == "--no-browser") {
            s.open_browser = false;
        } else if (flag == "--precompute") {
            s.precompute = true;
        } else if (flag == "--time") {
            s.time = parse_double(value());
        } else if (flag == "--ui") {
            s.paths.ui = value();
        } else {
            throw std::runtime_error("unknown option " + flag);
        }
    }
    return s;
}

// Open a web address in the default browser, a failure only prints a hint
static void open_in_browser(const std::string& url) {
#ifdef _WIN32
    std::string command = "start \"\" \"" + url + "\"";
#else
    std::string command = "xdg-open \"" + url + "\" > /dev/null 2>&1 &";
#endif
    int code = std::system(command.c_str());
    if (code != 0) {
        std::cout << "Could not open a browser, open the address above yourself\n";
    }
}

// Start the GUI, or save the library builds it shows
static int run_studio(int argc, char** argv) {
    StudioArgs s;
    try {
        s = parse_studio_args(argc, argv);
    } catch (const std::exception& err) {
        std::cerr << "bad input: " << err.what() << "\n";
        usage();
        return 2;
    }
    // Builds use every core here, the search itself stays the same
    use_threads = true;
    try {
        if (s.precompute) {
            precompute(s.paths, s.time);
            return 0;
        }
        HttpServer server(s.port);
        std::string url = "http://127.0.0.1:" + std::to_string(server.port()) + "/";
        std::cout << "BreadWeaver is running at " << url << ", press Ctrl+C to stop" << std::endl;
        if (s.open_browser) {
            open_in_browser(url);
        }
        StudioPaths paths = s.paths;
        server.run([paths](const std::string& method, const std::string& target, const std::string& body) {
            return studio_handle(paths, method, target, body);
        });
    } catch (const std::exception& err) {
        std::cerr << "studio stopped: " << err.what() << "\n";
        return 1;
    }
    return 0;
}

// Run the command and return the exit code
int main(int argc, char** argv) {
    if (argc >= 2 && std::string(argv[1]) == "studio") {
        return run_studio(argc, argv);
    }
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

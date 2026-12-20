#include <iostream>

#include "bench/bench_common.h"
#include "src/catalog.h"
#include "src/netlist.h"
#include "src/spec_io.h"
#include "src/synth.h"

// The ten circuits from the AI proposal
static const char* TEN[10] = {"half_adder", "full_adder",    "half_subtractor", "comparator_2bit", "decoder_2to4",
                              "mux_2to1",   "majority_3",    "parity_even_4",   "dice",            "gray_to_binary"};

// Compare A star, uniform cost and greedy search on every circuit, time limit in seconds from the first argument
int main(int argc, char** argv) {
    double limit = argc > 1 ? parse_double(argv[1]) : 30.0;
    Catalog cat = load_catalog("data/chips.txt");
    Vec<std::string> csv = {"circuit,strategy,chips,chip_cost,proven,expanded,generated,max_frontier,seconds"};
    Vec<std::string> md = {"# Gate search, A star against uniform cost and greedy", "",
                           "Compiler: " + compiler_name() + ", time limit " + fixed(limit, 0) + " seconds per run.",
                           "",
                           "| Circuit | Method | Chips | Proven | Expanded | Generated | Largest frontier | Seconds |",
                           "|---|---|---|---|---|---|---|---|"};
    const char* strategies[3] = {"astar", "ucs", "greedy"};
    for (const char* name : TEN) {
        Spec s = load_spec(std::string("data/circuits/") + name + ".txt");
        for (const char* strategy : strategies) {
            SynthOptions o;
            o.strategy = strategy;
            o.time_limit = limit;
            SynthResult r = synthesize(s, cat, o);
            std::string chips = "-";
            std::string price = "-";
            if (!r.circuits.empty()) {
                chips = std::to_string(bill_chips(chip_bill(r.circuits[0].gates, cat)));
                price = fixed(chip_cost(r.circuits[0].gates, cat), 2);
            }
            bool proven = r.proven && std::string(strategy) != "greedy";
            std::string expanded = std::to_string(static_cast<long long>(r.stats.get("expanded")));
            std::string generated = std::to_string(static_cast<long long>(r.stats.get("generated")));
            std::string frontier = std::to_string(static_cast<long long>(r.stats.get("max_frontier")));
            std::string seconds = fixed(r.stats.get("seconds"), 3);
            csv.push(std::string(name) + "," + strategy + "," + chips + "," + price + "," + (proven ? "true" : "false") +
                     "," + expanded + "," + generated + "," + frontier + "," + seconds);
            md.push(std::string("| ") + name + " | " + strategy + " | " + chips + " | " + (proven ? "yes" : "no") +
                    " | " + expanded + " | " + generated + " | " + frontier + " | " + seconds + " |");
            std::cout << name << " " << strategy << " chips=" << chips << " proven=" << proven
                      << " expanded=" << expanded << " seconds=" << seconds << std::endl;
        }
    }
    std::string dir = results_dir();
    write_lines(dir + "bench_search.csv", csv);
    write_lines(dir + "bench_search.md", md);
    return 0;
}

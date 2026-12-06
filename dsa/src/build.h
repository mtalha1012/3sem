#pragma once

#include <string>

#include "ds/hash_map.h"
#include "ds/vec.h"
#include "src/cost.h"
#include "src/model.h"
#include "src/place.h"
#include "src/wire.h"

// One statistic, a value and whether it is printed as a real number or a whole number
struct StatValue {
    double value = 0;
    bool real = false;
};

// Statistics in the order they were added
using Stats = HashMap<std::string, StatValue>;

// Add a whole number or a real number statistic
void stat_int(Stats& stats, const std::string& key, double value);
void stat_real(Stats& stats, const std::string& key, double value);

// Options for building one logic circuit
struct BuildOptions {
    bool morph = true;
    bool strip_aware = true;
    bool route = true;
    // Wire improvement, none, hc, sa or tabu
    std::string improve = "none";
    // Cost mode, price or expected
    std::string mode = "price";
    int seed = 0;
    int iters = 300;
    // Seconds for the improvement, negative means no limit
    double time_limit = -1;
};

// True for the improvement method names
bool is_improve_method(const std::string& name);

// One finished build with everything we know about it
struct Build {
    Spec spec;
    Circuit circuit;
    Placement placement;
    Wiring wiring;
    CostBreakdown cost;
    bool verified = false;
    Vec<std::string> problems;
    bool proven_cheapest = false;
    Stats stats;
    // Cost after each improvement step, empty when there was no improvement
    Vec<double> history;
    std::string mode = "price";
};

// Place, wire, improve, verify and cost one logic circuit
Build build_circuit(const Circuit& c, const Spec& spec, const Catalog& cat, const BuildOptions& opt = BuildOptions());

// Short text for the chips on the board, like 1 x 7400, 1 x 7486
std::string placed_bill_text(const Placement& p);

// Write the statistics file, one key and value per line
void write_stats(const Build& b, const std::string& path);

// The statistics file as text
std::string stats_text(const Build& b);

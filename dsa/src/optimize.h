#pragma once

#include <string>

#include "ds/hash_map.h"
#include "ds/vec.h"
#include "src/build.h"
#include "src/model.h"

// Share of the time limit for each stage
const double SYNTH_SHARE = 0.4;
const double CGP_SHARE = 0.3;

// One unique candidate circuit and what the search did with it
struct TraceCandidate {
    // Methods that made this circuit, sop, formula, astar or cgp
    Vec<std::string> sources;
    int gates = 0;
    HashMap<std::string, int> bill;
    double chip_cost = 0;
    // Best, built, failed, skipped or too big
    std::string outcome;
};

// What the search did, filled in only when asked for
struct SearchTrace {
    Vec<TraceCandidate> candidates;
    // A star numbers, only when A star ran
    bool has_astar = false;
    HashMap<std::string, double> astar;
    bool astar_proven = false;
    // Best chip cost of genetic programming over time, only when it ran
    bool has_cgp = false;
    Vec<double> cgp_history;
    // Extra remark for the page, empty when there is none
    std::string note;
};

// Options for the whole build search
struct SolveOptions {
    double time_limit = 60.0;
    std::string mode = "price";
    bool morph = true;
    bool strip_aware = true;
    std::string improve = "tabu";
    int seed = 0;
    // Where to record every candidate, nothing is recorded when this is null
    SearchTrace* trace = nullptr;
};

// Find the cheapest verified build by comparing several candidate circuits
Build solve(const Spec& spec, const Catalog& cat, const SolveOptions& opt = SolveOptions());

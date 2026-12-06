#pragma once

#include <string>

#include "ds/hash_map.h"
#include "ds/vec.h"
#include "src/model.h"

// Most gates any chip holds, a 7404 holds six
const int MAX_SLOTS_PER_CHIP = 6;

// Most search nodes kept in memory, the search stops as if out of time when it is reached
const int MAX_SEARCH_NODES = 6000000;

// What the gate search returns
struct SynthResult {
    // Best first, at most k
    Vec<Circuit> circuits;
    // True if the search finished, so the first circuit has the lowest chip cost
    bool proven = false;
    // Expanded, generated, max frontier and seconds
    HashMap<std::string, double> stats;
};

// Options for the gate search, strategy is astar, ucs or greedy
struct SynthOptions {
    std::string strategy = "astar";
    int k = 3;
    int max_gates = 12;
    double time_limit = 20.0;
    // Skip any state whose estimate reaches this cost, negative means no bound
    double upper_bound = -1;
    bool morph = true;
    // Keep visited states in a plain list instead of a hash map, only for the benchmark
    bool linear_visited = false;
};

// Find cheap circuits with A star, uniform cost or greedy best first search
SynthResult synthesize(const Spec& spec, const Catalog& cat, const SynthOptions& opt = SynthOptions());

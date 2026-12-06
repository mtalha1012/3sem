#pragma once

#include <string>

#include "ds/hash_map.h"
#include "ds/vec.h"
#include "src/model.h"
#include "src/place.h"

// Random moves looked at in each step of hill climbing and tabu search
const int SAMPLE = 30;
// Steps a moved gate, chip, switch or LED stays tabu
const int TENURE = 15;
// Annealing starts at this share of the starting cost and cools by this factor each step
const double START_TEMP_SHARE = 0.10;
const double COOLING = 0.995;

// The best placement found and the cost after each step
struct ImproveResult {
    Placement best;
    Vec<double> history;
};

// Strips where a switch or LED may plug in, its default strip or a pin strip on its own signal
HashMap<std::string, Vec<Strip>> legal_io_strips(const Circuit& c, const Spec& spec, const Placement& p,
                                                 const Catalog& cat, bool strip_aware);

// After a move, put any switch or LED whose strip no longer carries its signal back on a legal strip
void repair_io(const Circuit& c, const Spec& spec, Placement& p, const Catalog& cat, bool strip_aware);

// Total cost of a placement wired with straight wires, a huge number if it cannot be wired
double objective(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, const std::string& mode);

// Improve the placement so the wires get cheaper, method is hc, sa or tabu
ImproveResult improve(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat,
                      const std::string& method, int iters = 2000, int seed = 0, const std::string& mode = "price",
                      bool morph = true, bool strip_aware = true, double time_limit = -1);

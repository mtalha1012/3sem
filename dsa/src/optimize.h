#pragma once

#include <string>

#include "src/build.h"
#include "src/model.h"

// Share of the time limit for each stage
const double SYNTH_SHARE = 0.4;
const double CGP_SHARE = 0.3;

// Options for the whole build search
struct SolveOptions {
    double time_limit = 60.0;
    std::string mode = "price";
    bool morph = true;
    bool strip_aware = true;
    std::string improve = "tabu";
    int seed = 0;
};

// Find the cheapest verified build by comparing several candidate circuits
Build solve(const Spec& spec, const Catalog& cat, const SolveOptions& opt = SolveOptions());

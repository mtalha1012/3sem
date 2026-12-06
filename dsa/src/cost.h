#pragma once

#include <string>

#include "src/model.h"
#include "src/place.h"
#include "src/wire.h"

// The cost of one build split into its parts
struct CostBreakdown {
    double chips = 0;
    // Price per wire times wire count, plus price per hole times total length
    double wires = 0;
    // Expected repair cost, always 0 in price mode
    double risk = 0;

    // Everything added up
    double total() const { return chips + wires + risk; }
};

// Work out the cost of a placed and wired build, mode is price or expected
// In expected mode we add failure chance times repair cost for every chip and wire
// The failure chances are our own assumptions, not measured
CostBreakdown cost(const Placement& p, const Wiring& w, const Catalog& cat, const std::string& mode = "price");

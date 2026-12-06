#pragma once

#include <string>

#include "src/build.h"

// Note printed wherever expected cost is used
const char* const ASSUMPTION_NOTE = "Failure probabilities and repair cost are our own assumptions, not measured values.";

// Describe what one chip slot does, like n5 is A XOR B
std::string slot_text(const Build& b, int gi);

// Write the step by step wiring guide
void write_guide(const Build& b, const std::string& path);

// The step by step wiring guide as text
std::string guide_text(const Build& b);

#pragma once

#include <string>

#include "ds/vec.h"

// Paths are relative to the dsa folder, where ctest runs every test
const char* const CHIPS = "data/chips.txt";

// The ten circuits from the AI proposal
inline Vec<std::string> ten_circuits() {
    return {"half_adder", "full_adder",   "half_subtractor", "comparator_2bit", "decoder_2to4",
            "mux_2to1",   "majority_3",   "parity_even_4",   "kmap_1",          "kmap_2"};
}

// Path of one circuit file by its name
inline std::string circuit_path(const std::string& name) {
    return "data/circuits/" + name + ".txt";
}

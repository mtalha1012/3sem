#pragma once

#include <string>

#include "ds/vec.h"
#include "src/model.h"

// Paths are relative to the dsa folder, where ctest runs every test
const char* const CHIPS = "data/chips.txt";

// The ten circuits from the AI proposal
inline Vec<std::string> ten_circuits() {
    return {"half_adder", "full_adder",   "half_subtractor", "comparator_2bit", "decoder_2to4",
            "mux_2to1",   "majority_3",   "parity_even_4",   "kmap_1",          "kmap_2"};
}

// A small spec written out in a test, every output given as minterms
inline Spec make_spec(const std::string& name, const Vec<std::string>& inputs, const Vec<std::string>& outputs,
                      const Vec<uint32_t>& on, const Vec<uint32_t>& dc) {
    Spec s;
    s.name = name;
    s.inputs = inputs;
    s.outputs = outputs;
    s.on = on;
    s.dc = dc;
    s.exprs.resize(outputs.size());
    return s;
}

// A circuit written out in a test
inline Circuit make_circuit(int n, const Vec<Gate>& gates, const Vec<int>& outputs) {
    Circuit c;
    c.n_inputs = n;
    c.gates = gates;
    c.outputs = outputs;
    return c;
}

// Path of one circuit file by its name
inline std::string circuit_path(const std::string& name) {
    return "data/circuits/" + name + ".txt";
}

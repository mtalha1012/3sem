#pragma once

#include <string>

#include "ds/vec.h"
#include "src/model.h"

// Paths are relative to the dsa folder, where ctest runs every test
const char* const CHIPS = "data/chips.txt";

// The ten circuits from the AI proposal
inline Vec<std::string> ten_circuits() {
    return {"half_adder", "full_adder",   "half_subtractor", "comparator_2bit", "decoder_2to4",
            "mux_2to1",   "majority_3",   "parity_even_4",   "dice",            "gray_to_binary"};
}

// True when the circuit of the formula as written is small enough for one board
inline bool formula_fits(const std::string& name) {
    return name != "dice" && name != "gray_to_binary";
}

// Two textbook K map problems, the first one has dont cares
inline const char* const KMAP_1 =
    "name kmap_1\ninputs W X Y Z\noutputs F\nminterms F 1 3 7 11 15\ndontcares F 0 2 5\n";
inline const char* const KMAP_2 =
    "name kmap_2\ninputs A B C D E\noutputs F\nminterms F 0 2 4 6 9 13 21 23 25 29 31\n";

// A small spec written out in a test, every output given as minterms
inline Spec make_spec(const std::string& name, const Vec<std::string>& inputs, const Vec<std::string>& outputs,
                      const Vec<uint64_t>& on, const Vec<uint64_t>& dc) {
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

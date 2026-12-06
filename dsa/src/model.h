#pragma once

#include <cstdint>
#include <string>

#include "ds/hash_map.h"
#include "ds/vec.h"

// Every gate kind, in the same fixed order as the Python version
enum Kind { AND = 0, OR = 1, NAND = 2, NOR = 3, XOR = 4, NOT = 5 };
const int KIND_COUNT = 6;

// Signal ids for outputs that are always 0 or always 1
const int CONST0 = -1;
const int CONST1 = -2;

// The second input of a NOT gate
const int NO_INPUT = -3;

// Name of a gate kind such as NAND
const char* kind_name(Kind kind);

// Kind for a name, false if the name is not a gate kind
bool kind_from_name(const std::string& name, Kind& kind);

// True when swapping the two inputs gives the same gate
bool is_symmetric(Kind kind);

// The Boolean function we must build
struct Spec {
    std::string name;
    Vec<std::string> inputs;
    Vec<std::string> outputs;
    // Rows where each output is 1, in output order
    Vec<uint64_t> on;
    // Rows where each output may be anything, 0 if none
    Vec<uint64_t> dc;
    // Expression text of each output, empty when given as minterms
    Vec<std::string> exprs;

    // Number of inputs
    int n() const { return inputs.size(); }
    // Position of an output name, or minus one
    int output_index(const std::string& out) const { return outputs.index_of(out); }
};

// One logic gate, a and b are signal ids and only a NOT has no second input
struct Gate {
    Kind kind = AND;
    int a = 0;
    int b = NO_INPUT;

    bool operator==(const Gate& o) const { return kind == o.kind && a == o.a && b == o.b; }
    bool operator!=(const Gate& o) const { return !(*this == o); }
    bool operator<(const Gate& o) const {
        if (kind != o.kind) {
            return kind < o.kind;
        }
        if (a != o.a) {
            return a < o.a;
        }
        return b < o.b;
    }
};

template <>
struct Hash<Gate> {
    uint64_t operator()(const Gate& g) const {
        uint64_t h = hash_mix(static_cast<uint64_t>(g.kind));
        h = hash_combine(h, hash_mix(static_cast<uint32_t>(g.a)));
        return hash_combine(h, hash_mix(static_cast<uint32_t>(g.b)));
    }
};

// A logic circuit before it is put on the board
// Signals 0 to n minus 1 are the inputs and gate i drives signal n plus i
// A gate only reads signals with lower ids
struct Circuit {
    int n_inputs = 0;
    Vec<Gate> gates;
    // Signal id of each output in spec order, or CONST0 or CONST1
    Vec<int> outputs;
};

// One gate inside a chip, given by its pin numbers
struct Slot {
    Vec<int> inputs;
    int output = 0;

    bool operator==(const Slot& o) const { return inputs == o.inputs && output == o.output; }
};

// One kind of 74 series chip
struct ChipType {
    std::string part;
    Kind kind = AND;
    Vec<Slot> slots;
    // Price in PKR
    double price = 0;
    // Chance that the chip is faulty, our own assumption
    double p_fail = 0;
};

// Prices and failure assumptions for jumper wires
struct WireParams {
    double price_per_wire = 0;
    // Extra price for each hole of length
    double price_per_hole = 0;
    double p_fail = 0;
    double repair_cost = 0;
};

// Every chip we can buy, plus wire prices
struct Catalog {
    // Chip types by part number, in file order
    HashMap<std::string, ChipType> chips;
    WireParams wire;

    // The chip that holds gates of this kind, the cheapest if there are several
    const ChipType& by_kind(Kind kind) const;
    // True when some chip holds gates of this kind
    bool has_kind(Kind kind) const;
};

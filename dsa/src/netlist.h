#pragma once

#include <cstdint>
#include <string>

#include "ds/hash_map.h"
#include "ds/vec.h"
#include "src/model.h"

// True for chip kinds that can act as a NOT gate on a spare slot
bool is_morph_kind(Kind kind);

// Work out the truth table of one gate from its input tables
uint32_t gate_value(Kind kind, uint32_t x, uint32_t y, uint32_t full);

// Truth table of every signal, inputs first then one per gate
Vec<uint32_t> signal_values(const Circuit& c, int n);

// Truth table of one output signal id
uint32_t signal_mask(const Vec<uint32_t>& values, int sid, int n);

// Truth table of every output, in output order
Vec<uint32_t> simulate(const Circuit& c, int n);

// True when the circuit gives the right output on every row that is not a dont care
bool matches(const Circuit& c, const Spec& spec);

// Builds a circuit and reuses a gate when the same gate is asked for twice
class Builder {
public:
    explicit Builder(int n) : n_(n) {}

    // Add a gate, or return the signal of the same gate made earlier
    int gate(Kind kind, int a, int b = NO_INPUT);

    // Finish with the given outputs
    Circuit circuit(const Vec<int>& outputs) const;

    const Vec<Gate>& gates() const { return gates_; }

private:
    int n_;
    Vec<Gate> gates_;
    HashMap<Gate, int> seen_;
};

// Remove gates that no output uses, and renumber the rest
Circuit prune(const Circuit& c);

// How many gates of each kind there are, indexed by Kind
Vec<int> count_kinds(const Vec<Gate>& gates);

// The cheapest set of chips that holds these gates, as part number to count
HashMap<std::string, int> chip_bill(const Vec<Gate>& gates, const Catalog& cat, bool morph = true);

// The same bill worked out from how many gates of each kind there are
HashMap<std::string, int> bill_from_counts(const Vec<int>& counts, const Catalog& cat, bool morph = true);

// Total number of chips in a bill
int bill_chips(const HashMap<std::string, int>& bill);

// Total price of a bill
double bill_price(const HashMap<std::string, int>& bill, const Catalog& cat);

// Total price of the chips needed for these gates
double chip_cost(const Vec<Gate>& gates, const Catalog& cat, bool morph = true);

#pragma once

#include <stdexcept>
#include <string>

#include "ds/hash_map.h"
#include "ds/hash_set.h"
#include "ds/vec.h"
#include "src/board.h"
#include "src/model.h"

// Net ids on chip pins, a signal id or one of the two rails
const int NET_GND = CONST0;
const int NET_VCC = CONST1;

// One chip on the board
struct PlacedChip {
    std::string part;
    // Column of pin 1
    int col = 0;
};

// A gate position, the chip index and the slot index inside that chip
struct SlotRef {
    int chip = 0;
    int slot = 0;

    bool operator==(const SlotRef& o) const { return chip == o.chip && slot == o.slot; }
    bool operator<(const SlotRef& o) const { return chip != o.chip ? chip < o.chip : slot < o.slot; }
};

// Where everything sits on the board
struct Placement {
    Vec<PlacedChip> chips;
    // Gate index to its slot, in the order the search assigned them like the Python dict
    HashMap<int, SlotRef> slot_of;
    // NOT gates that sit on a NAND, NOR or XOR slot
    HashSet<int> morphed;
    // Every input and output name to the strip its switch or LED plugs into
    HashMap<std::string, Strip> io_strip;
    // Gates whose two input pins are swapped, every two input gate gives the same answer either way
    HashSet<int> swapped;
};

// Raised when the circuit needs more chips than fit on one board
class BoardFullError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Key for one chip pin in a net table
inline int pin_key(int chip, int pin) {
    return chip * 16 + pin;
}
inline int key_chip(int key) {
    return key / 16;
}
inline int key_pin(int key) {
    return key % 16;
}

// Column of the first chip, after the switch columns and one empty column
int first_chip_col(const Spec& spec);

// How many chips fit between the switches and the LEDs, with two empty columns between chips
int board_capacity(const Spec& spec);

// The columns chips use, two empty columns apart
Vec<int> chip_columns(const Spec& spec, int count);

// Default strip for each switch and LED, switches on the left and LEDs on the right
HashMap<std::string, Strip> default_io(const Spec& spec);

// The input pins of a slot, the other way round when the gate is swapped
Vec<int> input_pins(const Slot& slot, bool swapped);

// The net on every used chip pin, a signal id or one of the two rails
// Unused gate inputs are tied to GND and unused gate outputs are left out
HashMap<int, int> pin_nets(const Circuit& c, const Placement& p, const Catalog& cat);

// Every legal chip slot for each gate
Vec<Vec<SlotRef>> slot_domains(const Circuit& c, const Vec<PlacedChip>& chips, const Catalog& cat, bool morph);

// Total distance from the first hole of each signal to its other holes
int layout_score(const HashMap<int, int>& nets, const Vec<int>& cols);

// Pick the order of chips that keeps each signal short
Vec<int> best_chip_order(const HashMap<int, int>& nets, int count, const Vec<int>& cols);

// Plug each switch and LED into the strip of a pin on its signal when we can
HashMap<std::string, Strip> attach_io(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat,
                                      bool strip_aware);

// Put every gate into a chip slot and every chip on the board
Placement place(const Circuit& c, const Spec& spec, const Catalog& cat, bool morph = true, bool strip_aware = true,
                HashMap<std::string, double>* stats = nullptr);

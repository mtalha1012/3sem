#pragma once

#include <string>

#include "ds/hash_map.h"
#include "ds/vec.h"
#include "src/model.h"
#include "src/place.h"
#include "src/wire.h"

// Random moves looked at in each step of hill climbing and tabu search
const int SAMPLE = 30;
// Steps a moved gate, chip, switch or LED stays tabu
const int TENURE = 15;
// Annealing starts at this share of the starting cost and cools by this factor each step
const double START_TEMP_SHARE = 0.10;
const double COOLING = 0.995;
// Tabu search and annealing stop after this many steps in a row with no new best
const int STALL = 150;
// Signals whose wires are shorter than this in total are left alone when the board is clean
const double MIN_FOCUS = 10;
// Seconds the tidy search spends routing one change before it gives that change up
const double MOVE_SECONDS = 1.0;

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

// A placement together with its routed wires
struct RoutedBoard {
    Placement placement;
    Wiring wiring;
};

// How a routed board ranks, wires that are missing or share a hole matter most, then crossings, then cost
struct RouteKey {
    int faults = 0;
    int crossings = 0;
    double cost = 0;

    bool operator<(const RouteKey& o) const;
};

RouteKey route_key(const RoutedBoard& board, const Catalog& cat, const std::string& mode);

// The small changes PCB tools make when they untangle wires, in the order we try them
enum SwapKind { PIN_SWAP = 0, IO_MOVE = 1, GATE_SWAP = 2, GATE_MOVE = 3 };

// One small change, only the fields its kind needs are filled in
struct SwapMove {
    SwapKind kind = PIN_SWAP;
    int gate = -1;
    int other_gate = -1;
    SlotRef slot;
    std::string io;
    Strip strip;
    // The signals whose wires this change moves
    Vec<int> signals;
};

// Every small change to a placement in a fixed order
Vec<SwapMove> swap_moves(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, bool morph,
                         bool strip_aware);

// Keep the changes that touch long wires and put those first, a change can only shorten the wires it touches
// While wires still cross every change stays, because any of them may untangle the board
Vec<SwapMove> focus_moves(const Circuit& c, const Spec& spec, const Vec<SwapMove>& moves, const Wiring& w);

// The placement after one small change
Placement apply_move(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, const SwapMove& move,
                     bool strip_aware);

// Options for the tidy search
struct TidyOptions {
    std::string mode = "price";
    bool morph = true;
    bool strip_aware = true;
    double seconds = 30;
    // Stop after this many tried changes, negative means no limit
    int tries = -1;
};

// Untangle the wires by swapping pins and gates and moving gates and switches
// Every change is judged by real routing and kept when the board gets cleaner or cheaper
// It stops after a whole round of changes without a gain, or when time runs out
RoutedBoard swap_search(const Circuit& c, const Spec& spec, const RoutedBoard& start, const Catalog& cat,
                        const TidyOptions& opt);

#pragma once

#include "ds/bitset.h"
#include "ds/vec.h"
#include "src/grid.h"

// Routing cost of one hole of wire, of a bend, of one crossing and of sharing a hole with another wire
// A bend is worth a few holes of wire and a crossing is worth more than any wire on the board
const double STEP_COST = 10;
const double BEND_COST = 35;
const double CROSS_COST = 2000;
const double OVERLAP_COST = 20000;
// Extra cost of each hole of a diagonal run, so a diagonal only wins where straight turns would pile up
const double DIAG_EXTRA = 25;
// Leaving its own hole through the gap beside a plugged hole costs more than any detour but half a crossing
const double SQUEEZE_SHARE = 0.5;
// Extra cost of passing a gap beside one long wire, less than a zigzag round it
const double LIGHT_GAP_COST = 25;
// Extra cost of each half step of a long squeeze, running between wires on both sides for more than five holes
const double SQUEEZE_COST = 300;
const int LONG_SQUEEZE = 5;

// How each point is used by the wires routed so far
// A wire runs over it one way, or it is closed because a wire bends there or two wires meet there
enum Use : char { FREE = 0, RUNS_ACROSS = 1, RUNS_UP_DOWN = 2, CLOSED = 3 };
using UseMap = Vec<char>;

// Everything one path search needs to know
struct PathQuery {
    // The holes the wire may start from and end at, as point numbers
    Vec<int> starts;
    Vec<int> goals;
    // Points no wire may touch
    Bitset blocked = no_points();
    // Gaps beside the end holes, the wire only squeezes out there when it has no other way
    Bitset avoid = no_points();
    // Holes of short wires, a gap beside them is never tight
    Bitset thin = no_points();
    // Points over the body of a chip
    Bitset chips = no_points();
    // True lets the wire share holes with other wires when there is no other way
    bool allow_overlap = false;
    double cross_cost = CROSS_COST;
    // Extra cost of points the wires fought over before, or null
    const Vec<double>* history = nullptr;
    // The clock time at which the search gives up, zero means never
    double give_up_at = 0;
};

// The cost of turning from one way to another, a turn into or out of a diagonal is half a bend
double turn_cost(int before, int after);

// A star search from any start to any goal, the answer holds every point on the way and is empty when there is none
Vec<int> find_path(const PathQuery& query, const UseMap& used);

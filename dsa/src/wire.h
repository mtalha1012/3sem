#pragma once

#include <string>

#include "ds/bitset.h"
#include "ds/hash_map.h"
#include "ds/vec.h"
#include "src/board.h"
#include "src/grid.h"
#include "src/model.h"
#include "src/place.h"

// Holes in one strip
const int STRIP_SIZE = 5;

// One jumper wire
struct Wire {
    Hole a;
    Hole b;
    // The corners of the wire as grid points, both ends included
    Vec<int> path;
    // Signal name, or VCC or GND
    std::string net;
    // Every grid point of the routed path, kept so a later move can reuse it, empty when it was not routed
    Vec<int> steps;
};

// Every wire on the board, and how full each strip is
struct Wiring {
    Vec<Wire> wires;
    // Holes used in each strip by pins, wire ends, switches and LEDs
    HashMap<Strip, int> used;
    // The hole each switch and LED lead plugs into
    HashMap<std::string, Hole> io_hole;
    // How many wires could not be routed clear of the others and stay straight
    int unrouted = 0;
    // How many times one wire crosses over another
    int crossings = 0;
    // How many holes two wires share because there was no other way
    int overlaps = 0;
};

// A wire that runs straight between its two ends
Wire straight_wire(const Hole& a, const Hole& b, const std::string& net);

// Length of a wire in holes, crossing the centre gap counts 2
double wire_length(const Wire& w);

// Length of every wire added up
double total_length(const Wiring& w);

// True for a wire of one of the two rails
bool is_power(const Wire& w);

// Readable name for each signal, input names, output names, or n followed by the signal id
HashMap<int, std::string> signal_names(const Circuit& c, const Spec& spec);

// The net key of each output LED, a signal id or a rail
int output_net(const Circuit& c, int k);

// Every net with the strips it must join, keyed by net name
HashMap<std::string, Vec<Strip>> nets(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat);

// Tracks which holes are taken while we wire
class Board {
public:
    // One bit for each grid point, only holes are ever set
    Bitset taken = no_points();
    HashMap<Strip, int> used;

    // Mark a hole as taken
    void take(const Hole& h);
    bool is_taken(const Hole& h) const;
    // Free holes left in a strip, rails never run out
    int room(const Strip& s) const;
    // The free hole of a strip closest to a target hole
    Hole free_hole_near(const Strip& s, const Hole& target) const;
    // The free hole farthest from the centre gap, where a switch or LED lead goes
    Hole outer_hole(const Strip& s) const;
};

// The centre hole of a strip, used to measure how far apart strips are
Hole strip_centre(const Strip& s, const Hole& near);

// Distance between two strips through their closest holes
int strip_distance(const Strip& s, const Strip& t);

// An empty strip near a hole, used as a junction when strips are full
Strip junction_strip(const Board& board, const Hole& near);

// Add one wire between two strips, taking a free hole in each
void add_wire(Board& board, Vec<Wire>& wires, const Strip& s, const Strip& t, const std::string& net);

// Join the strips of one signal with Kruskal and a capacity check on each strip
void connect_net(Board& board, Vec<Wire>& wires, const std::string& name, const Vec<Strip>& strips);

// Wire every power pin and tie straight to the nearest rail hole
void connect_power(Board& board, Vec<Wire>& wires, const std::string& name, const Vec<Strip>& strips);

// Wire the whole board
// Fast means less searching, and another seed tries the wires in another order
Wiring wire(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, bool route = true,
            bool fast = false, int seed = 0);

// Wire a new placement by reusing the routed paths of an old wiring wherever they still fit
// Only the other wires are routed, so a small move costs only a small amount of work
// Every path search gives up at the given clock time, zero means never
Wiring rewire(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, const Wiring& old,
              double give_up_at = 0);

// Look at every signal wire once more on a finished board, so a wire end may slide to a closer hole of its strip
Wiring polish(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, const Wiring& old);

// Places where wires of two different nets touch or cross each other
struct Contacts {
    int overlaps = 0;
    int crossings = 0;
};

// Count the places where two wires touch or overlap, and the places where two wires cross
Contacts wire_overlaps(const Vec<Wire>& wires);

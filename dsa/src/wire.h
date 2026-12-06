#pragma once

#include <string>

#include "ds/hash_map.h"
#include "ds/hash_set.h"
#include "ds/vec.h"
#include "src/board.h"
#include "src/model.h"
#include "src/place.h"

// Holes in one strip
const int STRIP_SIZE = 5;

// One jumper wire
struct Wire {
    Hole a;
    Hole b;
    // Holes the wire runs over, both ends included
    Vec<Hole> path;
    // Signal name, or VCC or GND
    std::string net;
};

// Every wire on the board, and how full each strip is
struct Wiring {
    Vec<Wire> wires;
    // Holes used in each strip by pins, wire ends, switches and LEDs
    HashMap<Strip, int> used;
    // The hole each switch and LED lead plugs into
    HashMap<std::string, Hole> io_hole;
};

// Length of a wire in holes, crossing the centre gap counts 2
int wire_length(const Wire& w);

// Readable name for each signal, input names, output names, or n followed by the signal id
HashMap<int, std::string> signal_names(const Circuit& c, const Spec& spec);

// The net key of each output LED, a signal id or a rail
int output_net(const Circuit& c, int k);

// Every net with the strips it must join, keyed by net name
HashMap<std::string, Vec<Strip>> nets(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat);

// Tracks which holes are taken while we wire
class Board {
public:
    HashSet<Hole> taken;
    HashMap<Strip, int> used;

    // Mark a hole as taken
    void take(const Hole& h);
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

// A star search for a path over free holes between two wire ends, empty when there is none
Vec<Hole> route_path(const Hole& a, const Hole& b, const HashSet<Hole>& blocked);

// Wire the whole board
Wiring wire(const Circuit& c, const Spec& spec, const Placement& p, const Catalog& cat, bool route = true);

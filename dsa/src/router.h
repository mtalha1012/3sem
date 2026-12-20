#pragma once

#include "ds/bitset.h"
#include "ds/vec.h"
#include "src/search.h"
#include "src/wire.h"

// How many times every wire gets to pick a better plug hole
const int REFINE_PASSES = 6;
// How many different wire orders we try before we accept the best one
const int ROUTE_TRIES = 5;
// How many rounds the wires get to settle where they cross, and how often that is started again
const int NEGOTIATE_ROUNDS = 40;
const int NEGOTIATE_TRIES = 2;
// A try stops after this many rounds in a row with nothing better
const int QUIET_ROUNDS = 8;
// The extra cost a crossing point gets each round
const double HISTORY_COST = 100;
// Crossings start at this share of their full cost and grow by this factor each round
const double START_SHARE = 0.05;
const double GROWTH = 1.3;
// How far a seeded try may shake the short wires first order, in holes of length
const double SHAKE = 4.0;
// A wire this long or shorter counts as a short wire, it never makes the gap beside it tight
const int SHORT_WIRE = 5;

// How often a path crosses wires that run the other way, and how often it shares a point in another way
struct Meetings {
    int crossings = 0;
    int overlaps = 0;
};

// How good a set of paths is, missing wires first, then shared holes, crossings and the cost of bends and length
struct PathsScore {
    int missing = 0;
    int overlaps = 0;
    int crossings = 0;
    double cost = 0;

    bool operator<(const PathsScore& o) const;
};

// Two wires by their numbers
struct WirePair {
    int first = 0;
    int second = 0;

    bool operator==(const WirePair& o) const { return first == o.first && second == o.second; }
    bool operator<(const WirePair& o) const { return first != o.first ? first < o.first : second < o.second; }
};

// Routes the wires of one board, every wire has one path and an empty path means it has none yet
class Router {
public:
    Vec<Wire>& wires;
    // Holes with something plugged in, wire ends included
    Bitset taken;
    Vec<Vec<int>> paths;
    // The clock time at which every path search gives up, zero means never
    double give_up_at = 0;

    Router(Vec<Wire>& board_wires, const Bitset& taken_holes, const Placement& p);

    // Give every wire a path, first with no overlaps and no crossings, otherwise with as few as we can find
    void route_all(bool fast, int seed);

    // Route only the wires that have no path yet against the paths we already have
    void route_missing();

    // Route every signal wire again until no wire gets any better
    // Careful means a wire only moves when the new way is better and not longer
    void straighten(bool careful = false);

    // Swap a bent piece of a wire for a straight one or a single corner when that is cheaper and the way is free
    void flatten();

    // Write the paths into the wires and count how often they meet
    Meetings finish();

    // How many wires have no path
    int missing() const;

private:
    Bitset chips_;

    // A path between fixed ends, sharing holes with other wires only when there is no other way
    Vec<int> route_fixed(int a, int b, const Bitset& plugged, const UseMap& used, const Bitset& thin, bool share) const;
    Vec<int> route_fixed_or_share(int a, int b, const Bitset& plugged, const UseMap& used, const Bitset& thin) const;

    // Route one wire again against all the others, it may plug into any free hole on its side of the net
    bool reroute(int i, const Vec<double>* history = nullptr, double cross_cost = CROSS_COST, bool careful = false);
    // Take out two wires and route them again in both orders, keep the order that makes the board better
    bool reroute_two(int k, int j);
    // Let a wire that bends or runs long make room by moving a wire next to it
    void untangle();
    // Wires take turns to route again, and points where wires cross get dearer every round
    void negotiate(int seed);
    // Let a wire that is boxed in plug into another free hole of the same strip
    void route_boxed_in(int i, UseMap& used);
    // One try at a cheaper piece for one wire, true when the path changed
    bool flatten_once(Vec<int>& path, double& best, const UseMap& used, const Bitset& plugged) const;

    // One attempt at routing the wires one by one in the given order
    struct Attempt;
    Attempt route_in_order(const Vec<int>& order) const;

    // A saved state of the board that can be put back later
    struct Snapshot;
    Snapshot save() const;
    void restore(const Snapshot& state);

    // The numbers of all signal wires that have a path
    Vec<int> signal_wires() const;
    // The marks of every path except one
    UseMap used_without(int skip) const;
    // Every plugged hole except the two ends of one wire
    Bitset taken_without(int i) const;
    // The holes short wires plug into or run over, leaving out one wire
    Bitset short_holes(int skip) const;
    // The free holes on each side of a wire when that wire is taken out of its net
    void plug_choices(int i, const Bitset& plugged, Vec<int>& starts, Vec<int>& goals) const;
    PathsScore score() const;
    // The points where two wires cross or share a hole
    Bitset trouble_points() const;
    bool has_trouble() const;
    // The wires that cross or touch another wire, and the pairs of them
    Vec<int> crossing_wires() const;
    Vec<WirePair> crossing_pairs() const;
};

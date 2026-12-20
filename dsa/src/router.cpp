#include "src/router.h"

#include <limits>

#include "ds/dsu.h"
#include "ds/sort.h"
#include "src/rng.h"
#include "src/verify.h"

// Number of a wire that does not exist, so nothing is left out
static const int NO_WIRE = -1;

// Smallest gain that counts as better
static const double TINY = 1e-9;

// Rows of the grid that lie over the body of a chip, from the lane above row e to the lane below row f
static const int CHIP_TOP_LINE = 2 * ROW_E;
static const int CHIP_BOTTOM_LINE = 2 * ROW_F + 2;

bool PathsScore::operator<(const PathsScore& o) const {
    if (missing != o.missing) {
        return missing < o.missing;
    }
    if (overlaps != o.overlaps) {
        return overlaps < o.overlaps;
    }
    if (crossings != o.crossings) {
        return crossings < o.crossings;
    }
    return cost < o.cost;
}

// What one attempt at routing gives
struct Router::Attempt {
    Vec<Vec<int>> paths;
    Vec<int> failed;
    Vec<int> crossed;
    Meetings met;
    double length = 0;

    bool operator<(const Attempt& o) const {
        PathsScore mine{failed.size(), met.overlaps, met.crossings, length};
        PathsScore other{o.failed.size(), o.met.overlaps, o.met.crossings, o.length};
        return mine < other;
    }
};

// The plug holes and paths of every wire
struct Router::Snapshot {
    Vec<Hole> first_ends;
    Vec<Hole> second_ends;
    Vec<Vec<int>> paths;
    Bitset taken;
};

// The points over the body of any chip or just beside it
static Bitset chip_points(const Placement& p) {
    const Grid& g = grid();
    Bitset set = no_points();
    for (int k = 0; k < POINT_COUNT; k++) {
        if (g.line[k] < CHIP_TOP_LINE || g.line[k] > CHIP_BOTTOM_LINE) {
            continue;
        }
        for (const PlacedChip& chip : p.chips) {
            // Half a column is added on both sides
            if (g.col2[k] >= 2 * chip.col - 1 && g.col2[k] <= 2 * (chip.col + 6) + 1) {
                set.set(k);
            }
        }
    }
    return set;
}

// An empty map with no wire on any point
static UseMap empty_map() {
    UseMap used;
    used.resize(POINT_COUNT, FREE);
    return used;
}

// Remember which way a path runs over each of its points, and count how often it meets other wires
static Meetings mark_used(const Vec<int>& path, UseMap& used) {
    const Grid& g = grid();
    Meetings met;
    for (int i = 1; i + 1 < path.size(); i++) {
        int before = path[i - 1];
        int here = path[i];
        int after = path[i + 1];
        char kind = CLOSED;
        if (g.line[before] == g.line[here] && g.line[here] == g.line[after]) {
            kind = RUNS_ACROSS;
        } else if (g.col2[before] == g.col2[here] && g.col2[here] == g.col2[after]) {
            kind = RUNS_UP_DOWN;
        }
        if (used[here] == FREE) {
            used[here] = kind;
            continue;
        }
        // Only two wires that run straight over each other make a clean crossing
        if (used[here] != kind && used[here] != CLOSED && kind != CLOSED) {
            met.crossings++;
        } else {
            met.overlaps++;
        }
        used[here] = CLOSED;
    }
    return met;
}

// What a path costs the router, bends and crossings count as extra length
static double path_cost(const Vec<int>& path, const UseMap& used) {
    UseMap marks = used;
    Meetings met = mark_used(path, marks);
    double turns = 0;
    double length = 0;
    double slanted = 0;
    int before = NO_WAY;
    for (int i = 1; i < path.size(); i++) {
        int way = step_way(path[i - 1], path[i]);
        double step = point_distance(path[i - 1], path[i]);
        turns += turn_cost(before, way);
        length += step;
        if (way == DIAG_RIGHT || way == DIAG_LEFT) {
            slanted += step;
        }
        before = way;
    }
    return STEP_COST * length + DIAG_EXTRA * slanted + turns + CROSS_COST * met.crossings +
           OVERLAP_COST * met.overlaps;
}

// The cost of a wire if it ran straight between its ends
static double ideal_cost(int a, int b) {
    const Grid& g = grid();
    double bend = g.line[a] != g.line[b] && g.col2[a] != g.col2[b] ? BEND_COST : 0;
    return STEP_COST * point_distance(a, b) + bend;
}

// How many times a path squeezes out of its own hole beside a plugged hole
static int squeezes(const Vec<int>& path, const Bitset& plugged) {
    Bitset others = plugged;
    others.reset(path[0]);
    others.reset(path.back());
    Bitset gaps = gaps_beside(Vec<int>{path[0], path.back()}, others);
    int count = 0;
    for (int i = 1; i + 1 < path.size(); i++) {
        if (gaps.test(path[i])) {
            count++;
            // Each gap counts once
            gaps.reset(path[i]);
        }
    }
    return count;
}

// The cost of a path together with its squeezes
static double full_cost(const Vec<int>& path, const UseMap& used, const Bitset& plugged) {
    return path_cost(path, used) + SQUEEZE_SHARE * CROSS_COST * squeezes(path, plugged);
}

// True when a point between the two ends of a path is in the set
static bool inside_touches(const Vec<int>& path, const Bitset& set) {
    for (int i = 1; i + 1 < path.size(); i++) {
        if (set.test(path[i])) {
            return true;
        }
    }
    return false;
}

Router::Router(Vec<Wire>& board_wires, const Bitset& taken_holes, const Placement& p)
    : wires(board_wires), taken(taken_holes), chips_(chip_points(p)) {
    paths.resize(wires.size());
}

int Router::missing() const {
    int count = 0;
    for (const Vec<int>& path : paths) {
        count += path.empty() ? 1 : 0;
    }
    return count;
}

Vec<int> Router::signal_wires() const {
    Vec<int> out;
    for (int i = 0; i < wires.size(); i++) {
        if (!paths[i].empty() && !is_power(wires[i])) {
            out.push(i);
        }
    }
    return out;
}

UseMap Router::used_without(int skip) const {
    UseMap used = empty_map();
    for (int j = 0; j < paths.size(); j++) {
        if (j != skip) {
            mark_used(paths[j], used);
        }
    }
    return used;
}

Bitset Router::taken_without(int i) const {
    Bitset rest = taken;
    rest.reset(point_of(wires[i].a));
    rest.reset(point_of(wires[i].b));
    return rest;
}

Bitset Router::short_holes(int skip) const {
    Bitset holes = no_points();
    for (int i = 0; i < wires.size(); i++) {
        const Wire& w = wires[i];
        if (i == skip || hole_distance(w.a, w.b) > SHORT_WIRE) {
            continue;
        }
        holes.set(point_of(w.a));
        holes.set(point_of(w.b));
        if (w.a.row == w.b.row) {
            int low = w.a.col < w.b.col ? w.a.col : w.b.col;
            int high = w.a.col < w.b.col ? w.b.col : w.a.col;
            for (int col = low; col <= high; col++) {
                holes.set(point_of(Hole{w.a.row, col}));
            }
        }
    }
    return holes;
}

Router::Snapshot Router::save() const {
    Snapshot state;
    for (const Wire& w : wires) {
        state.first_ends.push(w.a);
        state.second_ends.push(w.b);
    }
    state.paths = paths;
    state.taken = taken;
    return state;
}

void Router::restore(const Snapshot& state) {
    for (int i = 0; i < wires.size(); i++) {
        wires[i].a = state.first_ends[i];
        wires[i].b = state.second_ends[i];
    }
    paths = state.paths;
    taken = state.taken;
}

PathsScore Router::score() const {
    PathsScore total;
    UseMap used = empty_map();
    for (const Vec<int>& path : paths) {
        if (path.empty()) {
            total.missing++;
            continue;
        }
        total.cost += path_cost(path, used);
        Meetings met = mark_used(path, used);
        total.crossings += met.crossings;
        total.overlaps += met.overlaps;
    }
    return total;
}

Bitset Router::trouble_points() const {
    UseMap used = empty_map();
    Bitset points = no_points();
    for (const Vec<int>& path : paths) {
        for (int i = 1; i + 1 < path.size(); i++) {
            if (used[path[i]] != FREE) {
                points.set(path[i]);
            }
        }
        mark_used(path, used);
    }
    return points;
}

bool Router::has_trouble() const {
    return trouble_points().count() > 0;
}

Vec<int> Router::crossing_wires() const {
    Bitset points = trouble_points();
    Vec<int> out;
    for (int i = 0; i < paths.size(); i++) {
        for (int k : paths[i]) {
            if (points.test(k)) {
                out.push(i);
                break;
            }
        }
    }
    return out;
}

Vec<WirePair> Router::crossing_pairs() const {
    Bitset points = trouble_points();
    Vec<WirePair> pairs;
    for (int k = 0; k < POINT_COUNT; k++) {
        if (!points.test(k)) {
            continue;
        }
        Vec<int> here;
        for (int i = 0; i < paths.size(); i++) {
            if (paths[i].contains(k)) {
                here.push(i);
            }
        }
        for (int x = 0; x < here.size(); x++) {
            for (int y = x + 1; y < here.size(); y++) {
                WirePair pair{here[x], here[y]};
                if (!pairs.contains(pair)) {
                    pairs.push(pair);
                }
            }
        }
    }
    sort_vec(pairs);
    return pairs;
}

Vec<int> Router::route_fixed(int a, int b, const Bitset& plugged, const UseMap& used, const Bitset& thin,
                             bool share) const {
    PathQuery q;
    q.starts = Vec<int>{a};
    q.goals = Vec<int>{b};
    q.blocked = plugged;
    // The gaps beside its own two holes are dear to squeeze through
    Bitset others = plugged;
    others.reset(a);
    others.reset(b);
    q.avoid = gaps_beside(Vec<int>{a, b}, others);
    q.thin = thin;
    q.chips = chips_;
    q.allow_overlap = share;
    q.give_up_at = give_up_at;
    return find_path(q, used);
}

Vec<int> Router::route_fixed_or_share(int a, int b, const Bitset& plugged, const UseMap& used,
                                      const Bitset& thin) const {
    Vec<int> path = route_fixed(a, b, plugged, used, thin, false);
    if (path.empty()) {
        path = route_fixed(a, b, plugged, used, thin, true);
    }
    return path;
}

void Router::plug_choices(int i, const Bitset& plugged, Vec<int>& starts, Vec<int>& goals) const {
    const Wire& w = wires[i];
    // Join the strips of the net with every wire except this one, the net falls in two parts
    Vec<Strip> strips;
    DSU dsu(2 + 2 * (COLUMNS + 1));
    for (int j = 0; j < wires.size(); j++) {
        if (wires[j].net != w.net) {
            continue;
        }
        Strip s = strip_of(wires[j].a);
        Strip t = strip_of(wires[j].b);
        strips.push(s);
        strips.push(t);
        if (j != i) {
            dsu.unite(strip_number(s), strip_number(t));
        }
    }
    sort_vec(strips);
    // A hole is no good when another wire runs over it
    Bitset closed = plugged;
    for (int j = 0; j < paths.size(); j++) {
        if (j != i) {
            closed.add_all(points_in(paths[j]));
        }
    }
    int side_a = dsu.find(strip_number(strip_of(w.a)));
    int side_b = dsu.find(strip_number(strip_of(w.b)));
    for (int k = 0; k < strips.size(); k++) {
        // The list is sorted, so equal strips are next to each other
        if (k > 0 && strips[k] == strips[k - 1]) {
            continue;
        }
        int side = dsu.find(strip_number(strips[k]));
        for (const Hole& h : strip_holes(strips[k])) {
            int point = point_of(h);
            if (closed.test(point)) {
                continue;
            }
            if (side == side_a) {
                starts.push(point);
            }
            if (side == side_b) {
                goals.push(point);
            }
        }
    }
}

bool Router::reroute(int i, const Vec<double>* history, double cross_cost, bool careful) {
    Wire& w = wires[i];
    UseMap used = used_without(i);
    Bitset plugged = taken_without(i);
    PathQuery q;
    plug_choices(i, plugged, q.starts, q.goals);
    if (q.starts.empty() || q.goals.empty()) {
        return false;
    }
    // The holes it may plug into close the gaps beside them, so it never runs out between its own end and another wire
    Vec<int> ends = q.starts;
    for (int b : q.goals) {
        ends.push(b);
    }
    Bitset near = gaps_beside(ends, points_in(ends));
    // A gap between a start and a goal stays open
    near.remove_all(gaps_beside(q.starts, points_in(q.goals)));
    q.blocked = plugged;
    q.blocked.add_all(near);
    q.thin = short_holes(i);
    q.chips = chips_;
    q.history = history;
    q.cross_cost = cross_cost;
    q.give_up_at = give_up_at;
    Vec<int> path = find_path(q, used);
    if (path.empty()) {
        return false;
    }
    // A wire whose old path now runs over a plug hole or between two plugged holes must move
    double old_cost = std::numeric_limits<double>::infinity();
    if (!paths[i].empty() && (careful || !inside_touches(paths[i], q.blocked))) {
        old_cost = full_cost(paths[i], used, plugged);
    }
    if (full_cost(path, used, plugged) >= old_cost - TINY && history == nullptr) {
        return false;
    }
    if (careful && path_length(path) > path_length(paths[i]) + TINY) {
        return false;
    }
    taken = plugged;
    taken.set(path[0]);
    taken.set(path.back());
    w.a = hole_at(path[0]);
    w.b = hole_at(path.back());
    paths[i] = path;
    return true;
}

// Every point of a straight line from one point to another on the same line or the same column
static Vec<int> line_points(int a, int b) {
    const Grid& g = grid();
    int dy = (g.line[b] > g.line[a]) - (g.line[b] < g.line[a]);
    int dx = (g.col2[b] > g.col2[a]) - (g.col2[b] < g.col2[a]);
    Vec<int> out;
    int line = g.line[a];
    int col2 = g.col2[a];
    out.push(a);
    while (out.back() != b) {
        line += dy;
        col2 += dx;
        out.push(point_at(line, col2));
    }
    return out;
}

// Add the points from one place in a path up to but not including another to the end of a list
static void add_piece(Vec<int>& out, const Vec<int>& from, int start, int end) {
    for (int i = start; i < end; i++) {
        out.push(from[i]);
    }
}

// The ways to join two points with one straight line or with one corner
static Vec<Vec<int>> corner_ways(int a, int b) {
    const Grid& g = grid();
    Vec<Vec<int>> ways;
    if (g.line[a] == g.line[b] || g.col2[a] == g.col2[b]) {
        ways.push(line_points(a, b));
        return ways;
    }
    int corners[2] = {point_at(g.line[a], g.col2[b]), point_at(g.line[b], g.col2[a])};
    for (int corner : corners) {
        Vec<int> way = line_points(a, corner);
        Vec<int> rest = line_points(corner, b);
        add_piece(way, rest, 1, rest.size());
        ways.push(way);
    }
    return ways;
}

// Drop the points that lie on a straight run, the wire still follows the same line
static Vec<int> simplify(const Vec<int>& path) {
    Vec<int> kept = {path[0]};
    for (int i = 1; i + 1 < path.size(); i++) {
        if (step_way(path[i - 1], path[i]) != step_way(path[i], path[i + 1])) {
            kept.push(path[i]);
        }
    }
    kept.push(path.back());
    return kept;
}

bool Router::flatten_once(Vec<int>& path, double& best, const UseMap& used, const Bitset& plugged) const {
    Vec<int> corners = simplify(path);
    for (int a = 0; a + 1 < corners.size(); a++) {
        for (int b = a + 1; b < corners.size() && b < a + 4; b++) {
            int start = path.index_of(corners[a]);
            int end = path.index_of(corners[b]);
            Vec<int> piece;
            add_piece(piece, path, start, end + 1);
            for (const Vec<int>& way : corner_ways(corners[a], corners[b])) {
                if (way == piece || inside_touches(way, plugged) || inside_touches(way, chips_)) {
                    continue;
                }
                Vec<int> changed;
                add_piece(changed, path, 0, start);
                add_piece(changed, way, 0, way.size());
                add_piece(changed, path, end + 1, path.size());
                double value = full_cost(changed, used, plugged);
                if (value < best - TINY) {
                    path = changed;
                    best = value;
                    return true;
                }
            }
        }
    }
    return false;
}

void Router::flatten() {
    for (int i = 0; i < paths.size(); i++) {
        if (paths[i].empty()) {
            continue;
        }
        UseMap used = used_without(i);
        Bitset plugged = taken_without(i);
        Vec<int> path = paths[i];
        double best = full_cost(path, used, plugged);
        while (flatten_once(path, best, used, plugged)) {
        }
        paths[i] = path;
    }
}

void Router::straighten(bool careful) {
    Vec<int> signal = signal_wires();
    for (int pass = 0; pass < REFINE_PASSES; pass++) {
        bool changed = false;
        for (int i : signal) {
            changed = reroute(i, nullptr, CROSS_COST, careful) || changed;
        }
        if (!changed) {
            break;
        }
    }
}

// True when a path comes close to the box around the two ends of a wire
static bool near_box(const Vec<int>& path, int a, int b) {
    const Grid& g = grid();
    int left = g.col2[a] < g.col2[b] ? g.col2[a] : g.col2[b];
    int right = g.col2[a] < g.col2[b] ? g.col2[b] : g.col2[a];
    int top = g.y2[a] < g.y2[b] ? g.y2[a] : g.y2[b];
    int bottom = g.y2[a] < g.y2[b] ? g.y2[b] : g.y2[a];
    // One hole is two half steps
    for (int k : path) {
        if (g.col2[k] >= left - 2 && g.col2[k] <= right + 2 && g.y2[k] >= top - 2 && g.y2[k] <= bottom + 2) {
            return true;
        }
    }
    return false;
}

bool Router::reroute_two(int k, int j) {
    PathsScore best_score = score();
    Snapshot start = save();
    Snapshot best;
    bool found = false;
    for (int turn = 0; turn < 2; turn++) {
        int first = turn == 0 ? k : j;
        int second = turn == 0 ? j : k;
        paths[second].clear();
        bool moved = reroute(first);
        paths[second] = start.paths[second];
        moved = reroute(second) || moved;
        PathsScore now = score();
        // The second wire may not run over a hole the first one has just plugged into
        if (moved && now < best_score && !inside_touches(paths[second], taken)) {
            best_score = now;
            best = save();
            found = true;
        }
        restore(start);
    }
    if (found) {
        restore(best);
    }
    return found;
}

void Router::untangle() {
    Vec<int> signal = signal_wires();
    for (int pass = 0; pass < REFINE_PASSES; pass++) {
        bool changed = false;
        for (int k : signal) {
            double ideal = ideal_cost(point_of(wires[k].a), point_of(wires[k].b));
            if (path_cost(paths[k], used_without(k)) <= ideal + TINY) {
                continue;
            }
            for (int j : signal) {
                if (j != k && near_box(paths[j], point_of(wires[k].a), point_of(wires[k].b)) && reroute_two(k, j)) {
                    changed = true;
                }
            }
        }
        if (!changed) {
            break;
        }
    }
}

void Router::negotiate(int seed) {
    Vec<int> signal = signal_wires();
    // Each try lets the wires take their turns in another order
    Rng rng(static_cast<uint32_t>(seed));
    Vec<double> history;
    history.resize(POINT_COUNT, 0);
    PathsScore best_score = score();
    Snapshot best = save();
    // Crossings start cheap so every wire first takes the way it likes, then they get dearer each round
    double cross_cost = CROSS_COST * START_SHARE;
    int quiet = 0;
    for (int round = 0; round < NEGOTIATE_ROUNDS; round++) {
        Bitset points = trouble_points();
        // Stop when no wire crosses, or when many rounds found nothing better
        if (points.count() == 0 || quiet > QUIET_ROUNDS) {
            break;
        }
        for (int k = 0; k < POINT_COUNT; k++) {
            if (points.test(k)) {
                history[k] += HISTORY_COST;
            }
        }
        rng.shuffle(signal);
        for (int i : signal) {
            reroute(i, &history, cross_cost);
        }
        cross_cost = cross_cost * GROWTH < CROSS_COST ? cross_cost * GROWTH : CROSS_COST;
        PathsScore now = score();
        quiet++;
        if (now < best_score) {
            best_score = now;
            best = save();
            quiet = 0;
        }
    }
    restore(best);
}

Router::Attempt Router::route_in_order(const Vec<int>& order) const {
    Attempt result;
    result.paths.resize(wires.size());
    UseMap used = empty_map();
    Bitset thin = short_holes(NO_WIRE);
    for (int i : order) {
        Vec<int> path = route_fixed_or_share(point_of(wires[i].a), point_of(wires[i].b), taken, used, thin);
        if (path.empty()) {
            result.failed.push(i);
            continue;
        }
        Meetings met = mark_used(path, used);
        if (met.crossings > 0 || met.overlaps > 0) {
            result.crossed.push(i);
        }
        result.met.crossings += met.crossings;
        result.met.overlaps += met.overlaps;
        result.length += path_length(path);
        result.paths[i] = path;
    }
    return result;
}

// Free holes of the strip that holds one wire end, with that end itself first
static Vec<int> end_choices(const Hole& end, const Bitset& taken) {
    Vec<int> out = {point_of(end)};
    for (const Hole& h : strip_holes(strip_of(end))) {
        if (!taken.test(point_of(h))) {
            out.push(point_of(h));
        }
    }
    return out;
}

// True when a wire already runs through one of these gaps
static bool gaps_in_use(const Bitset& gaps, const UseMap& used) {
    for (int k = 0; k < POINT_COUNT; k++) {
        if (gaps.test(k) && used[k] != FREE) {
            return true;
        }
    }
    return false;
}

void Router::route_boxed_in(int i, UseMap& used) {
    Wire& w = wires[i];
    int old_a = point_of(w.a);
    int old_b = point_of(w.b);
    Bitset thin = short_holes(NO_WIRE);
    for (int a : end_choices(w.a, taken)) {
        for (int b : end_choices(w.b, taken)) {
            Bitset plugged = taken_without(i);
            plugged.set(a);
            plugged.set(b);
            // Another wire may not end up running between a new plug hole and the hole beside it
            bool same_ends = a == old_a && b == old_b;
            if (!same_ends && gaps_in_use(gaps_beside(Vec<int>{a, b}, plugged), used)) {
                continue;
            }
            Vec<int> path = route_fixed(a, b, plugged, used, thin, true);
            if (!path.empty()) {
                taken = plugged;
                w.a = hole_at(a);
                w.b = hole_at(b);
                mark_used(path, used);
                paths[i] = path;
                return;
            }
        }
    }
}

// Sort wire numbers by how long their wires are plus a shake, ties go by the number
static void sort_short_first(Vec<int>& list, const Vec<Wire>& wires, const Vec<double>& shake) {
    sort_vec(list, [&](int i, int j) {
        double a = hole_distance(wires[i].a, wires[i].b) + shake[i];
        double b = hole_distance(wires[j].a, wires[j].b) + shake[j];
        return a != b ? a < b : i < j;
    });
}

void Router::route_all(bool fast, int seed) {
    Vec<int> power;
    Vec<int> signal;
    for (int i = 0; i < wires.size(); i++) {
        if (is_power(wires[i])) {
            power.push(i);
        } else {
            signal.push(i);
        }
    }
    Rng rng(static_cast<uint32_t>(seed));
    // Seed 0 is the usual order, another seed starts from a shaken order so it can find other ways round
    Vec<double> shake;
    shake.resize(wires.size(), 0);
    if (seed != 0) {
        for (int i : signal) {
            shake[i] = rng.random() * SHAKE;
        }
    }
    // Short wires go first, because they have the fewest ways round
    sort_short_first(signal, wires, shake);
    Vec<int> order = power;
    add_piece(order, signal, 0, signal.size());
    Attempt best;
    int tries = fast ? 2 : ROUTE_TRIES;
    for (int t = 0; t < tries; t++) {
        Attempt attempt = route_in_order(order);
        if (t == 0 || attempt < best) {
            best = attempt;
        }
        if (attempt.failed.empty() && attempt.met.overlaps == 0 && attempt.met.crossings == 0) {
            break;
        }
        // Wires that failed or share a hole go first next time and the rest are shuffled
        Vec<int> first = attempt.failed;
        add_piece(first, attempt.crossed, 0, attempt.crossed.size());
        order = power;
        for (int i : first) {
            if (!is_power(wires[i])) {
                order.push(i);
            }
        }
        Vec<int> rest;
        for (int i : signal) {
            if (!first.contains(i)) {
                rest.push(i);
            }
        }
        rng.shuffle(rest);
        add_piece(order, rest, 0, rest.size());
    }
    paths = best.paths;
    UseMap used = used_without(NO_WIRE);
    for (int i : best.failed) {
        route_boxed_in(i, used);
    }
    straighten();
    // Start the settling again in another order while wires still cross, each try begins from the best so far
    int settle_tries = fast ? 1 : NEGOTIATE_TRIES;
    for (int k = 0; k < settle_tries && has_trouble(); k++) {
        negotiate(seed * NEGOTIATE_TRIES + k);
        straighten();
    }
    // The slow pair search only runs while wires still cross, the build step tidies the rest
    if (!fast && has_trouble()) {
        untangle();
    }
    flatten();
}

void Router::route_missing() {
    Vec<int> fresh;
    for (int i = 0; i < wires.size(); i++) {
        if (paths[i].empty()) {
            fresh.push(i);
        }
    }
    Vec<double> no_shake;
    no_shake.resize(wires.size(), 0);
    sort_short_first(fresh, wires, no_shake);
    UseMap used = used_without(NO_WIRE);
    Bitset thin = short_holes(NO_WIRE);
    for (int i : fresh) {
        paths[i] = route_fixed_or_share(point_of(wires[i].a), point_of(wires[i].b), taken, used, thin);
        mark_used(paths[i], used);
    }
    // The new wires and any wire that crosses get one chance to find a better way
    Vec<int> again = fresh;
    for (int i : crossing_wires()) {
        if (!again.contains(i)) {
            again.push(i);
        }
    }
    sort_vec(again);
    for (int i : again) {
        if (!paths[i].empty() && !is_power(wires[i])) {
            reroute(i);
        }
    }
    // Two wires that still cross are both taken out and routed again in each order
    for (const WirePair& pair : crossing_pairs()) {
        if (!is_power(wires[pair.first]) && !is_power(wires[pair.second])) {
            reroute_two(pair.first, pair.second);
        }
    }
}

Meetings Router::finish() {
    Meetings total;
    UseMap used = empty_map();
    for (int i = 0; i < paths.size(); i++) {
        wires[i].steps = paths[i];
        if (paths[i].empty()) {
            continue;
        }
        Meetings met = mark_used(paths[i], used);
        total.crossings += met.crossings;
        total.overlaps += met.overlaps;
        wires[i].path = simplify(paths[i]);
    }
    return total;
}

#include "src/search.h"

#include <limits>

#include "ds/min_heap.h"
#include "src/clock.h"

// Cost of a state the search has not reached yet
static const double FAR_AWAY = std::numeric_limits<double>::infinity();

// The clock is read once every this many steps of the search
static const int CLOCK_EVERY = 256;

static bool is_diagonal(int way) {
    return way == DIAG_RIGHT || way == DIAG_LEFT;
}

double turn_cost(int before, int after) {
    if (before == NO_WAY || before == after) {
        return 0;
    }
    if (is_diagonal(before) != is_diagonal(after)) {
        return BEND_COST / 2;
    }
    return BEND_COST;
}

// One frontier entry, compared like the Python tuple of guess, cost, point and way
struct SearchNode {
    double f = 0;
    double g = 0;
    int point = 0;
    int way = NO_WAY;

    bool operator<(const SearchNode& o) const {
        if (f != o.f) {
            return f < o.f;
        }
        if (g != o.g) {
            return g < o.g;
        }
        if (point != o.point) {
            return point < o.point;
        }
        return way < o.way;
    }
};

// One run of the search, a state is a point together with the way the wire arrived there
class PathSearch {
public:
    PathSearch(const PathQuery& query, const UseMap& used)
        : q_(query), used_(used), grid_(grid()), goal_(points_in(query.goals)) {
        find_gaps();
        find_goal_box();
        int states = POINT_COUNT * WAY_COUNT;
        best_.resize(states, FAR_AWAY);
        from_.resize(states, -1);
        over_start_.resize(states, 0);
        over_count_.resize(states, 0);
    }

    Vec<int> run() {
        for (int a : q_.starts) {
            best_[a * WAY_COUNT] = 0;
            frontier_.push(SearchNode{guess(a, NO_WAY), 0, a, NO_WAY});
        }
        int pops = 0;
        while (!frontier_.empty()) {
            SearchNode node = frontier_.pop();
            int state = node.point * WAY_COUNT + node.way;
            if (goal_.test(node.point)) {
                return walk_back(state);
            }
            // Now and then look at the clock, a wire that takes too long to route is dropped
            pops++;
            if (q_.give_up_at > 0 && pops % CLOCK_EVERY == 0 && now_seconds() > q_.give_up_at) {
                return Vec<int>();
            }
            if (node.g > best_[state]) {
                continue;
            }
            here_ = node;
            try_straight();
            try_diagonals();
            try_halves();
        }
        return Vec<int>();
    }

private:
    const PathQuery& q_;
    const UseMap& used_;
    const Grid& grid_;
    Bitset goal_;
    // Gaps beside a filled hole, and gaps with a filled hole on both sides
    Bitset touched_ = no_points();
    Bitset tight_ = no_points();
    // The box around all goals in half steps
    int left_ = 0;
    int right_ = 0;
    int top_ = 0;
    int bottom_ = 0;
    MinHeap<SearchNode> frontier_;
    // The state we are stepping out of
    SearchNode here_;
    // The cheapest cost of each state and the state before it
    Vec<double> best_;
    Vec<int> from_;
    // The points passed over on the way into each state, kept in one long list
    Vec<int> over_;
    Vec<int> over_start_;
    Vec<int> over_count_;

    bool is_closed(int k) const { return used_[k] != FREE || q_.blocked.test(k); }

    double history_at(int k) const { return q_.history == nullptr ? 0 : (*q_.history)[k]; }

    // A hole counts as filled when another long wire is plugged in it or runs over it
    void find_gaps() {
        Bitset own = goal_;
        for (int a : q_.starts) {
            own.set(a);
        }
        Bitset filled = no_points();
        for (int k = 0; k < POINT_COUNT; k++) {
            if (is_closed(k) && !own.test(k) && !q_.thin.test(k)) {
                filled.set(k);
            }
        }
        for (int k = 0; k < POINT_COUNT; k++) {
            if (!filled.test(k)) {
                continue;
            }
            for (const Neighbour& n : grid_.beside[k]) {
                touched_.set(n.gap);
                if (filled.test(n.hole)) {
                    tight_.set(n.gap);
                }
            }
        }
    }

    void find_goal_box() {
        left_ = right_ = grid_.col2[q_.goals[0]];
        top_ = bottom_ = grid_.y2[q_.goals[0]];
        for (int b : q_.goals) {
            int x = grid_.col2[b];
            int y = grid_.y2[b];
            left_ = x < left_ ? x : left_;
            right_ = x > right_ ? x : right_;
            top_ = y < top_ ? y : top_;
            bottom_ = y > bottom_ ? y : bottom_;
        }
    }

    // The fewest bends the wire still needs to reach the only goal
    int bends_left(int k, int way) const {
        int b = q_.goals[0];
        if (k == b || is_diagonal(way)) {
            return 0;
        }
        if (grid_.line[k] == grid_.line[b]) {
            return way == UP_DOWN ? 1 : 0;
        }
        if (grid_.col2[k] == grid_.col2[b]) {
            return way == ACROSS ? 1 : 0;
        }
        return 1;
    }

    // How far a number lies outside a range, zero when it is inside
    static int outside(int x, int low, int high) {
        if (x < low) {
            return low - x;
        }
        return x > high ? x - high : 0;
    }

    // The cost still to come, the distance to the box around the goals plus the bends it must still make
    double guess(int k, int way) const {
        if (q_.goals.size() == 1) {
            return STEP_COST * point_distance(k, q_.goals[0]) + BEND_COST * bends_left(k, way);
        }
        int dx = outside(grid_.col2[k], left_, right_);
        int dy = outside(grid_.y2[k], top_, bottom_);
        double bend = dx > 0 && dy > 0 ? BEND_COST : 0;
        return STEP_COST * ((dx + dy) / 2.0) + bend;
    }

    // How many half steps a tight stretch runs through this gap along the way the wire goes
    int stretch(int k, int way) const {
        int first = way == ACROSS ? 0 : 2;
        int count = 1;
        for (int d = first; d < first + 2; d++) {
            int j = grid_.ahead[k * DIRECTIONS + d];
            while (j >= 0 && tight_.test(j) && count <= 2 * LONG_SQUEEZE) {
                count++;
                j = grid_.ahead[j * DIRECTIONS + d];
            }
        }
        return count;
    }

    // Running along a tight stretch longer than five holes is a long squeeze, any other gap costs a little
    double gap_cost(int k, int way) const {
        if (!touched_.test(k)) {
            return 0;
        }
        if (!is_diagonal(way) && tight_.test(k) && stretch(k, way) > 2 * LONG_SQUEEZE) {
            return SQUEEZE_COST;
        }
        return LIGHT_GAP_COST;
    }

    // Record a cheaper way into a state, with the points passed over on the way
    void reach(int land, int way, double cost, const Vec<int>& over) {
        int state = land * WAY_COUNT + way;
        double g = here_.g + cost;
        if (g >= best_[state]) {
            return;
        }
        best_[state] = g;
        from_[state] = here_.point * WAY_COUNT + here_.way;
        over_start_[state] = over_.size();
        over_count_[state] = over.size();
        for (int k : over) {
            over_.push(k);
        }
        frontier_.push(SearchNode{g + guess(land, way), g, land, way});
    }

    // Straight steps, going on over any wire that runs the other way
    void try_straight() {
        for (const GridStep& s : grid_.steps[here_.point]) {
            double plain = STEP_COST * s.length;
            double cost = plain + turn_cost(here_.way, s.way);
            char other = s.way == ACROSS ? RUNS_UP_DOWN : RUNS_ACROSS;
            Vec<int> over;
            int land = s.next;
            while (!goal_.test(land) && used_[land] != FREE) {
                int after = grid_.ahead[land * DIRECTIONS + s.heading];
                // A crossing may not sit in the gap between two plugged holes either
                if (used_[land] != other || after < 0 || q_.blocked.test(land)) {
                    break;
                }
                over.push(land);
                cost += q_.cross_cost + history_at(land) + STEP_COST * point_distance(land, after);
                land = after;
            }
            if (!goal_.test(land) && used_[land] != FREE) {
                if (!q_.allow_overlap) {
                    continue;
                }
                over = Vec<int>{s.next};
                land = s.next;
                cost = plain + OVERLAP_COST;
            }
            if (!goal_.test(land) && (q_.blocked.test(land) || q_.chips.test(land))) {
                continue;
            }
            cost += history_at(land);
            if (q_.avoid.test(land)) {
                cost += SQUEEZE_SHARE * q_.cross_cost;
            }
            cost += gap_cost(land, s.way);
            reach(land, s.way, cost, over);
        }
    }

    // Whole diagonal steps to the next row of holes
    void try_diagonals() {
        for (const DiagonalStep& s : grid_.diagonals[here_.point]) {
            if (is_closed(s.middle) || used_[s.land] != FREE) {
                continue;
            }
            // A wire on both ends of a small diagonal beside this one would cross it
            if ((is_closed(s.corners[0]) && is_closed(s.corners[1])) ||
                (is_closed(s.corners[2]) && is_closed(s.corners[3]))) {
                continue;
            }
            bool barred = q_.blocked.test(s.land) || q_.chips.test(s.land) || q_.chips.test(s.middle);
            if (barred && !goal_.test(s.land)) {
                continue;
            }
            double cost = 2 * STEP_COST + 2 * DIAG_EXTRA;
            cost = cost + history_at(s.middle) + history_at(s.land);
            cost += gap_cost(s.middle, s.way);
            cost += turn_cost(here_.way, s.way);
            reach(s.land, s.way, cost, Vec<int>{s.middle});
        }
    }

    // Diagonal half steps to the next lane or row, they never squeeze into a tight gap
    void try_halves() {
        for (const HalfStep& s : grid_.halves[here_.point]) {
            bool barred = q_.blocked.test(s.land) || q_.chips.test(s.land);
            if (used_[s.land] != FREE || (barred && !goal_.test(s.land))) {
                continue;
            }
            if ((is_closed(s.first) && is_closed(s.second)) || tight_.test(s.land)) {
                continue;
            }
            double cost = STEP_COST + DIAG_EXTRA;
            cost += history_at(s.land);
            cost = cost + gap_cost(s.land, s.way) + turn_cost(here_.way, s.way);
            reach(s.land, s.way, cost, Vec<int>());
        }
    }

    // Walk back from the goal to the start, the points we passed over are put back in
    Vec<int> walk_back(int state) const {
        Vec<int> back;
        while (state != -1) {
            back.push(state / WAY_COUNT);
            for (int i = over_count_[state] - 1; i >= 0; i--) {
                back.push(over_[over_start_[state] + i]);
            }
            state = from_[state];
        }
        Vec<int> path;
        path.reserve(back.size());
        for (int i = back.size() - 1; i >= 0; i--) {
            path.push(back[i]);
        }
        return path;
    }
};

Vec<int> find_path(const PathQuery& query, const UseMap& used) {
    PathSearch search(query, used);
    return search.run();
}

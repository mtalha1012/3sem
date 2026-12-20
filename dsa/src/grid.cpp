#include "src/grid.h"

// Line of a row of holes, the lane under that row is the next line
static int line_of_row(int row) {
    return 2 * row + 1;
}

// True when a line is a row of holes, lanes are the even lines
static bool is_hole_line(int line) {
    return line % 2 == 1;
}

// Height of a line in half steps
static int line_y2(int line) {
    if (line == 0) {
        return 2 * row_y(0) - 1;
    }
    if (line == GRID_LINES - 1) {
        return 2 * row_y(ROW_COUNT - 1) + 1;
    }
    int row = (line - 1) / 2;
    if (is_hole_line(line)) {
        return 2 * row_y(row);
    }
    return row_y(row) + row_y(row + 1);
}

// Place of a line when lines are sorted by their Python names, the lane above the board comes last
static int line_rank(int line) {
    if (line == 0) {
        return GRID_LINES - 1;
    }
    int row = (line - 1) / 2;
    return 2 * row_rank(row) + (is_hole_line(line) ? 0 : 1);
}

// Columns are counted in half steps, so column 1 is 2 and column 63 is 126
static bool col_fits(int col2) {
    return col2 >= 2 && col2 <= 2 * COLUMNS;
}

int point_at(int line, int col2) {
    return line_rank(line) * GRID_COLS + col2 - 2;
}

int point_of(const Hole& h) {
    return point_at(line_of_row(h.row), 2 * h.col);
}

Hole hole_at(int point) {
    const Grid& g = grid();
    return Hole{(g.line[point] - 1) / 2, g.col2[point] / 2};
}

// The straight steps from a point, up, down, left and then right
static Vec<GridStep> straight_steps(int line, int col2) {
    Vec<GridStep> steps;
    if (line > 0) {
        double length = (line_y2(line) - line_y2(line - 1)) / 2.0;
        steps.push(GridStep{point_at(line - 1, col2), UP_DOWN, 2, length});
    }
    if (line + 1 < GRID_LINES) {
        double length = (line_y2(line + 1) - line_y2(line)) / 2.0;
        steps.push(GridStep{point_at(line + 1, col2), UP_DOWN, 3, length});
    }
    if (col_fits(col2 - 1)) {
        steps.push(GridStep{point_at(line, col2 - 1), ACROSS, 0, 0.5});
    }
    if (col_fits(col2 + 1)) {
        steps.push(GridStep{point_at(line, col2 + 1), ACROSS, 1, 0.5});
    }
    return steps;
}

// Which diagonal a step is, going down to the right and going up to the left are the same one
static int slant(bool down, bool right) {
    return down == right ? DIAG_RIGHT : DIAG_LEFT;
}

// The whole diagonal steps from a hole, only between rows that are one step apart
static Vec<DiagonalStep> diagonal_steps(int line, int col2) {
    Vec<DiagonalStep> steps;
    for (int side = -1; side <= 1; side += 2) {
        int other = line + 2 * side;
        int lane = line + side;
        if (other < 0 || other >= GRID_LINES || (line_y2(other) - line_y2(line)) * side != 2) {
            continue;
        }
        for (int dc = -1; dc <= 1; dc += 2) {
            if (!col_fits(col2 + 2 * dc)) {
                continue;
            }
            DiagonalStep s;
            s.land = point_at(other, col2 + 2 * dc);
            s.middle = point_at(lane, col2 + dc);
            s.way = slant(side > 0, dc > 0);
            s.corners[0] = point_at(line, col2 + dc);
            s.corners[1] = point_at(lane, col2);
            s.corners[2] = point_at(lane, col2 + 2 * dc);
            s.corners[3] = point_at(other, col2 + dc);
            steps.push(s);
        }
    }
    return steps;
}

// The diagonal half steps from any point to the next line
static Vec<HalfStep> half_steps(int line, int col2) {
    Vec<HalfStep> steps;
    for (int side = -1; side <= 1; side += 2) {
        int other = line + side;
        if (other < 0 || other >= GRID_LINES || (line_y2(other) - line_y2(line)) * side != 1) {
            continue;
        }
        for (int dc = -1; dc <= 1; dc += 2) {
            if (col_fits(col2 + dc)) {
                steps.push(HalfStep{point_at(other, col2 + dc), slant(side > 0, dc > 0), point_at(line, col2 + dc),
                                    point_at(other, col2)});
            }
        }
    }
    return steps;
}

// The holes beside a hole in its own row, and the three nearest holes in the rows above and below
static Vec<Neighbour> hole_neighbours(int line, int col2) {
    Vec<Neighbour> out;
    for (int dc = -1; dc <= 1; dc += 2) {
        if (col_fits(col2 + 2 * dc)) {
            out.push(Neighbour{point_at(line, col2 + 2 * dc), point_at(line, col2 + dc)});
        }
    }
    for (int side = -1; side <= 1; side += 2) {
        int other = line + 2 * side;
        // Rows on two sides of the centre gap are not side by side
        if (other < 0 || other >= GRID_LINES || (line_y2(other) - line_y2(line)) * side != 2) {
            continue;
        }
        for (int dc = -1; dc <= 1; dc++) {
            if (col_fits(col2 + 2 * dc)) {
                out.push(Neighbour{point_at(other, col2 + 2 * dc), point_at(line + side, col2 + dc)});
            }
        }
    }
    return out;
}

Grid::Grid() {
    line.resize(POINT_COUNT);
    col2.resize(POINT_COUNT);
    y2.resize(POINT_COUNT);
    steps.resize(POINT_COUNT);
    ahead.resize(POINT_COUNT * DIRECTIONS, -1);
    diagonals.resize(POINT_COUNT);
    halves.resize(POINT_COUNT);
    beside.resize(POINT_COUNT);
    for (int l = 0; l < GRID_LINES; l++) {
        for (int c = 2; c <= 2 * COLUMNS; c++) {
            int k = point_at(l, c);
            line[k] = l;
            col2[k] = c;
            y2[k] = line_y2(l);
            steps[k] = straight_steps(l, c);
            for (const GridStep& s : steps[k]) {
                ahead[k * DIRECTIONS + s.heading] = s.next;
            }
            halves[k] = half_steps(l, c);
            // A hole sits on a row of holes and on a whole column
            if (is_hole_line(l) && c % 2 == 0) {
                diagonals[k] = diagonal_steps(l, c);
                beside[k] = hole_neighbours(l, c);
            }
        }
    }
}

const Grid& grid() {
    static const Grid shared;
    return shared;
}

double point_distance(int a, int b) {
    const Grid& g = grid();
    int dy = g.y2[a] - g.y2[b];
    int dx = g.col2[a] - g.col2[b];
    return ((dy < 0 ? -dy : dy) + (dx < 0 ? -dx : dx)) / 2.0;
}

double path_length(const Vec<int>& path) {
    double total = 0;
    for (int i = 1; i < path.size(); i++) {
        total += point_distance(path[i - 1], path[i]);
    }
    return total;
}

int step_way(int a, int b) {
    const Grid& g = grid();
    if (g.line[a] == g.line[b]) {
        return ACROSS;
    }
    if (g.col2[a] == g.col2[b]) {
        return UP_DOWN;
    }
    return slant(g.y2[b] > g.y2[a], g.col2[b] > g.col2[a]);
}

// Name of a row of holes as the Python version writes it
static std::string row_name(int row) {
    if (row == ROW_TP) {
        return "T+";
    }
    if (row == ROW_TM) {
        return "T-";
    }
    if (row == ROW_BP) {
        return "B+";
    }
    if (row == ROW_BM) {
        return "B-";
    }
    return std::string(1, static_cast<char>('a' + row - ROW_A));
}

std::string line_name(int point) {
    int line = grid().line[point];
    if (line == 0) {
        return "top.5";
    }
    return row_name((line - 1) / 2) + (is_hole_line(line) ? "" : ".5");
}

Bitset no_points() {
    return Bitset(POINT_COUNT);
}

Bitset points_in(const Vec<int>& points) {
    Bitset set = no_points();
    for (int k : points) {
        set.set(k);
    }
    return set;
}

Bitset gaps_beside(const Vec<int>& holes, const Bitset& plugged) {
    const Grid& g = grid();
    Bitset gaps = no_points();
    for (int h : holes) {
        for (const Neighbour& n : g.beside[h]) {
            if (plugged.test(n.hole)) {
                gaps.set(n.gap);
            }
        }
    }
    return gaps;
}

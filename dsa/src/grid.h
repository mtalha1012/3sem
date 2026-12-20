#pragma once

#include <string>

#include "ds/bitset.h"
#include "ds/vec.h"
#include "src/board.h"

// The routing grid, every hole plus the lanes between the holes
// A wire may run over a row of holes, along the lane between two rows, or half a step outside the outer rails
// Every point of the grid has one number, and a path is a list of these numbers

// Rows and lanes from top to bottom, and half columns from column 1 to column 63
const int GRID_LINES = 2 * ROW_COUNT + 1;
const int GRID_COLS = 2 * COLUMNS - 1;
const int POINT_COUNT = GRID_LINES * GRID_COLS;

// The way a step runs, the first diagonal runs down to the right and the second down to the left
// Ties in the search go by these numbers, which follow the order of the names in the Python version
enum Way { NO_WAY = 0, DIAG_RIGHT = 1, DIAG_LEFT = 2, ACROSS = 3, UP_DOWN = 4 };
const int WAY_COUNT = 5;

// Directions of a straight step, left, right, up and down
const int DIRECTIONS = 4;

// One straight step to the next point
struct GridStep {
    int next = 0;
    int way = NO_WAY;
    int heading = 0;
    double length = 0;
};

// One whole diagonal step from a hole to a hole in the next row, over the point in the middle of four holes
struct DiagonalStep {
    int land = 0;
    int middle = 0;
    int way = NO_WAY;
    // The four points another wire could use to cross this diagonal, two beside each of its halves
    int corners[4] = {0, 0, 0, 0};
};

// One diagonal half step, with the two corners of the other diagonal of that small square
struct HalfStep {
    int land = 0;
    int way = NO_WAY;
    int first = 0;
    int second = 0;
};

// A hole right beside another hole or corner to corner, with the gap point between the two
struct Neighbour {
    int hole = 0;
    int gap = 0;
};

// Tables about every point, worked out once because the grid never changes
struct Grid {
    // Line from top to bottom, and the column and height counted in half steps
    Vec<int> line;
    Vec<int> col2;
    Vec<int> y2;
    Vec<Vec<GridStep>> steps;
    // The next point in each direction, four places for each point, or minus one at the edge
    Vec<int> ahead;
    Vec<Vec<DiagonalStep>> diagonals;
    Vec<Vec<HalfStep>> halves;
    // Only holes have neighbours here
    Vec<Vec<Neighbour>> beside;

    Grid();
};

// The one grid that everybody shares
const Grid& grid();

// The number of the point at a line and a half column, points are numbered in the order the Python names sort
int point_at(int line, int col2);

// The number of a hole
int point_of(const Hole& h);

// The hole at a point, only for points that are holes
Hole hole_at(int point);

// Length between two points in holes, crossing the centre gap counts 2
double point_distance(int a, int b);

// Length of a whole path in holes
double path_length(const Vec<int>& path);

// The way a step from one point to another runs
int step_way(int a, int b);

// Name of the row or lane of a point as the Python version writes it, like c, T plus, or c with a half for a lane
std::string line_name(int point);

// An empty set of points
Bitset no_points();

// The set that holds the given points
Bitset points_in(const Vec<int>& points);

// The gap points beside some holes where the hole on the other side of the gap is plugged too
Bitset gaps_beside(const Vec<int>& holes, const Bitset& plugged);

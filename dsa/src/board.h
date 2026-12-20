#pragma once

#include <string>

#include "ds/hash.h"
#include "ds/vec.h"

// The 830 point breadboard
// Rows a to e are the top half and rows f to j the bottom half, with the centre gap between e and f
// Each column half is one strip of 5 connected holes
// There are two power rails above row a and two below row j
// We assume the top and bottom rails are joined at the board edge, so all plus holes are VCC and all minus holes are GND
// The two rails next to the chips are minus and the two outer rails are plus, because most rail wires go to ground
// The printed red and blue lines on a real board do not matter, we only need the right voltage on each rail

const int COLUMNS = 63;

// Row indexes from top to bottom, the same order as the Python row list
enum Row { ROW_TP = 0, ROW_TM = 1, ROW_A = 2, ROW_E = 6, ROW_F = 7, ROW_J = 11, ROW_BM = 12, ROW_BP = 13 };
const int ROW_COUNT = 14;

// One hole, a row index and a column from 1 to 63
struct Hole {
    int row = 0;
    int col = 0;

    bool operator==(const Hole& o) const { return row == o.row && col == o.col; }
    bool operator!=(const Hole& o) const { return !(*this == o); }
    // Same order as Python compares row names and then columns
    bool operator<(const Hole& o) const;
};

// One strip, the column and t for top, b for bottom, or plus and minus for the rails at column 0
// The half letters sort in the same order as the Python strings
struct Strip {
    int col = 0;
    char half = 't';

    bool operator==(const Strip& o) const { return col == o.col && half == o.half; }
    bool operator!=(const Strip& o) const { return !(*this == o); }
    bool operator<(const Strip& o) const { return col != o.col ? col < o.col : half < o.half; }
};

template <>
struct Hash<Hole> {
    uint64_t operator()(const Hole& h) const { return hash_mix(static_cast<uint64_t>(h.row) * 1000 + h.col); }
};

template <>
struct Hash<Strip> {
    uint64_t operator()(const Strip& s) const {
        return hash_mix(static_cast<uint64_t>(s.col) * 256 + static_cast<unsigned char>(s.half));
    }
};

// Strips for the two rails, column 0 marks a rail
const Strip VCC_STRIP = {0, '+'};
const Strip GND_STRIP = {0, '-'};

// Place of a row when rows are sorted by their Python names, B plus, B minus, T plus, T minus, then a to j
int row_rank(int row);

// Height of a row, the centre gap counts as one extra step
int row_y(int row);

// True for rows a to e, and for rows f to j
bool is_top_row(int row);
bool is_bottom_row(int row);
bool is_rail_row(int row);

// The hole of a chip pin, pins 1 to 7 run along row f and pins 8 to 14 come back along row e
Hole pin_hole(int chip_col, int pin);

// The strip a hole belongs to
Strip strip_of(const Hole& h);

// True for the two rail strips
bool is_rail(const Strip& s);

// Every hole in a strip
Vec<Hole> strip_holes(const Strip& s);

// Manhattan distance between two holes, crossing the centre gap counts 2
int hole_distance(const Hole& a, const Hole& b);

// Name of a hole as printed on the board, like c12 or top plus rail 12
std::string hole_name(const Hole& h);

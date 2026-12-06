#include "src/board.h"

#include <stdexcept>

// Rank of each row when rows are compared by their Python names, B plus, B minus, T plus, T minus, then a to j
static int row_rank(int row) {
    if (row == ROW_BP) {
        return 0;
    }
    if (row == ROW_BM) {
        return 1;
    }
    if (row == ROW_TP) {
        return 2;
    }
    if (row == ROW_TM) {
        return 3;
    }
    return 4 + row - ROW_A;
}

bool Hole::operator<(const Hole& o) const {
    int ra = row_rank(row);
    int rb = row_rank(o.row);
    return ra != rb ? ra < rb : col < o.col;
}

int row_y(int row) {
    return row >= ROW_F ? row + 1 : row;
}

bool is_top_row(int row) {
    return row >= ROW_A && row <= ROW_E;
}

bool is_bottom_row(int row) {
    return row >= ROW_F && row <= ROW_J;
}

bool is_rail_row(int row) {
    return row == ROW_TP || row == ROW_TM || row == ROW_BP || row == ROW_BM;
}

Hole pin_hole(int chip_col, int pin) {
    if (pin >= 1 && pin <= 7) {
        return Hole{ROW_F, chip_col + pin - 1};
    }
    if (pin >= 8 && pin <= 14) {
        return Hole{ROW_E, chip_col + 14 - pin};
    }
    throw std::runtime_error("no pin " + std::to_string(pin) + " on a 14 pin chip");
}

Strip strip_of(const Hole& h) {
    if (is_top_row(h.row)) {
        return Strip{h.col, 't'};
    }
    if (is_bottom_row(h.row)) {
        return Strip{h.col, 'b'};
    }
    if (h.row == ROW_TP || h.row == ROW_BP) {
        return VCC_STRIP;
    }
    return GND_STRIP;
}

bool is_rail(const Strip& s) {
    return s.col == 0;
}

Vec<Hole> strip_holes(const Strip& s) {
    Vec<Hole> holes;
    if (s.half == 't') {
        for (int r = ROW_A; r <= ROW_E; r++) {
            holes.push(Hole{r, s.col});
        }
    } else if (s.half == 'b') {
        for (int r = ROW_F; r <= ROW_J; r++) {
            holes.push(Hole{r, s.col});
        }
    } else {
        int top = s.half == '+' ? ROW_TP : ROW_TM;
        int bottom = s.half == '+' ? ROW_BP : ROW_BM;
        for (int c = 1; c <= COLUMNS; c++) {
            holes.push(Hole{top, c});
        }
        for (int c = 1; c <= COLUMNS; c++) {
            holes.push(Hole{bottom, c});
        }
    }
    return holes;
}

int hole_distance(const Hole& a, const Hole& b) {
    int dy = row_y(a.row) - row_y(b.row);
    int dx = a.col - b.col;
    return (dy < 0 ? -dy : dy) + (dx < 0 ? -dx : dx);
}

std::string hole_name(const Hole& h) {
    if (is_rail_row(h.row)) {
        std::string side = h.row == ROW_TP || h.row == ROW_TM ? "top" : "bottom";
        std::string sign = h.row == ROW_TP || h.row == ROW_BP ? "plus" : "minus";
        return side + " " + sign + " rail " + std::to_string(h.col);
    }
    return std::string(1, static_cast<char>('a' + h.row - ROW_A)) + std::to_string(h.col);
}

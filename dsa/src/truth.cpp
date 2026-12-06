#include "src/truth.h"

#include "ds/bitset.h"

uint64_t full_mask(int n) {
    int rows = 1 << n;
    // Six inputs fill all 64 bits, and shifting a 64 bit word by 64 is undefined, so give every bit directly
    if (rows >= 64) {
        return ~uint64_t(0);
    }
    return (uint64_t(1) << rows) - 1;
}

uint64_t var_mask(int i, int n) {
    uint64_t mask = 0;
    for (int row = 0; row < (1 << n); row++) {
        if ((row >> (n - 1 - i)) & 1) {
            mask |= uint64_t(1) << row;
        }
    }
    return mask;
}

uint64_t mask_from_rows(const Vec<int>& rows) {
    uint64_t mask = 0;
    for (int row : rows) {
        mask |= uint64_t(1) << row;
    }
    return mask;
}

Vec<int> rows_of(uint64_t mask) {
    Vec<int> rows;
    for (int row = 0; mask != 0; row++) {
        if (mask & 1) {
            rows.push(row);
        }
        mask >>= 1;
    }
    return rows;
}

int popcount(uint64_t mask) {
    return popcount64(mask);
}

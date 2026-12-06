#include "src/truth.h"

// Shift in 64 bits because 1 shifted by 32 does not fit in 32 bits
uint32_t full_mask(int n) {
    uint64_t rows = uint64_t(1) << n;
    return static_cast<uint32_t>((uint64_t(1) << rows) - 1);
}

uint32_t var_mask(int i, int n) {
    uint32_t mask = 0;
    for (int row = 0; row < (1 << n); row++) {
        if ((row >> (n - 1 - i)) & 1) {
            mask |= uint32_t(1) << row;
        }
    }
    return mask;
}

uint32_t mask_from_rows(const Vec<int>& rows) {
    uint32_t mask = 0;
    for (int row : rows) {
        mask |= uint32_t(1) << row;
    }
    return mask;
}

Vec<int> rows_of(uint32_t mask) {
    Vec<int> rows;
    for (int row = 0; mask != 0; row++) {
        if (mask & 1) {
            rows.push(row);
        }
        mask >>= 1;
    }
    return rows;
}

int popcount(uint32_t mask) {
    int count = 0;
    while (mask != 0) {
        mask &= mask - 1;
        count++;
    }
    return count;
}

#pragma once

#include <cstdint>

#include "ds/vec.h"

// A truth table is one 64 bit word, bit r is the output on input row r
// Six inputs give 64 rows, so one word holds the table of every circuit we accept
// In row r input i has the value of bit n minus 1 minus i, so input 0 is the most significant bit

// Mask with a 1 on every row of an n input table
uint64_t full_mask(int n);

// Mask of the rows where input i is 1
uint64_t var_mask(int i, int n);

// Mask with a 1 on each listed row
uint64_t mask_from_rows(const Vec<int>& rows);

// List the rows where the mask has a 1
Vec<int> rows_of(uint64_t mask);

// Count the 1 bits in a mask
int popcount(uint64_t mask);

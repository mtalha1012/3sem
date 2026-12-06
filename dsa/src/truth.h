#pragma once

#include <cstdint>

#include "ds/vec.h"

// A truth table is one 32 bit word, bit r is the output on input row r
// In row r input i has the value of bit n minus 1 minus i, so input 0 is the most significant bit

// Mask with a 1 on every row of an n input table
uint32_t full_mask(int n);

// Mask of the rows where input i is 1
uint32_t var_mask(int i, int n);

// Mask with a 1 on each listed row
uint32_t mask_from_rows(const Vec<int>& rows);

// List the rows where the mask has a 1
Vec<int> rows_of(uint32_t mask);

// Count the 1 bits in a mask
int popcount(uint32_t mask);

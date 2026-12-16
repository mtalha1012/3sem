from functools import lru_cache
from typing import Iterable

# A truth table is one integer, bit r is the output on input row r
# In row r input i has the value of bit n minus 1 minus i, so input 0 is the most significant bit


# Mask with a 1 on every row of an n input table
def full_mask(n: int) -> int:
    return (1 << (1 << n)) - 1


# Mask of the rows where input i is 1, remembered because the search asks again and again
@lru_cache(maxsize=None)
def var_mask(i: int, n: int) -> int:
    mask = 0
    for row in range(1 << n):
        if (row >> (n - 1 - i)) & 1:
            mask |= 1 << row
    return mask


# Mask with a 1 on each listed row
def mask_from_rows(rows: Iterable[int]) -> int:
    mask = 0
    for row in rows:
        mask |= 1 << row
    return mask


# List the rows where the mask has a 1
def rows_of(mask: int) -> list[int]:
    rows = []
    row = 0
    while mask:
        if mask & 1:
            rows.append(row)
        mask >>= 1
        row += 1
    return rows


# Count the 1 bits in a mask
def popcount(mask: int) -> int:
    return bin(mask).count("1")

# The 830 point breadboard
# Rows a to e are the top half and rows f to j the bottom half, with the centre gap between e and f
# Each column half is one strip of 5 connected holes
# There are two power rails above row a and two below row j
# We assume the top and bottom rails are joined at the board edge, so all plus holes are VCC and all minus holes are GND
# The two rails next to the chips are minus and the two outer rails are plus, because most rail wires go to ground
# The printed red and blue lines on a real board do not matter, we only need the right voltage on each rail

from functools import lru_cache

Hole = tuple[str, int]
Strip = tuple[int, str]

COLUMNS = 63
TOP_ROWS = "abcde"
BOTTOM_ROWS = "fghij"
RAIL_ROWS = ("T+", "T-", "B+", "B-")

# Strips for the two rails, column 0 marks a rail
VCC_STRIP: Strip = (0, "+")
GND_STRIP: Strip = (0, "-")

# Height of each row, the centre gap counts as one extra step, rails are listed outer rail first
ROW_Y = {"T+": 0, "T-": 1, "B-": 13, "B+": 14}
for _i, _r in enumerate(TOP_ROWS):
    ROW_Y[_r] = 2 + _i
for _i, _r in enumerate(BOTTOM_ROWS):
    ROW_Y[_r] = 8 + _i

# Rows in order from top to bottom, used by the router
ROWS_IN_ORDER = sorted(ROW_Y, key=lambda r: ROW_Y[r])

# Height of the lane under each row, a wire can run along a lane between two rows of holes
LANE_Y = {f"{r}.5": (ROW_Y[r] + ROW_Y[n]) / 2 for r, n in zip(ROWS_IN_ORDER, ROWS_IN_ORDER[1:])}

# A wire may also run half a step outside the two outer rails, like any other lane
TOP_LANE = "top.5"
LANE_Y[TOP_LANE] = ROW_Y[ROWS_IN_ORDER[0]] - 0.5
LANE_Y[f"{ROWS_IN_ORDER[-1]}.5"] = ROW_Y[ROWS_IN_ORDER[-1]] + 0.5

# Every row and lane from top to bottom, this is the grid the wires are routed on
LATTICE_ROWS = [TOP_LANE]
for _r in ROWS_IN_ORDER:
    LATTICE_ROWS.append(_r)
    if f"{_r}.5" in LANE_Y:
        LATTICE_ROWS.append(f"{_r}.5")
LATTICE_INDEX = {r: i for i, r in enumerate(LATTICE_ROWS)}


# Height of every row and lane in one table, so a lookup is a single step
HEIGHT = {**LANE_Y, **ROW_Y}


# Height of a row or of a lane
def row_y(row: str) -> float:
    return HEIGHT[row]


# The hole of a chip pin, pins 1 to 7 run along row f and pins 8 to 14 come back along row e
def pin_hole(chip_col: int, pin: int) -> Hole:
    if 1 <= pin <= 7:
        return ("f", chip_col + pin - 1)
    if 8 <= pin <= 14:
        return ("e", chip_col + 14 - pin)
    raise ValueError(f"no pin {pin} on a 14 pin chip")


# The strip a hole belongs to
def strip_of(h: Hole) -> Strip:
    row, col = h
    if row in TOP_ROWS:
        return (col, "top")
    if row in BOTTOM_ROWS:
        return (col, "bottom")
    if row in ("T+", "B+"):
        return VCC_STRIP
    if row in ("T-", "B-"):
        return GND_STRIP
    raise ValueError(f"unknown row {row}")


# True for the two rail strips
def is_rail(s: Strip) -> bool:
    return s[0] == 0


# Every hole in a strip, the answer never changes so it is kept
@lru_cache(maxsize=None)
def strip_holes(s: Strip) -> tuple[Hole, ...]:
    col, half = s
    if half == "top":
        return tuple((r, col) for r in TOP_ROWS)
    if half == "bottom":
        return tuple((r, col) for r in BOTTOM_ROWS)
    rows = ("T+", "B+") if half == "+" else ("T-", "B-")
    return tuple((r, c) for r in rows for c in range(1, COLUMNS + 1))


# Manhattan distance between two holes, crossing the centre gap counts 2
def hole_distance(a: Hole, b: Hole) -> float:
    return abs(HEIGHT[a[0]] - HEIGHT[b[0]]) + abs(a[1] - b[1])


# Name of a hole as printed on the board, like c12 or top plus rail 12
def hole_name(h: Hole) -> str:
    row, col = h
    if row in RAIL_ROWS:
        side = "top" if row[0] == "T" else "bottom"
        sign = "plus" if row[1] == "+" else "minus"
        return f"{side} {sign} rail {col}"
    return f"{row}{col}"

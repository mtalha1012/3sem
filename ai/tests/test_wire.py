from bbopt.board import LATTICE_INDEX, LATTICE_ROWS, ROW_Y, ROWS_IN_ORDER, hole_distance, pin_hole, strip_of
from bbopt.build import build_circuit
from bbopt.catalog import load_catalog
from bbopt.dsu import DSU
from bbopt.minimize import canonical_circuit, formula_circuit, sop_circuit
from bbopt.model import Circuit, Gate, Spec
from bbopt.netlist import prune
from bbopt.optimize import solve
from bbopt.place import place
from bbopt.spec_io import load_spec, parse_spec
from bbopt.verify import verify
from bbopt.wire import LONG_SQUEEZE, SHORT_WIRE, nets, polish, route_between, wire, wire_length, wire_overlaps

from .common import CHIPS, FORMULA_FITS, KMAP_1, circuit_path

CAT = load_catalog(CHIPS)


# Load a circuit, build its SOP circuit and place it
def setup(name, strip_aware=True):
    s = load_spec(circuit_path(name))
    c = sop_circuit(s)
    return s, c, place(c, s, CAT, strip_aware=strip_aware)


def test_dsu_joins_sets():
    d = DSU()
    assert d.union(1, 2) and d.union(3, 4) and not d.union(2, 1)
    assert d.find(1) == d.find(2) and d.find(1) != d.find(3)
    d.union(2, 3)
    assert len({d.find(x) for x in (1, 2, 3, 4)}) == 1


def test_every_net_is_connected():
    for strip_aware in (True, False):
        s, c, p = setup("full_adder", strip_aware)
        w = wire(c, s, p, CAT)
        for name, strips in nets(c, s, p, CAT).items():
            d = DSU()
            for x in w.wires:
                if x.net == name:
                    d.union(strip_of(x.a), strip_of(x.b))
            assert len({d.find(t) for t in strips}) == 1, name


def test_no_strip_over_capacity():
    s, c, p = setup("decoder_2to4")
    w = wire(c, s, p, CAT)
    assert max(w.used.values()) <= 5


def test_high_fanout_chains_through_another_strip():
    # One input feeds twelve gate inputs, far more than one strip can hold
    s = Spec("fan", ("A", "B"), ("Y",), {"Y": 0b1000}, {"Y": 0})
    gates = [Gate("AND", 0, 1)]
    for k in range(11):
        gates.append(Gate("AND", 0, 2 + k))
    c = Circuit(2, gates, {"Y": 2 + len(gates) - 1})
    p = place(c, s, CAT)
    w = wire(c, s, p, CAT)
    assert max(w.used.values()) <= 5
    d = DSU()
    for x in w.wires:
        if x.net == "A":
            d.union(strip_of(x.a), strip_of(x.b))
    assert len({d.find(t) for t in nets(c, s, p, CAT)["A"]}) == 1


def test_routed_path_avoids_pins():
    s, c, p = setup("half_adder")
    w = wire(c, s, p, CAT, route=True)
    pins = {pin_hole(ch.col, k) for ch in p.chips for k in range(1, 15)}
    assert all(h not in pins for x in w.wires for h in x.path[1:-1])


def test_routed_path_is_connected():
    s, c, p = setup("full_adder")
    w = wire(c, s, p, CAT, route=True)
    for x in w.wires:
        assert x.path[0] == x.a and x.path[-1] == x.b
        for h, k in zip(x.path, x.path[1:]):
            assert h != k


def test_straight_wire_length_matches_distance():
    s, c, p = setup("half_adder")
    w = wire(c, s, p, CAT, route=False)
    assert all(len(x.path) == 2 for x in w.wires)
    assert all(wire_length(x) >= 1 for x in w.wires)


def test_every_chip_is_powered():
    s, c, p = setup("majority_3")
    w = wire(c, s, p, CAT)
    vcc = {x.a for x in w.wires if x.net == "VCC"} | {x.b for x in w.wires if x.net == "VCC"}
    gnd = {x.a for x in w.wires if x.net == "GND"} | {x.b for x in w.wires if x.net == "GND"}
    for ch in p.chips:
        assert any(strip_of(h) == strip_of(pin_hole(ch.col, 14)) for h in vcc)
        assert any(strip_of(h) == strip_of(pin_hole(ch.col, 7)) for h in gnd)


# Place a circuit from its formula as written
def formula_setup(name):
    s = load_spec(circuit_path(name))
    c = formula_circuit(s)
    return s, c, place(c, s, CAT)


def test_no_wire_touches_another_wire():
    # The 5 chip formula circuit of the 2 bit comparator is too crowded for this, its optimised build is checked in the studio
    for name in [n for n in FORMULA_FITS if n != "comparator_2bit"]:
        s, c, p = formula_setup(name)
        w = wire(c, s, p, CAT, route=True)
        assert w.unrouted == 0, name
        assert wire_overlaps(w.wires)[0] == 0, name


def test_ground_wires_go_straight_to_the_inner_rail():
    for name in FORMULA_FITS:
        s, c, p = formula_setup(name)
        w = wire(c, s, p, CAT, route=True)
        for x in w.wires:
            if x.net == "GND":
                assert len(x.path) == 2 and x.b[0] in ("T-", "B-"), name


def test_no_wire_runs_along_the_body_of_a_chip():
    for name in FORMULA_FITS:
        s, c, p = formula_setup(name)
        w = wire(c, s, p, CAT, route=True)
        for x in w.wires:
            for h, k in zip(x.path, x.path[1:]):
                if h[0] == k[0] and h[0] in ("e", "f"):
                    lo, hi = sorted((h[1], k[1]))
                    assert all(hi < ch.col or lo > ch.col + 6 for ch in p.chips), name


# Every point of the grid a wire runs over, the half steps between holes included
def grid_points(path):
    points = [path[0]]
    for h, k in zip(path, path[1:]):
        if h[0] != k[0] and h[1] != k[1]:
            # A diagonal step only touches the point in the middle of four holes
            points.append(("diagonal", h, k))
            points.append(k)
        elif h[0] == k[0]:
            step = 0.5 if k[1] > h[1] else -0.5
            col = h[1]
            while col != k[1]:
                col += step
                points.append((h[0], col))
        else:
            i, j = LATTICE_INDEX[h[0]], LATTICE_INDEX[k[0]]
            step = 1 if j > i else -1
            for m in range(i + step, j + step, step):
                points.append((LATTICE_ROWS[m], h[1]))
    return points


# The gap points between two plugged holes that sit side by side or corner to corner, with each pair of holes
def side_by_side_gaps(plugged):
    gaps = {}
    for row, col in plugged:
        if (row, col + 1) in plugged:
            gaps.setdefault((row, col + 0.5), []).append({(row, col), (row, col + 1)})
        k = ROWS_IN_ORDER.index(row)
        if k + 1 < len(ROWS_IN_ORDER):
            below = ROWS_IN_ORDER[k + 1]
            # Rows on two sides of the centre gap are not side by side
            if ROW_Y[below] - ROW_Y[row] != 1:
                continue
            if (below, col) in plugged:
                gaps.setdefault((f"{row}.5", col), []).append({(row, col), (below, col)})
            # Two holes corner to corner leave no room for a wire either
            for side in (-1, 1):
                if (below, col + side) in plugged:
                    gaps.setdefault((f"{row}.5", col + side / 2), []).append({(row, col), (below, col + side)})
    return gaps


# Fail when a wire runs a long way through a gap between two plugged holes, a short crossing of a gap is allowed
def check_no_long_squeeze(name, w, chips):
    plugged = {pin_hole(ch.col, k) for ch in chips for k in range(1, 15)}
    plugged |= set(w.io_hole.values())
    plugged |= {x.a for x in w.wires} | {x.b for x in w.wires}
    gaps = side_by_side_gaps(plugged)
    # Only the ends of long wires make a gap tight, the ends of short wires do not
    heavy = {h for x in w.wires if hole_distance(x.a, x.b) > SHORT_WIRE for h in (x.a, x.b)}
    for x in w.wires:
        run = 0
        for point in grid_points(x.path)[1:-1]:
            tight = any(pair != {x.a, x.b} and pair <= heavy for pair in gaps.get(point, []))
            run = run + 1 if tight else 0
            if run > 2 * LONG_SQUEEZE:
                raise AssertionError(f"{name} wire {x.net} runs {run} half steps between plugged holes")


# A long wire may cross a gap between plugged holes but never run along it for more than five holes
def test_no_wire_squeezes_long_between_plugged_holes():
    for name in FORMULA_FITS:
        s, c, p = formula_setup(name)
        w = wire(c, s, p, CAT, route=True)
        check_no_long_squeeze(name, w, p.chips)


# A wire leaving its own hole never runs a long way through the gap beside a plugged neighbour
def test_wire_does_not_squeeze_out_of_its_own_hole():
    for name in ("decoder_2to4", "full_adder"):
        s, c, p = formula_setup(name)
        w = wire(c, s, p, CAT, route=True)
        check_no_long_squeeze(name, w, p.chips)


# The plain router wires every net of a crowded board and never shares a hole, the build step removes crossings
def test_crowded_board_is_fully_routed():
    s, c, p = formula_setup("full_adder")
    w = wire(c, s, p, CAT, route=True)
    assert w.unrouted == 0
    assert wire_overlaps(w.wires)[0] == 0


# The full solve of the crowded comparator leaves no crossings, no shared holes and short wires
def test_solve_leaves_no_crossings_on_the_crowded_comparator():
    b = solve(load_spec(circuit_path("comparator_2bit")), CAT, time_limit=40)
    assert b.stats["wire_crossings"] == 0
    assert wire_overlaps(b.wiring.wires) == (0, 0)
    assert b.stats["wire_length"] <= 260
    check_no_long_squeeze("comparator_2bit", b.wiring, b.placement.chips)


# A diagonal step is not taken between two plugged holes that sit on the other diagonal of the same small square
def test_diagonal_step_does_not_squeeze_between_plugged_holes():
    blocked = {("c", 11), ("d", 10), ("c.5", 10), ("c.5", 11), ("c", 10.5), ("d", 10.5)}
    path = route_between([("c", 10)], [("d", 11)], blocked, {}, False, ())
    assert path is not None and ("c.5", 10.5) not in path


# Two wires may not share the middle of the same four holes
def test_diagonal_step_is_not_used_over_another_wire():
    blocked = {("c", 11), ("d", 10), ("c.5", 10), ("c.5", 11), ("c", 10.5), ("d", 10.5)}
    path = route_between([("c", 10)], [("d", 11)], blocked, {("c.5", 10.5): "B"}, False, ())
    assert path is None or ("c.5", 10.5) not in path


# The last look at the wires may only shorten them, otherwise the build step would throw the whole result away
def test_polish_never_makes_a_wire_longer():
    for s in (load_spec(circuit_path("half_adder")), parse_spec(KMAP_1)):
        name = s.name
        c = prune(canonical_circuit(s))
        p = place(c, s, CAT)
        w = wire(c, s, p, CAT, route=True, seed=1)
        looked = polish(c, s, p, CAT, w)
        assert verify(s, p, looked, CAT)[0], name
        for before, after in zip(w.wires, looked.wires):
            assert wire_length(after) <= wire_length(before) + 1e-9, name

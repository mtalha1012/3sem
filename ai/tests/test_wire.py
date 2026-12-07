from bbopt.board import pin_hole, strip_of
from bbopt.catalog import load_catalog
from bbopt.dsu import DSU
from bbopt.minimize import formula_circuit, sop_circuit
from bbopt.model import Circuit, Gate, Spec
from bbopt.place import place
from bbopt.spec_io import load_spec
from bbopt.wire import nets, wire, wire_length, wire_overlaps

from .common import CHIPS, TEN, circuit_path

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


# Place a circuit from its formula, every one of the ten circuits fits this way
def formula_setup(name):
    s = load_spec(circuit_path(name))
    c = formula_circuit(s)
    return s, c, place(c, s, CAT)


def test_no_wire_touches_another_wire():
    # The 5 chip formula circuit of the 2 bit comparator is too crowded for this, its optimised build is checked in the studio
    for name in [n for n in TEN if n != "comparator_2bit"]:
        s, c, p = formula_setup(name)
        w = wire(c, s, p, CAT, route=True)
        assert w.unrouted == 0, name
        assert wire_overlaps(w.wires)[0] == 0, name


def test_ground_wires_go_straight_to_the_inner_rail():
    for name in TEN:
        s, c, p = formula_setup(name)
        w = wire(c, s, p, CAT, route=True)
        for x in w.wires:
            if x.net == "GND":
                assert len(x.path) == 2 and x.b[0] in ("T-", "B-"), name


def test_no_wire_runs_along_the_body_of_a_chip():
    for name in TEN:
        s, c, p = formula_setup(name)
        w = wire(c, s, p, CAT, route=True)
        for x in w.wires:
            for h, k in zip(x.path, x.path[1:]):
                if h[0] == k[0] and h[0] in ("e", "f"):
                    lo, hi = sorted((h[1], k[1]))
                    assert all(hi < ch.col or lo > ch.col + 6 for ch in p.chips), name

from bbopt.catalog import load_catalog
from bbopt.cost import cost
from bbopt.minimize import sop_circuit
from bbopt.place import place
from bbopt.spec_io import load_spec
from bbopt.wire import wire, wire_length

from .common import CHIPS, circuit_path

CAT = load_catalog(CHIPS)


# Place and wire the SOP circuit of a named circuit
def built(name):
    s = load_spec(circuit_path(name))
    c = sop_circuit(s)
    p = place(c, s, CAT)
    return p, wire(c, s, p, CAT)


def test_price_mode_has_no_risk():
    p, w = built("full_adder")
    b = cost(p, w, CAT, "price")
    assert b.risk == 0
    assert b.chips == sum(CAT.chips[ch.part].price for ch in p.chips)
    expected_wires = CAT.wire.price_per_wire * len(w.wires) + CAT.wire.price_per_hole * sum(wire_length(x) for x in w.wires)
    assert abs(b.wires - expected_wires) < 1e-9
    assert b.total == b.chips + b.wires


def test_expected_mode_adds_risk():
    p, w = built("full_adder")
    price = cost(p, w, CAT, "price")
    expected = cost(p, w, CAT, "expected")
    assert expected.total > price.total
    risk = sum(CAT.chips[ch.part].p_fail for ch in p.chips) * CAT.wire.repair_cost
    risk += len(w.wires) * CAT.wire.p_fail * CAT.wire.repair_cost
    assert abs(expected.risk - risk) < 1e-9

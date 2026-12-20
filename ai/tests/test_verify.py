import pytest

from bbopt.board import pin_hole
from bbopt.catalog import load_catalog
from bbopt.minimize import sop_circuit
from bbopt.model import Circuit, Gate, Spec
from bbopt.netlist import Builder
from bbopt.place import BoardFullError, place
from bbopt.spec_io import load_spec
from bbopt.verify import verify
from bbopt.wire import Wire, wire

from .common import CHIPS, TEN, circuit_path

CAT = load_catalog(CHIPS)

# The SOP circuits of these two need eight chips, more than one board holds
TOO_BIG_FOR_SOP = {"comparator_2bit", "parity_even_4", "gray_to_binary"}


# Load a circuit, build its SOP circuit and place it
def setup(name, strip_aware=True):
    s = load_spec(circuit_path(name))
    c = sop_circuit(s)
    return s, c, place(c, s, CAT, strip_aware=strip_aware)


def test_every_circuit_that_fits_verifies():
    for name in TEN:
        if name in TOO_BIG_FOR_SOP:
            continue
        for strip_aware in (True, False):
            s, c, p = setup(name, strip_aware)
            ok, problems = verify(s, p, wire(c, s, p, CAT), CAT)
            assert ok, (name, problems)


def test_sop_too_big_for_one_board():
    for name in TOO_BIG_FOR_SOP:
        with pytest.raises(BoardFullError):
            setup(name)


def test_xor_parity_verifies():
    s = load_spec(circuit_path("parity_even_4"))
    b = Builder(4)
    c = b.circuit({"P": b.gate("XOR", b.gate("XOR", 0, 1), b.gate("XOR", 2, 3))})
    p = place(c, s, CAT)
    assert len(p.chips) == 1
    assert verify(s, p, wire(c, s, p, CAT), CAT)[0]


def test_missing_wire_is_caught():
    s, c, p = setup("full_adder")
    w = wire(c, s, p, CAT)
    first_signal_wire = next(x for x in w.wires if x.net not in ("VCC", "GND"))
    w.wires.remove(first_signal_wire)
    assert verify(s, p, w, CAT)[0] is False


def test_missing_power_is_caught():
    s, c, p = setup("half_adder")
    w = wire(c, s, p, CAT)
    w.wires.remove(next(x for x in w.wires if x.net == "VCC"))
    ok, problems = verify(s, p, w, CAT)
    assert not ok and any("VCC" in text for text in problems)


def test_short_is_caught():
    s, c, p = setup("half_adder")
    w = wire(c, s, p, CAT)
    outs = []
    for gi, (ci, si) in sorted(p.slot_of.items()):
        slot = CAT.chips[p.chips[ci].part].slots[si]
        outs.append(pin_hole(p.chips[ci].col, slot.output))
    # Use another hole in the same strip as each output pin
    a, b = [("i" if h[0] == "f" else "b", h[1]) for h in outs[:2]]
    w.wires.append(Wire(a, b, [a, b], "bad"))
    ok, problems = verify(s, p, w, CAT)
    assert not ok and any("short" in text for text in problems)


def test_verify_ignores_dont_cares():
    s = Spec("dc", ("A", "B"), ("Y",), {"Y": 0b1000}, {"Y": 0b0110})
    b = Builder(2)
    c = b.circuit({"Y": b.gate("OR", 0, 1)})
    p = place(c, s, CAT)
    assert verify(s, p, wire(c, s, p, CAT), CAT)[0]
    strict = Spec("dc", ("A", "B"), ("Y",), {"Y": 0b1000}, {"Y": 0})
    assert not verify(strict, p, wire(c, strict, p, CAT), CAT)[0]


def test_constant_and_wire_outputs_verify():
    s = Spec("odd", ("A", "B"), ("Z", "O", "Y"), {"Z": 0, "O": 0b1111, "Y": 0b1100}, {"Z": 0, "O": 0, "Y": 0})
    c = Circuit(2, [], {"Z": -1, "O": -2, "Y": 0})
    for strip_aware in (True, False):
        p = place(c, s, CAT, strip_aware=strip_aware)
        ok, problems = verify(s, p, wire(c, s, p, CAT), CAT)
        assert ok, problems


def test_morphed_not_gates_verify():
    s = Spec("t", ("A", "B"), ("Y",), {"Y": 0b0111}, {"Y": 0})
    c = Circuit(2, [Gate("XOR", 0, 1), Gate("NOT", 0, None), Gate("AND", 0, 1), Gate("NOT", 4, None)], {"Y": 5})
    p = place(c, s, CAT, morph=True)
    assert p.morphed
    assert verify(s, p, wire(c, s, p, CAT), CAT)[0]

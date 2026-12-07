import pytest

from bbopt.board import hole_distance, pin_hole, strip_of
from bbopt.catalog import load_catalog
from bbopt.minimize import sop_circuit
from bbopt.model import Circuit, Gate, Spec
from bbopt.place import BoardFullError, board_capacity, place
from bbopt.spec_io import load_spec

from .common import CHIPS, circuit_path

CAT = load_catalog(CHIPS)
SPEC2 = Spec("two", ("A", "B"), ("Y",), {"Y": 0b0110}, {"Y": 0})


def test_pin_holes_follow_the_chip():
    assert pin_hole(10, 1) == ("f", 10)
    assert pin_hole(10, 7) == ("f", 16)
    assert pin_hole(10, 8) == ("e", 16)
    assert pin_hole(10, 14) == ("e", 10)
    assert strip_of(pin_hole(10, 14)) == (10, "top")


def test_centre_gap_counts_two():
    assert hole_distance(("e", 5), ("f", 5)) == 2
    assert hole_distance(("a", 1), ("a", 4)) == 3


def test_every_gate_gets_its_own_slot():
    s = load_spec(circuit_path("full_adder"))
    c = sop_circuit(s)
    p = place(c, s, CAT)
    assert len(p.slot_of) == len(c.gates)
    assert len(set(p.slot_of.values())) == len(c.gates)


def test_slots_match_gate_kinds():
    s = load_spec(circuit_path("kmap_2"))
    c = sop_circuit(s)
    p = place(c, s, CAT, morph=False)
    for gi, (ci, _) in p.slot_of.items():
        assert CAT.chips[p.chips[ci].part].kind == c.gates[gi].kind


def test_morph_saves_a_chip():
    c = Circuit(2, [Gate("NAND", 0, 1), Gate("NAND", 0, 2), Gate("NAND", 1, 3), Gate("NOT", 4, None)], {"Y": 5})
    with_morph = place(c, SPEC2, CAT, morph=True)
    assert len(with_morph.chips) == 1 and with_morph.morphed == {3}
    assert len(place(c, SPEC2, CAT, morph=False).chips) == 2


def test_chips_do_not_overlap():
    s = load_spec(circuit_path("full_adder"))
    p = place(sop_circuit(s), s, CAT)
    cols = sorted(ch.col for ch in p.chips)
    assert len(cols) == 6
    assert all(b - a >= 8 for a, b in zip(cols, cols[1:]))
    assert cols[0] > s.n and cols[-1] + 6 < 63 - len(s.outputs) + 1


def test_board_full_reports_error():
    c = Circuit(2, [Gate("AND", 0, 1)] * 40, {"Y": 2})
    with pytest.raises(BoardFullError, match="chips"):
        place(c, SPEC2, CAT)


def test_capacity_shrinks_with_more_pins():
    assert board_capacity(SPEC2) == 6
    assert board_capacity(load_spec(circuit_path("comparator_2bit"))) == 6


def test_strip_aware_plugs_io_into_pin_strips():
    s = load_spec(circuit_path("half_adder"))
    b = sop_circuit(s)
    p = place(b, s, CAT, strip_aware=True)
    chip_strips = {strip_of(pin_hole(ch.col, k)) for ch in p.chips for k in range(1, 15)}
    assert all(p.io_strip[name] in chip_strips for name in s.inputs + s.outputs)
    plain = place(b, s, CAT, strip_aware=False)
    assert all(plain.io_strip[name] not in chip_strips for name in s.inputs + s.outputs)


def test_output_equal_to_input_shares_the_switch_strip():
    s = Spec("wire", ("A",), ("Y",), {"Y": 0b10}, {"Y": 0})
    p = place(Circuit(1, [], {"Y": 0}), s, CAT, strip_aware=True)
    assert p.chips == [] and p.io_strip["Y"] == p.io_strip["A"]


def test_search_records_stats():
    s = load_spec(circuit_path("full_adder"))
    stats = {}
    place(sop_circuit(s), s, CAT, stats=stats)
    assert stats["nodes"] >= 1 and stats["backtracks"] >= 0

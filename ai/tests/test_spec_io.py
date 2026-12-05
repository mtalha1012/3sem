import pytest

from bbopt.spec_io import load_spec, parse_expr, parse_spec

from .common import CIRCUITS, circuit_path


def test_load_full_adder():
    s = load_spec(circuit_path("full_adder"))
    assert s.inputs == ("A", "B", "Cin") and s.n == 3
    assert s.on["S"] == 0x96 and s.on["Cout"] == 0xE8


def test_expr_matches_minterms():
    assert parse_expr("A ^ B ^ Cin", ("A", "B", "Cin")) == 0x96
    assert parse_expr("!(A & B)", ("A", "B")) == 0b0111


def test_expr_precedence():
    names = ("A", "B", "C")
    assert parse_expr("A | B & C", names) == parse_expr("A | (B & C)", names)
    assert parse_expr("A ^ B & C", names) == parse_expr("A ^ (B & C)", names)
    assert parse_expr("A | B ^ C", names) == parse_expr("A | (B ^ C)", names)
    assert parse_expr("!A & B", names) == parse_expr("(!A) & B", names)


def test_expr_constants():
    assert parse_expr("0", ("A",)) == 0
    assert parse_expr("1", ("A",)) == 0b11


def test_bad_expr_raises():
    with pytest.raises(ValueError):
        parse_expr("A & ", ("A", "B"))
    with pytest.raises(ValueError):
        parse_expr("A & Q", ("A", "B"))


def test_all_ten_circuits_load():
    files = list(CIRCUITS.glob("*.txt"))
    assert len(files) == 10
    for p in files:
        s = load_spec(p)
        assert 1 <= s.n <= 5 and 1 <= len(s.outputs) <= 4


def test_dont_cares_are_read():
    s = load_spec(circuit_path("kmap_1"))
    assert s.dc["F"] == 0b100101
    assert s.on["F"] & s.dc["F"] == 0


def test_bad_line_names_the_line():
    text = "name x\ninputs A B\noutputs Y\nminterms Y 1 9\n"
    with pytest.raises(ValueError, match="line 4"):
        parse_spec(text)


def test_output_without_definition_is_an_error():
    text = "name x\ninputs A B\noutputs Y Z\nminterms Y 1\n"
    with pytest.raises(ValueError, match="Z"):
        parse_spec(text)

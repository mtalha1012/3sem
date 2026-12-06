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


def test_six_inputs_and_eight_outputs_are_allowed():
    text = "name wide\ninputs A B C D E F\noutputs " + " ".join(f"Y{k}" for k in range(8)) + "\n"
    text += "".join(f"expr Y{k} = A ^ F\n" for k in range(8))
    s = parse_spec(text)
    assert s.n == 6 and len(s.outputs) == 8
    assert s.on["Y0"] == sum(1 << r for r in range(64) if (r >> 5 & 1) ^ (r & 1))


def test_seven_inputs_or_nine_outputs_are_refused():
    with pytest.raises(ValueError, match="1 to 6 inputs"):
        parse_spec("name x\ninputs A B C D E F G\noutputs Y\nexpr Y = A\n")
    nine = " ".join(f"Y{k}" for k in range(9))
    with pytest.raises(ValueError, match="1 to 8 outputs"):
        parse_spec(f"name x\ninputs A\noutputs {nine}\n")

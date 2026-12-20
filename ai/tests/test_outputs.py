import xml.etree.ElementTree as ET

from bbopt.build import build_circuit, write_stats
from bbopt.catalog import load_catalog
from bbopt.guide import write_guide
from bbopt.minimize import sop_circuit
from bbopt.model import CONST0, Circuit, Spec
from bbopt.spec_io import load_spec, parse_spec
from bbopt.svg import write_svg
from bbopt.wire import nets

from .common import CHIPS, TEN, circuit_path

CAT = load_catalog(CHIPS)
SVG = "{http://www.w3.org/2000/svg}"


def test_constant_output(tmp_path):
    s = parse_spec("name const\ninputs A B\noutputs Z Y\nminterms Z\nexpr Y = A & B\n")
    c = sop_circuit(s)
    assert c.outputs["Z"] == CONST0
    for strip_aware in (True, False):
        b = build_circuit(c, s, CAT, strip_aware=strip_aware)
        assert b.verified, b.problems
        assert b.placement.io_strip["Z"] in nets(b.circuit, s, b.placement, CAT)["GND"]


def test_output_is_input(tmp_path):
    s = Spec("wire", ("A", "B"), ("Y",), {"Y": 0b1100}, {"Y": 0})
    c = Circuit(2, [], {"Y": 0})
    b = build_circuit(c, s, CAT, strip_aware=True)
    assert b.verified and len(b.placement.chips) == 0
    assert len(b.wiring.wires) == 0
    plain = build_circuit(c, s, CAT, strip_aware=False)
    assert plain.verified and len(plain.wiring.wires) == 1


def test_svg_is_well_formed(tmp_path):
    s = load_spec(circuit_path("full_adder"))
    b = build_circuit(sop_circuit(s), s, CAT)
    write_svg(b, tmp_path / "board.svg")
    root = ET.parse(tmp_path / "board.svg").getroot()
    assert root.tag == SVG + "svg"
    assert len(root.findall(f".//{SVG}rect")) == len(b.placement.chips)
    assert len(root.findall(f".//{SVG}polyline")) == len(b.wiring.wires)


def test_guide_lists_every_wire(tmp_path):
    s = load_spec(circuit_path("majority_3"))
    b = build_circuit(sop_circuit(s), s, CAT)
    write_guide(b, tmp_path / "guide.txt")
    text = (tmp_path / "guide.txt").read_text()
    assert text.count("wire (") == len(b.wiring.wires)
    assert text.count("Chip ") == len(b.placement.chips)
    assert "Switch A" in text and "LED M" in text


def test_stats_has_the_keys(tmp_path):
    s = load_spec(circuit_path("half_adder"))
    b = build_circuit(sop_circuit(s), s, CAT)
    write_stats(b, tmp_path / "stats.txt")
    keys = {line.split("=")[0] for line in (tmp_path / "stats.txt").read_text().splitlines()}
    assert {"verified", "proven_cheapest", "cost_total", "chips", "wires", "note"} <= keys


def test_every_small_circuit_builds_and_verifies():
    for name in TEN:
        if name in ("comparator_2bit", "parity_even_4", "gray_to_binary"):
            continue
        s = load_spec(circuit_path(name))
        assert build_circuit(sop_circuit(s), s, CAT).verified, name


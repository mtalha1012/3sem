import json
import os
import urllib.request

import pytest

from bbopt.minimize import canonical_circuit, petrick, prime_implicants, sop_circuit, sop_terms
from bbopt.model import CONST0, CONST1, Spec
from bbopt.netlist import matches
from bbopt.spec_io import load_spec, parse_spec
from bbopt.truth import mask_from_rows

from .common import CIRCUITS, KMAP_2, TEN, circuit_path


def test_majority_primes():
    expected = [(0b011, 0b100), (0b101, 0b010), (0b110, 0b001)]
    assert sorted(prime_implicants(3, 0xE8, 0)) == sorted(expected)


def test_petrick_cyclic_needs_three_terms():
    on = mask_from_rows([0, 1, 2, 5, 6, 7])
    assert len(petrick(3, on, prime_implicants(3, on, 0))) == 3


def test_sop_and_canonical_are_correct():
    for p in CIRCUITS.glob("*.txt"):
        s = load_spec(p)
        assert matches(sop_circuit(s), s) and matches(canonical_circuit(s), s)


def test_dont_cares_shrink_cover():
    on = mask_from_rows([1, 3])
    dc = mask_from_rows([5, 7])
    assert petrick(3, on, prime_implicants(3, on, dc)) == [(0b001, 0b110)]


def test_known_minimal_covers():
    # Mano style answer for kmap 2 is three terms with nine literals
    s = parse_spec(KMAP_2)
    terms = sop_terms(s.n, s.on["F"], s.dc["F"])
    assert len(terms) == 3
    assert sum(s.n - bin(dash).count("1") for _, dash in terms) == 9


def test_constant_and_wire_outputs():
    s = Spec("t", ("A", "B"), ("Z", "O", "Y"), {"Z": 0, "O": 0b1111, "Y": 0b1100}, {"Z": 0, "O": 0, "Y": 0})
    c = sop_circuit(s)
    assert c.outputs == {"Z": CONST0, "O": CONST1, "Y": 0}
    assert c.gates == []


def test_sop_beats_canonical_on_gate_count():
    for name in TEN:
        s = load_spec(circuit_path(name))
        assert len(sop_circuit(s).gates) <= len(canonical_circuit(s).gates)


# Ask Mantiq for its minimal cover, this only runs when the Mantiq address is set
# The request and reply shape is a guess, Usama should match it to the real Mantiq API
def mantiq_terms(url, n, on_rows, dc_rows):
    body = json.dumps({"variables": n, "minterms": on_rows, "dontcares": dc_rows}).encode()
    req = urllib.request.Request(url, body, {"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=20) as resp:
        return json.load(resp)


@pytest.mark.skipif("MANTIQ_URL" not in os.environ, reason="needs network")
def test_matches_mantiq_term_count():
    from bbopt.truth import rows_of
    for name in TEN:
        s = load_spec(circuit_path(name))
        for out in s.outputs:
            ours = sop_terms(s.n, s.on[out], s.dc[out])
            reply = mantiq_terms(os.environ["MANTIQ_URL"], s.n, rows_of(s.on[out]), rows_of(s.dc[out]))
            assert len(ours) <= reply["terms"]
            assert sum(s.n - bin(d).count("1") for _, d in ours) <= reply["literals"]


def test_formula_circuit_is_correct_and_shares_parts():
    from bbopt.minimize import formula_circuit
    from bbopt.netlist import chip_bill
    from bbopt.catalog import load_catalog
    from .common import CHIPS
    cat = load_catalog(CHIPS)
    for name in TEN:
        s = load_spec(circuit_path(name))
        assert matches(formula_circuit(s), s), name
    s = load_spec(circuit_path("comparator_2bit"))
    c = formula_circuit(s)
    assert sum(chip_bill(c.gates, cat).values()) <= 5
    assert sum(chip_bill(c.gates, cat, morph=False).values()) <= 6
    assert sum(1 for g in c.gates if g.kind == "XOR") == 2


def test_formula_folds_constants():
    from bbopt.minimize import formula_circuit
    from bbopt.spec_io import parse_spec
    s = parse_spec("name k\ninputs A B\noutputs W X Y Z\nexpr W = A & 1\nexpr X = A ^ A\nexpr Y = B | 1\nexpr Z = A ^ 1\n")
    c = formula_circuit(s)
    assert c.outputs["W"] == 0 and c.outputs["X"] == CONST0 and c.outputs["Y"] == CONST1
    assert [g.kind for g in c.gates] == ["NOT"]
    assert matches(c, s)

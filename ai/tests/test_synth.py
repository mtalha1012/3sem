from bbopt.catalog import load_catalog
from bbopt.netlist import chip_bill, matches
from bbopt.spec_io import load_spec
from bbopt.synth import synthesize

from .common import CHIPS, circuit_path

CAT = load_catalog(CHIPS)


# Number of chips needed for a circuit
def chips(c):
    return sum(chip_bill(c.gates, CAT).values())


def test_half_adder_two_chips_proven():
    r = synthesize(load_spec(circuit_path("half_adder")), CAT)
    assert r.proven and chips(r.circuits[0]) == 2


def test_parity_one_chip():
    s = load_spec(circuit_path("parity_even_4"))
    r = synthesize(s, CAT, time_limit=30)
    assert chips(r.circuits[0]) == 1 and matches(r.circuits[0], s)


def test_mux_one_chip():
    s = load_spec(circuit_path("mux_2to1"))
    r = synthesize(s, CAT, time_limit=30)
    assert chips(r.circuits[0]) == 1 and matches(r.circuits[0], s)


def test_results_are_correct_and_ucs_expands_more():
    s = load_spec(circuit_path("full_adder"))
    a = synthesize(s, CAT, strategy="astar", time_limit=20)
    u = synthesize(s, CAT, strategy="ucs", time_limit=5)
    assert a.circuits and all(matches(c, s) for c in a.circuits)
    assert all(matches(c, s) for c in u.circuits)
    assert u.stats["expanded"] >= a.stats["expanded"]


def test_full_adder_two_chips_proven():
    r = synthesize(load_spec(circuit_path("full_adder")), CAT, time_limit=30)
    assert r.proven and chips(r.circuits[0]) == 2


def test_greedy_finds_a_correct_circuit():
    s = load_spec(circuit_path("majority_3"))
    r = synthesize(s, CAT, strategy="greedy", time_limit=10)
    assert r.circuits and matches(r.circuits[0], s)


def test_upper_bound_prunes_everything_when_too_low():
    s = load_spec(circuit_path("half_adder"))
    r = synthesize(s, CAT, upper_bound=CAT.chips["7486"].price)
    assert r.circuits == [] and r.proven


def test_returns_at_most_k_distinct():
    s = load_spec(circuit_path("half_subtractor"))
    r = synthesize(s, CAT, k=3, time_limit=10)
    assert 1 <= len(r.circuits) <= 3
    keys = {tuple(c.gates) for c in r.circuits}
    assert len(keys) == len(r.circuits)

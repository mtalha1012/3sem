import pytest

from bbopt.build import build_circuit
from bbopt.catalog import load_catalog
from bbopt.minimize import sop_circuit
from bbopt.place import BoardFullError
from bbopt.spec_io import load_spec
from bbopt.optimize import solve

from .common import CHIPS, TEN, circuit_path

CAT = load_catalog(CHIPS)


# Total cost of the plain SOP build, or infinity when it does not fit on one board
def sop_total(s):
    try:
        return build_circuit(sop_circuit(s), s, CAT).cost.total
    except BoardFullError:
        return float("inf")


@pytest.mark.parametrize("name", TEN)
def test_best_verifies_and_never_worse_than_sop(name):
    s = load_spec(circuit_path(name))
    b = solve(s, CAT, time_limit=8)
    assert b.verified, b.problems
    assert b.cost.total <= sop_total(s) + 1e-9


def test_branch_and_bound_skips():
    b = solve(load_spec(circuit_path("full_adder")), CAT, time_limit=8)
    assert b.stats["skipped"] >= 1
    assert len(b.placement.chips) == 2 and b.proven_cheapest


def test_expected_mode_is_never_proven():
    b = solve(load_spec(circuit_path("half_adder")), CAT, time_limit=4, mode="expected")
    assert b.verified and not b.proven_cheapest and b.cost.risk > 0


def test_comparator_fits_without_morphing():
    b = solve(load_spec(circuit_path("comparator_2bit")), CAT, time_limit=4, morph=False)
    assert b.verified and len(b.placement.chips) <= 6

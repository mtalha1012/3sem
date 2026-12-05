from bbopt.catalog import load_catalog
from bbopt.cgp import cgp_optimize
from bbopt.minimize import sop_circuit
from bbopt.netlist import chip_bill, chip_cost, matches
from bbopt.spec_io import load_spec

from .common import CHIPS, circuit_path

CAT = load_catalog(CHIPS)


def test_cgp_never_worse_than_seed():
    s = load_spec(circuit_path("full_adder"))
    seed = sop_circuit(s)
    best, hist = cgp_optimize(s, CAT, seed, generations=3000, rng_seed=1)
    assert matches(best, s) and chip_cost(best.gates, CAT) <= chip_cost(seed.gates, CAT)
    assert hist["best_cost"] == sorted(hist["best_cost"], reverse=True)


# With 300000 generations seeds 1, 2 and 5 reach two chips, seed 4 gets three and seed 3 gets four
# Seed 1 gets there by generation 161300, the time limit is high so the result does not depend on the machine
def test_cgp_finds_xor_full_adder():
    s = load_spec(circuit_path("full_adder"))
    best, _ = cgp_optimize(s, CAT, sop_circuit(s), generations=200000, time_limit=600, rng_seed=1)
    assert matches(best, s)
    assert sum(chip_bill(best.gates, CAT).values()) <= 2


def test_same_seed_same_result():
    s = load_spec(circuit_path("majority_3"))
    a, _ = cgp_optimize(s, CAT, sop_circuit(s), generations=2000, rng_seed=3)
    b, _ = cgp_optimize(s, CAT, sop_circuit(s), generations=2000, rng_seed=3)
    assert a.gates == b.gates and a.outputs == b.outputs


def test_cgp_keeps_constant_outputs():
    from bbopt.spec_io import parse_spec
    s = parse_spec("name c\ninputs A B\noutputs Z Y\nminterms Z\nexpr Y = A ^ B\n")
    best, _ = cgp_optimize(s, CAT, sop_circuit(s), generations=500, rng_seed=0)
    assert matches(best, s)

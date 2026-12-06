from bbopt.catalog import load_catalog
from bbopt.model import CONST0, CONST1, Circuit, Gate, Spec
from bbopt.netlist import Builder, chip_bill, chip_cost, matches, prune, simulate

from .common import CHIPS

CAT = load_catalog(CHIPS)


def test_structural_hashing_shares_gates():
    b = Builder(2)
    x = b.gate("AND", 0, 1)
    y = b.gate("AND", 1, 0)
    assert x == y and len(b.circuit({"Y": x}).gates) == 1


def test_simulate_half_adder():
    b = Builder(2)
    c = b.circuit({"S": b.gate("XOR", 0, 1), "C": b.gate("AND", 0, 1)})
    assert simulate(c, 2) == {"S": 0b0110, "C": 0b1000}


def test_simulate_constants():
    c = Circuit(2, [], {"Z": CONST0, "O": CONST1})
    assert simulate(c, 2) == {"Z": 0, "O": 0b1111}


def test_matches_ignores_dont_cares():
    spec = Spec("t", ("A", "B"), ("Y",), {"Y": 0b1000}, {"Y": 0b0110})
    b = Builder(2)
    assert matches(b.circuit({"Y": b.gate("OR", 0, 1)}), spec)
    assert not matches(b.circuit({"Y": b.gate("NOR", 0, 1)}), spec)


def test_chip_bill_morph_fills_spare_nand():
    gates = [Gate("NAND", 0, 1)] * 3 + [Gate("NOT", 0, None)]
    assert chip_bill(gates, CAT, morph=True) == {"7400": 1}
    assert chip_bill(gates, CAT, morph=False) == {"7400": 1, "7404": 1}


def test_chip_bill_rounds_up():
    gates = [Gate("XOR", 0, 1)] * 5 + [Gate("NOT", 0, None)] * 7
    assert chip_bill(gates, CAT, morph=False) == {"7486": 2, "7404": 2}
    assert chip_bill(gates, CAT, morph=True) == {"7486": 2, "7404": 1}


def test_chip_cost_sums_prices():
    gates = [Gate("AND", 0, 1), Gate("OR", 0, 1)]
    assert chip_cost(gates, CAT) == CAT.chips["7408"].price + CAT.chips["7432"].price


def test_prune_drops_dead_gates():
    c = Circuit(2, [Gate("AND", 0, 1), Gate("OR", 0, 1), Gate("NOT", 3, None)], {"Y": 4})
    p = prune(c)
    assert p.gates == [Gate("OR", 0, 1), Gate("NOT", 2, None)]
    assert p.outputs == {"Y": 3}
    assert simulate(p, 2) == simulate(c, 2)

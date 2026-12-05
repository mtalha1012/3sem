from bbopt.catalog import load_catalog
from bbopt.improve import improve, objective
from bbopt.minimize import sop_circuit
from bbopt.place import place
from bbopt.spec_io import load_spec
from bbopt.verify import verify
from bbopt.wire import wire

from .common import CHIPS, circuit_path

CAT = load_catalog(CHIPS)
METHODS = ("hc", "sa", "tabu")


# Load a circuit, build its SOP circuit and place it
def setup(name):
    s = load_spec(circuit_path(name))
    c = sop_circuit(s)
    return s, c, place(c, s, CAT)


def test_never_worse_than_start():
    s, c, p = setup("decoder_2to4")
    start = objective(c, s, p, CAT, "price")
    for method in METHODS:
        q, history = improve(c, s, p, CAT, method, iters=150, seed=0)
        assert objective(c, s, q, CAT, "price") <= start + 1e-9
        assert history[0] == start


def test_result_still_verifies():
    for name in ("full_adder", "kmap_2"):
        s, c, p = setup(name)
        for method in METHODS:
            q, _ = improve(c, s, p, CAT, method, iters=100, seed=1)
            ok, problems = verify(s, q, wire(c, s, q, CAT), CAT)
            assert ok, (name, method, problems)


def test_deterministic_with_seed():
    s, c, p = setup("majority_3")
    for method in METHODS:
        a, ha = improve(c, s, p, CAT, method, iters=80, seed=7)
        b, hb = improve(c, s, p, CAT, method, iters=80, seed=7)
        assert ha == hb
        assert a.slot_of == b.slot_of and a.io_strip == b.io_strip


def test_improvement_finds_something_on_a_big_board():
    s, c, p = setup("full_adder")
    start = objective(c, s, p, CAT, "price")
    q, _ = improve(c, s, p, CAT, "tabu", iters=100, seed=0)
    assert objective(c, s, q, CAT, "price") < start

from bbopt.catalog import load_catalog
from bbopt.model import Slot

from .common import CHIPS


def test_catalog_pinouts():
    c = load_catalog(CHIPS)
    assert c.chips["7402"].slots[0] == Slot((2, 3), 1)
    assert len(c.chips["7404"].slots) == 6
    assert c.by_kind("XOR").part == "7486"


def test_all_six_chips_present():
    c = load_catalog(CHIPS)
    assert set(c.chips) == {"7400", "7402", "7404", "7408", "7432", "7486"}
    for chip in c.chips.values():
        assert chip.price > 0 and 0 <= chip.p_fail < 1


def test_wire_params():
    c = load_catalog(CHIPS)
    assert c.wire.price_per_wire >= 0 and c.wire.repair_cost > 0

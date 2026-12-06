from dataclasses import dataclass
from typing import Literal

from .model import Catalog
from .place import Placement
from .wire import Wiring, wire_length

CostMode = Literal["price", "expected"]


# The cost of one build split into its parts
@dataclass
class CostBreakdown:
    chips: float
    # Price per wire times wire count, plus price per hole times total length
    wires: float
    # Expected repair cost, always 0 in price mode
    risk: float

    # Everything added up
    @property
    def total(self) -> float:
        return self.chips + self.wires + self.risk


# Work out the cost of a placed and wired build
# In expected mode we add failure chance times repair cost for every chip and wire
# The failure chances are our own assumptions, not measured
def cost(p: Placement, w: Wiring, cat: Catalog, mode: CostMode = "price") -> CostBreakdown:
    chips = sum(cat.chips[ch.part].price for ch in p.chips)
    length = sum(wire_length(x) for x in w.wires)
    wires = cat.wire.price_per_wire * len(w.wires) + cat.wire.price_per_hole * length
    risk = 0.0
    if mode == "expected":
        risk = sum(cat.chips[ch.part].p_fail for ch in p.chips) * cat.wire.repair_cost
        risk += len(w.wires) * cat.wire.p_fail * cat.wire.repair_cost
    elif mode != "price":
        raise ValueError(f"unknown cost mode {mode}")
    return CostBreakdown(chips, wires, risk)

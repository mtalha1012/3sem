from dataclasses import dataclass, field
from typing import Literal

GateKind = Literal["AND", "OR", "NAND", "NOR", "XOR", "NOT"]

# Every gate kind, in a fixed order used for counting
KINDS = ("AND", "OR", "NAND", "NOR", "XOR", "NOT")

# Gate kinds where swapping the two inputs gives the same gate
SYMMETRIC = ("AND", "OR", "NAND", "NOR", "XOR")

# Signal ids for outputs that are always 0 or always 1
CONST0 = -1
CONST1 = -2


# The Boolean function we must build
@dataclass(frozen=True)
class Spec:
    name: str
    inputs: tuple[str, ...]
    outputs: tuple[str, ...]
    # Rows where each output is 1
    on: dict[str, int]
    # Rows where each output may be anything, 0 if none
    dc: dict[str, int]
    # The expression text of outputs given as a formula
    exprs: dict[str, str] = field(default_factory=dict)

    # Number of inputs
    @property
    def n(self) -> int:
        return len(self.inputs)


# One logic gate, a and b are signal ids and b is None only for NOT
@dataclass(frozen=True)
class Gate:
    kind: GateKind
    a: int
    b: int | None


# A logic circuit before it is put on the board
# Signals 0 to n minus 1 are the inputs and gate i drives signal n plus i
# A gate only reads signals with lower ids
@dataclass
class Circuit:
    n_inputs: int
    gates: list[Gate]
    # Output name to signal id, or CONST0 or CONST1
    outputs: dict[str, int] = field(default_factory=dict)


# One gate inside a chip, given by its pin numbers
@dataclass(frozen=True)
class Slot:
    inputs: tuple[int, ...]
    output: int


# One kind of 74 series chip
@dataclass(frozen=True)
class ChipType:
    part: str
    kind: GateKind
    slots: tuple[Slot, ...]
    # Price in PKR
    price: float
    # Chance that the chip is faulty, our own assumption
    p_fail: float


# Prices and failure assumptions for jumper wires
@dataclass(frozen=True)
class WireParams:
    price_per_wire: float
    # Extra price for each hole of length
    price_per_hole: float
    p_fail: float
    repair_cost: float


# Every chip we can buy, plus wire prices
@dataclass(frozen=True)
class Catalog:
    # Chip types by part number
    chips: dict[str, ChipType]
    wire: WireParams

    # The chip that holds gates of this kind, the cheapest if there are several
    def by_kind(self, kind: GateKind) -> ChipType:
        options = [c for c in self.chips.values() if c.kind == kind]
        if not options:
            raise KeyError(f"no chip holds {kind} gates")
        return min(options, key=lambda c: (c.price, c.part))

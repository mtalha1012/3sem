from pathlib import Path

from .model import KINDS, Catalog, ChipType, Slot, WireParams

# The default chip file inside the ai folder
DEFAULT_CHIPS = Path(__file__).resolve().parent.parent / "data" / "chips.txt"


# Read one slot, the input pins then the output pin
def parse_slot(word: str) -> Slot:
    left, right = word.split(">")
    inputs = tuple(int(p) for p in left.split(","))
    return Slot(inputs, int(right))


# Read the chip file
def load_catalog(path: str | Path = DEFAULT_CHIPS) -> Catalog:
    return parse_catalog(Path(path).read_text(encoding="utf-8"), Path(path).name)


# Build a catalog from the text of a chip file, the label names the file in errors
def parse_catalog(text: str, label: str = "chips.txt") -> Catalog:
    heads: dict[str, tuple[str, float, float]] = {}
    slots: dict[str, tuple[Slot, ...]] = {}
    wire = None
    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        words = line.split()
        try:
            if words[0] == "chip":
                part, kind = words[1], words[2]
                if kind not in KINDS:
                    raise ValueError(f"unknown gate kind {kind!r}")
                heads[part] = (kind, float(words[3]), float(words[4]))
            elif words[0] == "slots":
                slots[words[1]] = tuple(parse_slot(w) for w in words[2:])
            elif words[0] == "wire":
                values = [float(w) for w in words[1:5]]
                if len(values) != 4:
                    raise ValueError("wire needs four numbers")
                wire = WireParams(*values)
            else:
                raise ValueError(f"unknown keyword {words[0]!r}")
        except (ValueError, IndexError) as err:
            raise ValueError(f"{label} line {number}: {err}") from None
    if wire is None:
        raise ValueError("the chip file needs a wire line")
    chips = {}
    for part, (kind, price, p_fail) in heads.items():
        if part not in slots:
            raise ValueError(f"chip {part} has no slots line")
        chips[part] = ChipType(part, kind, slots[part], price, p_fail)
    return Catalog(chips, wire)

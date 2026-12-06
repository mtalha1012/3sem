from pathlib import Path

# The ai folder, found from this file so tests run from any folder
AI_DIR = Path(__file__).resolve().parent.parent
DATA = AI_DIR / "data"
CIRCUITS = DATA / "circuits"
CHIPS = DATA / "chips.txt"

# The ten circuits from the AI proposal
TEN = [
    "half_adder",
    "full_adder",
    "half_subtractor",
    "comparator_2bit",
    "decoder_2to4",
    "mux_2to1",
    "majority_3",
    "parity_even_4",
    "kmap_1",
    "kmap_2",
]


# Give the path of one circuit file by its name
def circuit_path(name):
    return CIRCUITS / f"{name}.txt"

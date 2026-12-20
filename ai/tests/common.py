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
    "dice",
    "gray_to_binary",
]
# The circuits whose formula as written is small enough for one board
FORMULA_FITS = [name for name in TEN if name not in ("dice", "gray_to_binary")]

# Two textbook K map problems, the first one has dont cares
KMAP_1 = "name kmap_1\ninputs W X Y Z\noutputs F\nminterms F 1 3 7 11 15\ndontcares F 0 2 5\n"
KMAP_2 = "name kmap_2\ninputs A B C D E\noutputs F\nminterms F 0 2 4 6 9 13 21 23 25 29 31\n"


# Give the path of one circuit file by its name
def circuit_path(name):
    return CIRCUITS / f"{name}.txt"

# bbopt: breadboard optimizer (AI project)

Give it a Boolean function with up to 6 inputs and 8 outputs. It returns the cheapest verified build it can find on one 830-point breadboard: which 74-series chips to buy, where each chip sits, every wire hole to hole, and a check that the physical build is correct.

Python 3.12 or newer, standard library only. matplotlib is used only in `experiments/`.

## Install and test

```bash
cd ai
pip install -e .[dev]
pytest -q

import re
from pathlib import Path

from .model import Spec
from .truth import full_mask, mask_from_rows, var_mask

# A token is a name, a 0 or 1, or one operator or bracket
TOKEN = re.compile(r"\s*(?:([A-Za-z_][A-Za-z0-9_]*)|([01])|([!&^|()]))")


# Split an expression into tokens
def tokenize(text: str) -> list[str]:
    tokens = []
    pos = 0
    text = text.rstrip()
    while pos < len(text):
        m = TOKEN.match(text, pos)
        if not m or m.end() == pos:
            raise ValueError(f"unexpected character {text[pos:].strip()[:1]!r}")
        tokens.append(m.group(1) or m.group(2) or m.group(3))
        pos = m.end()
    return tokens


# Recursive descent parser, precedence from high to low is not, and, xor, or
class ExprParser:
    def __init__(self, tokens: list[str], inputs: tuple[str, ...]):
        self.tokens = tokens
        self.pos = 0
        self.n = len(inputs)
        self.index = {name: i for i, name in enumerate(inputs)}
        self.full = full_mask(self.n)

    # Look at the next token without using it
    def peek(self) -> str | None:
        if self.pos < len(self.tokens):
            return self.tokens[self.pos]
        return None

    # Use the next token
    def take(self) -> str:
        tok = self.peek()
        if tok is None:
            raise ValueError("expression ends too early")
        self.pos += 1
        return tok

    # Parse the whole expression and check nothing is left over
    def parse(self) -> int:
        value = self.parse_or()
        if self.peek() is not None:
            raise ValueError(f"unexpected {self.peek()!r}")
        return value

    # Or has the lowest precedence
    def parse_or(self) -> int:
        value = self.parse_xor()
        while self.peek() == "|":
            self.take()
            value |= self.parse_xor()
        return value

    # Xor binds tighter than or
    def parse_xor(self) -> int:
        value = self.parse_and()
        while self.peek() == "^":
            self.take()
            value ^= self.parse_and()
        return value

    # And binds tighter than xor
    def parse_and(self) -> int:
        value = self.parse_not()
        while self.peek() == "&":
            self.take()
            value &= self.parse_not()
        return value

    # Not binds tightest of all
    def parse_not(self) -> int:
        if self.peek() == "!":
            self.take()
            return self.full & ~self.parse_not()
        return self.parse_atom()

    # A name, a constant or a bracketed expression
    def parse_atom(self) -> int:
        tok = self.take()
        if tok == "(":
            value = self.parse_or()
            if self.take() != ")":
                raise ValueError("missing closing bracket")
            return value
        if tok == "0":
            return 0
        if tok == "1":
            return self.full
        if tok in self.index:
            return var_mask(self.index[tok], self.n)
        raise ValueError(f"unknown name {tok!r}")


# Turn an expression into its truth table mask
def parse_expr(text: str, inputs: tuple[str, ...]) -> int:
    return ExprParser(tokenize(text), inputs).parse()


# Read row numbers and check each one fits the table
def parse_rows(words: list[str], n: int) -> list[int]:
    rows = []
    for word in words:
        if not word.isdigit():
            raise ValueError(f"row {word!r} is not a number")
        row = int(word)
        if row >= (1 << n):
            raise ValueError(f"row {row} is too big for {n} inputs")
        rows.append(row)
    return rows


# Build a Spec from the text of a circuit file
def parse_spec(text: str) -> Spec:
    name = None
    inputs: tuple[str, ...] = ()
    outputs: tuple[str, ...] = ()
    on: dict[str, int] = {}
    dc: dict[str, int] = {}
    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        try:
            words = line.split()
            key = words[0]
            if key == "name":
                name = words[1]
            elif key == "inputs":
                inputs = tuple(words[1:])
                if not 1 <= len(inputs) <= 5:
                    raise ValueError("a circuit needs 1 to 5 inputs")
            elif key == "outputs":
                outputs = tuple(words[1:])
                if not 1 <= len(outputs) <= 4:
                    raise ValueError("a circuit needs 1 to 4 outputs")
            elif key in ("minterms", "expr", "dontcares"):
                if not inputs or not outputs:
                    raise ValueError("inputs and outputs must come first")
                out = words[1] if len(words) > 1 else ""
                if out not in outputs:
                    raise ValueError(f"unknown output {out!r}")
                n = len(inputs)
                if key == "dontcares":
                    dc[out] = mask_from_rows(parse_rows(words[2:], n))
                    continue
                if out in on:
                    raise ValueError(f"output {out} is defined twice")
                if key == "minterms":
                    on[out] = mask_from_rows(parse_rows(words[2:], n))
                else:
                    rest = line.split(None, 2)[2] if len(words) > 2 else ""
                    if not rest.startswith("="):
                        raise ValueError("expected = after the output name")
                    on[out] = parse_expr(rest[1:], inputs)
            else:
                raise ValueError(f"unknown keyword {key!r}")
        except (ValueError, IndexError) as err:
            raise ValueError(f"line {number}: {err}") from None
    if name is None or not inputs or not outputs:
        raise ValueError("the file needs name, inputs and outputs lines")
    for out in outputs:
        if out not in on:
            raise ValueError(f"output {out} has no minterms or expr line")
        dc.setdefault(out, 0)
        on[out] &= ~dc[out]
    return Spec(name, inputs, outputs, on, dc)


# Read a circuit file
def load_spec(path: str | Path) -> Spec:
    return parse_spec(Path(path).read_text(encoding="utf-8"))

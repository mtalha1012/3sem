import re
from pathlib import Path

from .model import CONST0, CONST1, Spec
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
            value = self.op("OR", value, self.parse_xor())
        return value

    # Xor binds tighter than or
    def parse_xor(self) -> int:
        value = self.parse_and()
        while self.peek() == "^":
            self.take()
            value = self.op("XOR", value, self.parse_and())
        return value

    # And binds tighter than xor
    def parse_and(self) -> int:
        value = self.parse_not()
        while self.peek() == "&":
            self.take()
            value = self.op("AND", value, self.parse_not())
        return value

    # Not binds tightest of all
    def parse_not(self) -> int:
        if self.peek() == "!":
            self.take()
            return self.op_not(self.parse_not())
        return self.parse_atom()

    # A name, a constant or a bracketed expression
    def parse_atom(self) -> int:
        tok = self.take()
        if tok == "(":
            value = self.parse_or()
            if self.take() != ")":
                raise ValueError("missing closing bracket")
            return value
        if tok in ("0", "1"):
            return self.const(int(tok))
        if tok in self.index:
            return self.var(self.index[tok])
        raise ValueError(f"unknown name {tok!r}")

    # A constant 0 or 1 as a truth table
    def const(self, bit: int) -> int:
        return self.full if bit else 0

    # An input as a truth table
    def var(self, i: int) -> int:
        return var_mask(i, self.n)

    # Not of a truth table
    def op_not(self, x: int) -> int:
        return self.full & ~x

    # And, xor or or of two truth tables
    def op(self, kind: str, x: int, y: int) -> int:
        if kind == "AND":
            return x & y
        if kind == "XOR":
            return x ^ y
        return x | y


# The same parser, but it builds gates instead of truth tables
# Values are signal ids from the builder, or CONST0 and CONST1
class CircuitParser(ExprParser):
    def __init__(self, tokens: list[str], inputs: tuple[str, ...], builder):
        super().__init__(tokens, inputs)
        self.b = builder

    # A constant becomes a constant output id
    def const(self, bit: int) -> int:
        return CONST1 if bit else CONST0

    # An input is its own signal
    def var(self, i: int) -> int:
        return i

    # A NOT gate, or the other constant
    def op_not(self, x: int) -> int:
        if x == CONST0:
            return CONST1
        if x == CONST1:
            return CONST0
        return self.b.gate("NOT", x)

    # A two input gate, folding away constants and repeated inputs
    def op(self, kind: str, x: int, y: int) -> int:
        consts = (CONST0, CONST1)
        if kind == "AND":
            if CONST0 in (x, y):
                return CONST0
            if x == CONST1 or x == y:
                return y
            if y == CONST1:
                return x
        elif kind == "OR":
            if CONST1 in (x, y):
                return CONST1
            if x == CONST0 or x == y:
                return y
            if y == CONST0:
                return x
        else:
            if x == y:
                return CONST0
            if x in consts:
                return y if x == CONST0 else self.op_not(y)
            if y in consts:
                return x if y == CONST0 else self.op_not(x)
        return self.b.gate(kind, x, y)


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
    exprs: dict[str, str] = {}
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
                    exprs[out] = rest[1:].strip()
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
    return Spec(name, inputs, outputs, on, dc, exprs)


# Read a circuit file
def load_spec(path: str | Path) -> Spec:
    return parse_spec(Path(path).read_text(encoding="utf-8"))

import ast
import io
import re
import tokenize
from pathlib import Path

# The cn folder, found from this file so tests run from any folder
CN_DIR = Path(__file__).resolve().parent.parent

# A comment is one capital letter then only letters, digits, spaces and commas
GOOD_COMMENT = re.compile(r"[A-Z][A-Za-z0-9 ,]*")


# Every Python file we wrote, the Virne files keep their own style
def our_files():
    files = sorted((CN_DIR / "tests").glob("*.py")) + sorted((CN_DIR / "experiments").glob("*.py"))
    files += sorted((CN_DIR / "studio").glob("*.py"))
    files.append(CN_DIR / "start.py")
    extra = [
        CN_DIR / "virne" / "virne" / "solver" / "heuristic" / "csp_tabu.py",
        CN_DIR / "virne" / "tests" / "solver" / "test_csp_tabu.py",
    ]
    return files + [p for p in extra if p.exists()]


# Check one comment text and return a problem or None
def comment_problem(text):
    if not text.startswith("# "):
        return "comment must start with a hash and one space"
    if not GOOD_COMMENT.fullmatch(text[2:]):
        return "comment breaks the rules"
    return None


def test_comment_rules():
    problems = []
    for path in our_files():
        source = path.read_text(encoding="utf-8")
        lines = source.splitlines()
        for tok in tokenize.generate_tokens(io.StringIO(source).readline):
            if tok.type != tokenize.COMMENT:
                continue
            row, col = tok.start
            where = f"{path.name}:{row}"
            if lines[row - 1][:col].strip():
                problems.append(f"{where} comment at the end of a code line")
            problem = comment_problem(tok.string)
            if problem:
                problems.append(f"{where} {problem}: {tok.string}")
    assert problems == []


def test_no_docstrings():
    problems = []
    for path in our_files():
        tree = ast.parse(path.read_text(encoding="utf-8"))
        nodes = [tree] + [n for n in ast.walk(tree) if isinstance(n, (ast.FunctionDef, ast.ClassDef))]
        for node in nodes:
            if ast.get_docstring(node) is not None:
                problems.append(f"{path.name} has a docstring")
    assert problems == []


# The page scripts follow the same comment rules, with two slashes instead of a hash
def test_js_comment_rules():
    problems = []
    for path in sorted((CN_DIR / "studio" / "static").glob("*.js")):
        for row, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            text = line.strip()
            bad_line = text.startswith("//") and not (text.startswith("// ") and GOOD_COMMENT.fullmatch(text[3:]))
            if bad_line or text.startswith("/*"):
                problems.append(f"{path.name}:{row} {text}")
    assert problems == []


# The long dash is written as a code so this file does not hold one
LONG_DASH = chr(0x2014)


def test_no_long_dashes():
    problems = []
    for path in sorted((CN_DIR / "studio").rglob("*")):
        if path.suffix in (".py", ".js", ".css", ".html") and LONG_DASH in path.read_text(encoding="utf-8"):
            problems.append(path.name)
    assert problems == []

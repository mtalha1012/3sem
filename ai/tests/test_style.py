import ast
import io
import re
import tokenize

from .common import AI_DIR

# A comment is one capital letter then only letters, digits, spaces and commas
GOOD_COMMENT = re.compile(r"[A-Z][A-Za-z0-9 ,]*")


# List every Python file we wrote inside the ai folder
def python_files():
    folders = [AI_DIR / "bbopt", AI_DIR / "tests", AI_DIR / "experiments"]
    files = []
    for folder in folders:
        files.extend(sorted(folder.rglob("*.py")))
    return files


# Check one comment text and return a problem or None
def comment_problem(text):
    if not text.startswith("# "):
        return "comment must start with a hash and one space"
    body = text[2:]
    if not GOOD_COMMENT.fullmatch(body):
        return "comment breaks the rules"
    return None


def test_comment_rules_in_python():
    problems = []
    for path in python_files():
        source = path.read_text(encoding="utf-8")
        lines = source.splitlines()
        tokens = tokenize.generate_tokens(io.StringIO(source).readline)
        for tok in tokens:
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
    for path in python_files():
        tree = ast.parse(path.read_text(encoding="utf-8"))
        nodes = [tree] + [
            n for n in ast.walk(tree)
            if isinstance(n, (ast.FunctionDef, ast.ClassDef, ast.AsyncFunctionDef))
        ]
        for node in nodes:
            if ast.get_docstring(node) is not None:
                problems.append(f"{path.name} has a docstring")
    assert problems == []


def test_comment_rules_in_data_files():
    problems = []
    for path in sorted((AI_DIR / "data").rglob("*.txt")):
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            if "#" not in line:
                continue
            where = f"{path.name}:{number}"
            if not line.startswith("#"):
                problems.append(f"{where} comment at the end of a line")
                continue
            problem = comment_problem(line)
            if problem:
                problems.append(f"{where} {problem}: {line}")
    assert problems == []

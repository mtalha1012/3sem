import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# A comment is one capital letter then only letters, digits, spaces and commas
GOOD_COMMENT = re.compile(r"[A-Z][A-Za-z0-9 ,]*")
# A string or character literal, so a double slash inside one is not a comment
LITERAL = re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'')


# Check one comment text after its marker and return a problem or None
def comment_problem(text, marker):
    if not text.startswith(marker + " "):
        return f"comment must start with {marker} and one space"
    if not GOOD_COMMENT.fullmatch(text[len(marker) + 1:]):
        return "comment breaks the rules"
    return None


# Check every line of one file for comments that start with the marker
def file_problems(path, marker):
    problems = []
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        code = LITERAL.sub('""', line)
        where = f"{path.relative_to(ROOT)}:{number}"
        if marker == "//" and "/*" in code:
            problems.append(f"{where} block comments are not allowed")
        at = code.find(marker)
        if at == -1:
            continue
        if code[:at].strip():
            problems.append(f"{where} comment at the end of a code line")
            continue
        text = code[at:].strip()
        problem = comment_problem(text, marker)
        if problem:
            problems.append(f"{where} {problem}: {text}")
    return problems


# Check the C source files, the CMake file and our Python scripts, exit 1 on any problem
def main():
    dsa = ROOT / "dsa"
    files = sorted(p for p in dsa.rglob("*") if p.suffix in (".h", ".cpp"))
    problems = []
    for path in files:
        problems += file_problems(path, "//")
    problems += file_problems(dsa / "CMakeLists.txt", "#")
    scripts = sorted((ROOT / "scripts").glob("*.py"))
    for path in scripts:
        problems += file_problems(path, "#")
    # The page scripts of both studios and their tests follow the same rules
    pages = [ROOT / "ai" / "bbopt" / "studio" / "static", ROOT / "dsa" / "ui", ROOT / "cn" / "studio" / "static", ROOT / "ai" / "tests"]
    scripts_js = sorted(p for folder in pages if folder.exists() for p in folder.glob("*.js"))
    for path in scripts_js:
        problems += file_problems(path, "//")
    for line in problems:
        print(line)
    print(f"checked {len(files) + 1 + len(scripts) + len(scripts_js)} files, {len(problems)} problems")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()

import subprocess
import sys

from .common import AI_DIR, circuit_path


# Run the command from inside the ai folder
def run_cli(*args):
    return subprocess.run([sys.executable, "-m", "bbopt", *map(str, args)], cwd=AI_DIR,
                          capture_output=True, text=True)


def test_cli_half_adder(tmp_path):
    r = run_cli("solve", circuit_path("half_adder"), "--out", tmp_path, "--gates", "sop")
    assert r.returncode == 0, r.stderr
    assert {"guide.txt", "board.svg", "stats.txt"} <= {f.name for f in tmp_path.iterdir()}
    assert "verified=true" in (tmp_path / "stats.txt").read_text()


def test_cli_bad_file_gives_code_2(tmp_path):
    bad = tmp_path / "bad.txt"
    bad.write_text("name bad\ninputs A\noutputs Y\nexpr Y = A &\n")
    r = run_cli("solve", bad, "--out", tmp_path / "out", "--gates", "sop")
    assert r.returncode == 2
    assert "line 4" in r.stderr


def test_cli_board_full_gives_code_1(tmp_path):
    r = run_cli("solve", circuit_path("parity_even_4"), "--out", tmp_path, "--gates", "sop")
    assert r.returncode == 1
    assert "chips" in r.stderr


def test_cli_expected_mode_notes_assumptions(tmp_path):
    r = run_cli("solve", circuit_path("full_adder"), "--out", tmp_path, "--gates", "sop", "--mode", "expected")
    assert r.returncode == 0, r.stderr
    stats = (tmp_path / "stats.txt").read_text()
    assert "mode=expected" in stats and "assumptions" in stats
    assert "assumptions" in (tmp_path / "guide.txt").read_text()

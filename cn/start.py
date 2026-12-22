import os
import subprocess
import sys
from pathlib import Path

# The cn folder, found from this file so the command works from any folder
CN_DIR = Path(__file__).resolve().parent
# Everything the studio needs is installed in this folder
VENV = CN_DIR / ".venv"
# A small folder for uv, the tool that fetches the right Python
UV_VENV = CN_DIR / ".uv"
# Virne works on this Python but not on the newest one
PYTHON = "3.12"
# The same torch that Virne asks for, from the small build without CUDA
TORCH = "torch==2.13.0"
CPU_TORCH = "https://download.pytorch.org/whl/cpu"


# Where Python sits inside a virtual environment
def venv_python(folder, system=os.name):
    if system == "nt":
        return Path(folder) / "Scripts" / "python.exe"
    return Path(folder) / "bin" / "python"


# Run one command and stop here if it fails
def run(command):
    result = subprocess.run([str(part) for part in command])
    if result.returncode != 0:
        print("Setup failed, check the messages above and run the same command again")
        raise SystemExit(result.returncode)


# True when the program is there and really runs
def works(command):
    try:
        result = subprocess.run([*command, "--version"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except OSError:
        return False
    return result.returncode == 0


# Use a uv that already works, or install one in its own folder
def find_uv():
    for command in (["uv"], [sys.executable, "-m", "uv"]):
        if works(command):
            return command
    python = venv_python(UV_VENV)
    if not python.exists():
        run([sys.executable, "-m", "venv", UV_VENV])
    run([python, "-m", "pip", "install", "--quiet", "uv"])
    return [python, "-m", "uv"]


# The install commands, Mac has no CUDA build so it needs no special torch
def install_commands(uv, python, platform=sys.platform):
    install = [*uv, "pip", "install", "--python", str(python)]
    commands = []
    if platform != "darwin":
        commands.append([*install, TORCH, "--index-url", CPU_TORCH])
    commands.append([*install, "-e", str(CN_DIR / "virne")])
    return commands


# The marker file is written last, so a broken install is never taken as ready
def is_ready():
    return (VENV / "studio-ready.txt").exists()


# True when the folder already holds a Python that Virne can use
def has_good_python():
    python = venv_python(VENV)
    if not python.exists():
        return False
    check = "import sys; sys.exit(sys.version_info[:2] not in ((3, 12), (3, 13)))"
    return subprocess.run([str(python), "-c", check]).returncode == 0


# Install everything on the first run only
def setup():
    if is_ready():
        return
    print("First run, setting up the studio, this can take about 10 minutes", flush=True)
    uv = find_uv()
    if not has_good_python():
        run([*uv, "venv", "--clear", "--python", PYTHON, VENV])
    for command in install_commands(uv, venv_python(VENV)):
        run(command)
    (VENV / "studio-ready.txt").write_text("ready\n", encoding="utf-8")


# Set up if needed, then start the studio with the same options
def main():
    setup()
    command = [str(venv_python(VENV)), "-m", "studio", *sys.argv[1:]]
    try:
        raise SystemExit(subprocess.run(command, cwd=CN_DIR).returncode)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()

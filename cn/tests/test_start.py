import start


def test_venv_python_path_for_each_system():
    assert start.venv_python("env", "nt").parts == ("env", "Scripts", "python.exe")
    assert start.venv_python("env", "posix").parts == ("env", "bin", "python")


def test_cpu_torch_is_installed_before_virne():
    commands = start.install_commands(["uv"], "python", "linux")
    assert len(commands) == 2
    assert start.TORCH in commands[0] and start.CPU_TORCH in commands[0]
    assert commands[1][-1] == str(start.CN_DIR / "virne")


def test_mac_uses_the_normal_torch():
    commands = start.install_commands(["uv"], "python", "darwin")
    assert len(commands) == 1
    assert start.CPU_TORCH not in commands[0]


def test_setup_runs_once(tmp_path, monkeypatch):
    calls = []
    monkeypatch.setattr(start, "VENV", tmp_path / "venv")
    monkeypatch.setattr(start, "find_uv", lambda: ["uv"])

    # Stand in for uv, it only makes the folder
    def fake_run(command):
        calls.append(command)
        start.VENV.mkdir(exist_ok=True)

    monkeypatch.setattr(start, "run", fake_run)
    start.setup()
    first = len(calls)
    start.setup()
    assert first > 0
    assert len(calls) == first


def test_failed_setup_is_tried_again(tmp_path, monkeypatch):
    monkeypatch.setattr(start, "VENV", tmp_path / "venv")
    monkeypatch.setattr(start, "find_uv", lambda: ["uv"])

    # Stand in for an install that stops half way
    def broken_run(command):
        start.VENV.mkdir(exist_ok=True)
        raise SystemExit(1)

    monkeypatch.setattr(start, "run", broken_run)
    try:
        start.setup()
    except SystemExit:
        pass
    assert not start.is_ready()


def test_broken_uv_is_skipped(tmp_path, monkeypatch):
    commands = []
    monkeypatch.setattr(start, "UV_VENV", tmp_path / "uv")
    monkeypatch.setattr(start, "works", lambda command: False)
    monkeypatch.setattr(start, "run", commands.append)
    assert start.find_uv() == [start.venv_python(tmp_path / "uv"), "-m", "uv"]
    assert len(commands) == 2


def test_works_checks_that_the_command_runs():
    assert start.works([start.sys.executable])
    assert not start.works(["no such program here"])

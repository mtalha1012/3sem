import json
import threading
import urllib.request

import pytest

from studio import api, server

OURS = ["csp_tabu", "csp_only", "bt_only"]
BASELINES = ["nrm_rank", "grc_rank", "rw_rank", "ts_meta"]


# Ask the API and fail the test unless the status is the expected one
def call(method, path, status=200, body=""):
    got, data = api.handle(method, path, body)
    assert got == status, data
    json.dumps(data)
    return data


# Every test starts from a fresh Waxman network with seed 0
@pytest.fixture(autouse=True)
def fresh():
    call("POST", "/api/network?topology=waxman100&seed=0")


# Total free CPU on the network
def free_cpu(network):
    return sum(n["cpu"] for n in network["nodes"])


def test_info_lists_solvers_and_topologies():
    info = call("GET", "/api/info")
    assert [s["name"] for s in info["solvers"]] == OURS + BASELINES
    assert [s["name"] for s in info["solvers"] if s["ours"]] == OURS
    assert [t["name"] for t in info["topologies"]] == ["waxman100", "geant"]


def test_waxman_network_has_positions_and_capacities():
    network = call("GET", "/api/network")
    assert len(network["nodes"]) == 100
    for node in network["nodes"]:
        assert 0 <= node["x"] <= 1 and 0 <= node["y"] <= 1
        assert node["cpu"] == node["cpuMax"]
    for link in network["links"]:
        assert link["bw"] == link["bwMax"]
    assert network["totals"]["accepted"] == 0 and network["totals"]["cpuUsed"] == 0


def test_geant_uses_its_coordinates():
    network = call("POST", "/api/network?topology=geant&seed=0")
    assert len(network["nodes"]) == 40 and len(network["links"]) == 61
    by_label = {n["label"]: n for n in network["nodes"]}
    # Poland is east of the Netherlands, Denmark is north of Belgium
    assert by_label["PL"]["x"] > by_label["NL"]["x"]
    assert by_label["DK"]["y"] < by_label["BE"]["y"]


def test_request_is_the_same_for_the_same_seed():
    a = call("POST", "/api/request?seed=5")["request"]
    b = call("POST", "/api/request?seed=5")["request"]
    assert a["nodes"] == b["nodes"] and a["links"] == b["links"]
    assert b["id"] == a["id"] + 1
    assert a["revenue"] == sum(n["cpu"] for n in a["nodes"]) + sum(link["bw"] for link in a["links"])
    assert call("GET", "/api/request")["request"]["id"] == b["id"]


def test_solve_needs_a_request():
    assert "request" in call("POST", "/api/solve?solver=csp_tabu", 400)["error"]


@pytest.mark.parametrize("solver", OURS + BASELINES)
def test_solve_result_shape_and_network_unchanged(solver):
    request = call("POST", "/api/request?seed=1")["request"]
    before = call("GET", "/api/network")
    result = call("POST", f"/api/solve?solver={solver}")
    for key in ("solver", "ours", "result", "failure", "slots", "paths", "cost", "revenue", "r2c", "seconds",
                "stats", "trace", "truncated", "request"):
        assert key in result, key
    assert result["solver"] == solver and result["request"] == request["id"]
    assert call("GET", "/api/network")["nodes"] == before["nodes"]
    if solver in OURS:
        assert result["trace"] and result["stats"]["requests"] == 1
    else:
        assert result["trace"] is None and result["stats"] is None
    if result["result"]:
        slots = dict(result["slots"])
        assert set(slots) == {n["id"] for n in request["nodes"]}
        assert len(set(slots.values())) == len(slots)
        assert len(result["paths"]) == len(request["links"])
        for path in result["paths"]:
            assert path["nodes"][0] == slots[path["a"]] and path["nodes"][-1] == slots[path["b"]]
        assert result["revenue"] == request["revenue"]
        assert result["r2c"] == pytest.approx(result["revenue"] / result["cost"])
    else:
        assert result["slots"] == [] and result["failure"]


def test_csp_trace_steps_are_plain_json():
    call("POST", "/api/request?seed=1")
    result = call("POST", "/api/solve?solver=csp_tabu")
    kinds = {e["type"] for e in result["trace"]}
    assert result["trace"][0]["type"] in ("start", "no_candidates")
    if result["result"]:
        assert {"start", "pick", "try", "prune", "solution", "tabu_start", "tabu"} <= kinds


def test_deploy_uses_resources_and_release_gives_them_back():
    request = call("POST", "/api/request?seed=2")["request"]
    empty = call("GET", "/api/network")
    result = call("POST", "/api/solve?solver=csp_only")
    assert result["result"]
    answer = call("POST", "/api/deploy?solver=csp_only")
    assert answer["entry"]["status"] == "accepted"
    network = answer["network"]
    assert free_cpu(empty) - free_cpu(network) == pytest.approx(sum(n["cpu"] for n in request["nodes"]))
    assert network["totals"]["accepted"] == 1 and network["deployed"][0]["id"] == request["id"]
    assert call("GET", "/api/request")["request"] is None
    released = call("POST", f"/api/release?id={request['id']}")["network"]
    assert released["nodes"] == empty["nodes"] and released["links"] == empty["links"]
    assert released["history"][0]["status"] == "released"


def test_deploy_of_a_failed_answer_records_a_rejection():
    call("POST", "/api/request?seed=3")
    studio = api.studio()
    # Ask for more CPU than any physical node has, so every solver fails
    for v in studio.request.nodes:
        studio.request.nodes[v]["cpu"] = 10**6
    assert call("POST", "/api/solve?solver=nrm_rank")["result"] is False
    answer = call("POST", "/api/deploy?solver=nrm_rank")
    assert answer["entry"]["status"] == "rejected"
    assert answer["network"]["totals"]["rejected"] == 1


def test_deploy_needs_a_solve_with_that_solver():
    call("POST", "/api/request?seed=2")
    call("POST", "/api/solve?solver=csp_only")
    assert "first" in call("POST", "/api/deploy?solver=nrm_rank", 400)["error"]


def test_bad_input_and_unknown_route():
    call("POST", "/api/request?seed=1")
    assert "solver" in call("POST", "/api/solve?solver=magic", 400)["error"]
    assert "seed" in call("POST", "/api/request?seed=soon", 400)["error"]
    assert "topology" in call("POST", "/api/network?topology=mars", 400)["error"]
    call("POST", "/api/release?id=99", 400)
    call("GET", "/api/nothing", 404)


def test_results_empty_and_full(tmp_path, monkeypatch):
    monkeypatch.setattr(api, "RESULTS_DIR", tmp_path / "final")
    empty = call("GET", "/api/results")
    assert empty["available"] is False and empty["charts"] == [] and empty["table"] == ""
    (tmp_path / "final").mkdir()
    (tmp_path / "final" / "r2c.png").write_bytes(b"png")
    (tmp_path / "final" / "acceptance.png").write_bytes(b"png")
    (tmp_path / "final" / "table.md").write_text("| a |\n|---|\n| 1 |\n", encoding="utf-8")
    (tmp_path / "secret.png").write_bytes(b"png")
    full = call("GET", "/api/results")
    assert full["available"] is True
    assert [c["file"] for c in full["charts"]] == ["acceptance.png", "r2c.png"]
    assert full["charts"][0]["url"] == "/results/acceptance.png"
    assert full["table"].startswith("| a |")
    assert api.result_file("r2c.png") is not None
    assert api.result_file("../secret.png") is None
    assert api.result_file("table.md") is None


def test_simulation_runs_in_the_background():
    started = call("POST", "/api/simulate?solvers=csp_only,nrm_rank&requests=10&seed=0")
    assert started["solvers"] == ["csp_only", "nrm_rank"]
    api.studio().simulation.thread.join(120)
    progress = call("GET", "/api/simulate")
    assert progress["running"] is False and progress["error"] == ""
    for name in ("csp_only", "nrm_rank"):
        points = progress["series"][name]
        assert [p["n"] for p in points] == list(range(1, 11))
        assert all(0 <= p["acceptance"] <= 1 for p in points)


def test_simulation_rejects_bad_settings():
    call("POST", "/api/simulate?solvers=magic", 400)
    call("POST", "/api/simulate?solvers=csp_only&requests=5", 400)
    call("POST", "/api/simulate?solvers=a,b,c", 400)


def test_studio_opens_on_geant():
    network = api.Studio()
    assert network.topology == "geant"
    assert len(network.points) == 40


def test_static_files_stay_in_their_folder():
    assert server.static_file("/").name == "landing.html"
    assert server.static_file("/index.html").name == "index.html"
    assert server.static_file("/paper.pdf").name == "paper.pdf"
    assert server.TYPES[".pdf"] == "application/pdf"
    assert server.static_file("/app.js?v=1").name == "app.js"
    assert server.static_file("/../api.py") is None
    assert server.static_file("/results/../../api.py") is None


def test_server_answers_over_http():
    http = server.make_server(port=0)
    thread = threading.Thread(target=http.serve_forever, daemon=True)
    thread.start()
    try:
        base = f"http://127.0.0.1:{http.server_address[1]}"
        with urllib.request.urlopen(base + "/", timeout=30) as page:
            assert b"VNE Studio" in page.read()
        with urllib.request.urlopen(base + "/api/info", timeout=30) as answer:
            assert json.loads(answer.read())["solvers"][0]["name"] == "csp_tabu"
    finally:
        http.shutdown()
        http.server_close()


def test_manual_request_is_made_and_solved():
    text = json.dumps({"nodes": [10, 20, 10], "links": [[0, 1, 10], [1, 2, 10]]})
    data = call("POST", "/api/request/manual", body=text)["request"]
    assert [n["cpu"] for n in data["nodes"]] == [10, 20, 10]
    assert len(data["links"]) == 2
    assert data["revenue"] == 60
    assert call("GET", "/api/request")["request"]["revenue"] == 60
    result = call("POST", "/api/solve?solver=csp_tabu")
    assert result["request"] == data["id"]


def test_manual_request_with_a_mistake_is_refused():
    text = json.dumps({"nodes": [10, 10, 10], "links": [[0, 1, 10]]})
    call("POST", "/api/request/manual", status=400, body=text)

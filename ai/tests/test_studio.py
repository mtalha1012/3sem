import json
import threading
import urllib.error
import urllib.request

import pytest

from bbopt.studio import api
from bbopt.studio.server import make_server

from .common import TEN, circuit_path

HALF_ADDER = circuit_path("half_adder").read_text(encoding="utf-8")


def test_options_have_command_line_defaults():
    opts = api.read_options({})
    assert opts == {"gates": "best", "improve": "tabu", "mode": "price", "morph": True,
                    "strip_aware": True, "time": 20.0, "seed": 0}
    assert api.read_options({"gates": "sop"})["improve"] == "none"


def test_bad_option_is_an_error():
    with pytest.raises(ValueError):
        api.read_options({"gates": "magic"})
    with pytest.raises(ValueError):
        api.read_options({"time": "soon"})


def test_long_curves_are_thinned_for_the_page():
    values = list(range(1000))
    thinned = api.thin(values)
    assert len(thinned) == api.MAX_POINTS
    assert thinned[0] == 0 and thinned[-1] == 999
    assert api.thin([3, 2, 1]) == [3, 2, 1]


def test_body_splits_off_a_catalog():
    circuit, catalog = api.split_body("name x\n@catalog\nwire 1 0 0 0\n")
    assert circuit == "name x\n"
    assert catalog == "wire 1 0 0 0\n"
    assert api.split_body("name x\n") == ("name x\n", None)


def test_parse_gives_spec_and_kmap_covers():
    status, data = api.handle("POST", "/api/parse", HALF_ADDER)
    assert status == 200
    spec = data["spec"]
    assert spec["inputs"] == ["A", "B"]
    assert spec["on"]["C"] == [3]
    assert data["minimize"]["C"]["cover"] == [[3, 0]]
    assert [3, 0] in data["minimize"]["C"]["primes"]


def test_parse_error_names_the_line():
    status, data = api.handle("POST", "/api/parse", "name x\ninputs A\noutputs F\nexpr F = A &\n")
    assert status == 400
    assert "line 4" in data["error"]


def test_solve_result_has_every_part():
    status, r = api.handle("POST", "/api/solve?gates=sop&time=5", HALF_ADDER)
    assert status == 200
    for key in ("engine", "seconds", "options", "spec", "minimize", "verified", "proven", "problems", "cost",
                "bill", "circuit", "signals", "chips", "slots", "io", "wires", "stats", "history", "trace", "files"):
        assert key in r, key
    assert r["engine"] == "python"
    assert r["verified"] is True
    assert set(r["files"]) == {"guide.txt", "board.svg", "stats.txt"}
    assert r["cost"]["total"] == pytest.approx(r["cost"]["chips"] + r["cost"]["wires"] + r["cost"]["risk"])
    assert sum(item["count"] for item in r["bill"]) == len(r["chips"])
    assert len(r["slots"]) == len(r["circuit"]["gates"])
    assert [x["kind"] for x in r["io"]] == ["switch", "switch", "led", "led"]
    names = {s["name"] for s in r["signals"]}
    assert {w["net"] for w in r["wires"]} <= names | {"VCC", "GND"}
    assert r["trace"]["candidates"][0]["sources"] == ["sop"]
    assert r["trace"]["candidates"][0]["outcome"] == "best"
    json.dumps(r)


def test_signal_masks_match_the_spec():
    _, r = api.handle("POST", "/api/solve?gates=sop", HALF_ADDER)
    masks = {s["id"]: s["mask"] for s in r["signals"]}
    assert all(isinstance(m, str) for m in masks.values())
    s_mask = masks[r["circuit"]["outputs"]["S"]]
    assert s_mask == "6"


def test_best_records_every_candidate():
    _, r = api.handle("POST", "/api/solve?gates=best&time=3", HALF_ADDER)
    outcomes = [c["outcome"] for c in r["trace"]["candidates"]]
    assert outcomes.count("best") == 1
    assert "astar" in r["trace"]
    assert r["trace"]["cgp_history"]


def test_catalog_override_changes_the_price():
    catalog = api.DEFAULT_CATALOG_TEXT.replace("chip 7486 XOR 100", "chip 7486 XOR 37")
    _, r = api.handle("POST", "/api/solve?gates=formula", "name x\ninputs A B\noutputs F\nexpr F = A^B\n"
                      + "@catalog\n" + catalog)
    assert r["cost"]["chips"] == pytest.approx(37)


def test_board_full_is_422():
    text = circuit_path("parity_even_4").read_text(encoding="utf-8")
    status, data = api.handle("POST", "/api/solve?gates=canonical", text)
    assert status == 422
    assert "error" in data


def test_library_lists_the_ten_circuits():
    status, items = api.handle("GET", "/api/library", "")
    assert status == 200
    assert [x["id"] for x in items] == TEN
    full = items[TEN.index("full_adder")]
    assert full["title"].startswith("Full adder")
    assert full["spec"]["outputs"] == ["S", "Cout"]


def test_info_lists_chips_and_methods():
    _, info = api.handle("GET", "/api/info", "")
    assert info["engine"] == "python"
    assert info["limits"] == {"inputs": 6, "outputs": 8}
    assert {c["part"] for c in info["chips"]} >= {"7400", "7404"}
    assert info["gates"][0] == "best"


def test_unknown_path_is_404():
    assert api.handle("GET", "/api/nothing", "")[0] == 404
    assert api.handle("GET", "/api/cached?id=../secret", "")[0] == 404


def test_server_answers_over_http():
    server = make_server("127.0.0.1", 0)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    base = f"http://127.0.0.1:{server.server_address[1]}"
    try:
        with urllib.request.urlopen(base + "/") as page:
            assert b"Breadboard Studio" in page.read()
        request = urllib.request.Request(base + "/api/solve?gates=sop", data=HALF_ADDER.encode("utf-8"),
                                         method="POST")
        with urllib.request.urlopen(request) as answer:
            assert json.loads(answer.read())["verified"] is True
        with pytest.raises(urllib.error.HTTPError) as err:
            urllib.request.urlopen(base + "/../bbopt/model.py")
        assert err.value.code == 404
    finally:
        server.shutdown()
        server.server_close()


def test_six_input_parity_solves_with_hex_masks():
    text = "name parity_6\ninputs A B C D E F\noutputs P\nexpr P = A ^ B ^ C ^ D ^ E ^ F\n"
    status, r = api.handle("POST", "/api/solve?gates=formula", text)
    assert status == 200
    assert r["verified"] is True
    assert len(r["chips"]) == 2
    p_mask = int(r["signals"][r["circuit"]["outputs"]["P"]]["mask"], 16)
    assert p_mask == sum(1 << row for row in range(64) if bin(row).count("1") % 2)

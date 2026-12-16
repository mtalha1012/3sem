import json

import pytest

from studio import manual


# Turn nodes and links into the text the page sends
def body(nodes, links):
    return json.dumps({"nodes": nodes, "links": links})


def test_good_request_is_read():
    cpus, links = manual.parse_manual(body([10, 20, 5.5], [[0, 1, 10], [2, 1, 5]]))
    assert cpus == [10.0, 20.0, 5.5]
    assert links == [(0, 1, 10.0), (1, 2, 5.0)]


@pytest.mark.parametrize("nodes, links", [
    ([10], []),
    ([10] * (manual.MAX_NODES + 1), []),
    ([10, 10, 10], [[0, 1, 5]]),
    ([10, 10], [[0, 0, 5]]),
    ([10, 10], [[0, 1, 5], [1, 0, 5]]),
    ([10, 10], [[0, 2, 5]]),
    ([0, 10], [[0, 1, 5]]),
    ([10, "x"], [[0, 1, 5]]),
    ([True, 10], [[0, 1, 5]]),
    ([10, 10], [[0, 1, 0]]),
    ([10, 10], [[0, 1, manual.MAX_VALUE + 1]]),
    ([10, 10], [[0, 1]]),
])
def test_bad_request_is_refused(nodes, links):
    with pytest.raises(manual.ManualError):
        manual.parse_manual(body(nodes, links))


def test_text_that_is_not_json_is_refused():
    with pytest.raises(manual.ManualError):
        manual.parse_manual("{broken")

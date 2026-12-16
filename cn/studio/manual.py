import json
import math

# The most virtual nodes a hand made request may have
MAX_NODES = 20
# The largest CPU or bandwidth demand that can be typed
MAX_VALUE = 100


# A request typed by hand that breaks a rule, answered with status 400
class ManualError(ValueError):
    pass


# Read one demand, a number above zero and not above the limit
def read_demand(value, what):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        raise ManualError(f"{what} must be a number")
    if not 0 < value <= MAX_VALUE:
        raise ManualError(f"{what} must be above 0 and at most {MAX_VALUE}")
    return float(value)


# Check that every virtual node can be reached from the first one
def connected(count, links):
    near = {i: [] for i in range(count)}
    for a, b, _ in links:
        near[a].append(b)
        near[b].append(a)
    seen = {0}
    todo = [0]
    while todo:
        for other in near[todo.pop()]:
            if other not in seen:
                seen.add(other)
                todo.append(other)
    return len(seen) == count


# Turn the JSON text from the page into the CPU of each node and the links, raise ManualError on any mistake
def parse_manual(body):
    try:
        data = json.loads(body or "{}")
    except ValueError:
        raise ManualError("The request is not valid JSON")
    if not isinstance(data, dict) or not isinstance(data.get("nodes"), list) or not isinstance(data.get("links"), list):
        raise ManualError("Send nodes and links as two lists")
    if not 2 <= len(data["nodes"]) <= MAX_NODES:
        raise ManualError(f"A request needs between 2 and {MAX_NODES} virtual nodes")
    cpus = [read_demand(v, f"CPU of v{i}") for i, v in enumerate(data["nodes"])]
    links = []
    seen = set()
    for item in data["links"]:
        if not isinstance(item, list) or len(item) != 3:
            raise ManualError("Each link needs two nodes and a bandwidth")
        a, b, bw = item
        if any(isinstance(x, bool) or not isinstance(x, int) for x in (a, b)):
            raise ManualError("Link ends must be node numbers")
        if not (0 <= a < len(cpus) and 0 <= b < len(cpus)):
            raise ManualError(f"Link v{a} to v{b} uses a node that does not exist")
        if a == b:
            raise ManualError(f"Link v{a} to v{a} joins a node to itself")
        key = (min(a, b), max(a, b))
        if key in seen:
            raise ManualError(f"Link v{key[0]} to v{key[1]} is listed twice")
        seen.add(key)
        links.append((key[0], key[1], read_demand(bw, f"Bandwidth of v{key[0]} to v{key[1]}")))
    if not connected(len(cpus), links):
        raise ManualError("Every virtual node must be linked to the others, directly or through other nodes")
    return cpus, links

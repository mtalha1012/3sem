from collections import deque

from .board import GND_STRIP, VCC_STRIP, hole_name, is_rail, pin_hole, strip_of
from .dsu import DSU
from .model import Catalog, Spec
from .netlist import gate_value
from .place import Placement
from .truth import full_mask, var_mask
from .wire import STRIP_SIZE, Wiring


# Check the physical build and list every problem in plain words
# It only looks at chips, wires, switches and LEDs, never at the logic circuit
def verify(spec: Spec, p: Placement, w: Wiring, cat: Catalog) -> tuple[bool, list[str]]:
    problems: list[str] = []
    n = spec.n
    full = full_mask(n)

    # Step 1, no hole holds two things and no strip holds more than five
    holes = [pin_hole(ch.col, k) for ch in p.chips for k in range(1, 15)]
    holes += list(w.io_hole.values())
    holes += [x.a for x in w.wires] + [x.b for x in w.wires]
    seen = set()
    per_strip: dict = {}
    for h in holes:
        if h in seen:
            problems.append(f"hole {hole_name(h)} is used twice")
        seen.add(h)
        s = strip_of(h)
        if not is_rail(s):
            per_strip[s] = per_strip.get(s, 0) + 1
    for s, count in per_strip.items():
        if count > STRIP_SIZE:
            problems.append(f"strip {s} holds {count} things but has only {STRIP_SIZE} holes")

    # Step 2, join strips that wires connect, each group is one net
    dsu = DSU()
    for x in w.wires:
        dsu.union(strip_of(x.a), strip_of(x.b))
    vcc = dsu.find(VCC_STRIP)
    gnd = dsu.find(GND_STRIP)

    # Step 3, find the drivers of each net
    gates = []
    drivers: dict = {}
    for ci, chip in enumerate(p.chips):
        kind = cat.chips[chip.part].kind
        for si, slot in enumerate(cat.chips[chip.part].slots):
            out = dsu.find(strip_of(pin_hole(chip.col, slot.output)))
            ins = [dsu.find(strip_of(pin_hole(chip.col, pin))) for pin in slot.inputs]
            gates.append((ci, si, kind, ins, out))
            drivers.setdefault(out, []).append(f"chip {ci + 1} pin {slot.output}")
    switch_net = {}
    for i, name in enumerate(spec.inputs):
        net = dsu.find(p.io_strip[name])
        switch_net[net] = i
        drivers.setdefault(net, []).append(f"switch {name}")
    drivers.setdefault(vcc, []).append("VCC rail")
    drivers.setdefault(gnd, []).append("GND rail")
    for net, who in drivers.items():
        if len(who) > 1:
            problems.append("short between " + " and ".join(who))

    # Every chip needs power on pin 14 and ground on pin 7
    for ci, chip in enumerate(p.chips):
        if dsu.find(strip_of(pin_hole(chip.col, 14))) != vcc:
            problems.append(f"chip {ci + 1} pin 14 is not on VCC")
        if dsu.find(strip_of(pin_hole(chip.col, 7))) != gnd:
            problems.append(f"chip {ci + 1} pin 7 is not on GND")

    # A gate input on a net with no driver is floating
    for ci, si, kind, ins, out in gates:
        for k, net in enumerate(ins):
            if net not in drivers:
                pin = cat.chips[p.chips[ci].part].slots[si].inputs[k]
                problems.append(f"chip {ci + 1} pin {pin} is floating")
    for name in spec.outputs:
        if dsu.find(p.io_strip[name]) not in drivers:
            problems.append(f"LED {name} is not driven")

    # Step 4, order the gates with Kahn topological sort over nets
    readers: dict = {}
    for k, (_, _, _, ins, _) in enumerate(gates):
        for net in set(ins):
            readers.setdefault(net, []).append(k)
    waiting = [0] * len(gates)
    makers = {out: k for k, (_, _, _, _, out) in enumerate(gates)}
    for k, (_, _, _, ins, _) in enumerate(gates):
        waiting[k] = len({net for net in ins if net in makers})
    queue = deque(k for k in range(len(gates)) if waiting[k] == 0)
    order = []
    while queue:
        k = queue.popleft()
        order.append(k)
        for reader in readers.get(gates[k][4], []):
            waiting[reader] -= 1
            if waiting[reader] == 0:
                queue.append(reader)
    if len(order) < len(gates):
        problems.append("the gates form a loop")
        return False, problems

    # Step 5, simulate every input row at once with bit masks
    value: dict = {vcc: full, gnd: 0}
    for net, i in switch_net.items():
        value[net] = var_mask(i, n)
    for k in order:
        _, _, kind, ins, out = gates[k]
        x = value.get(ins[0], 0)
        y = value.get(ins[1], 0) if len(ins) > 1 else 0
        value[out] = gate_value(kind, x, y, full)
    for name in spec.outputs:
        got = value.get(dsu.find(p.io_strip[name]), 0)
        care = full & ~spec.dc[name]
        wrong = (got ^ spec.on[name]) & care
        if wrong:
            rows = [r for r in range(1 << n) if wrong >> r & 1]
            problems.append(f"LED {name} is wrong on rows {rows[:8]}")
    return not problems, problems

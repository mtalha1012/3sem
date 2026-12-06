#include "src/verify.h"

#include "ds/dsu.h"
#include "ds/hash_map.h"
#include "ds/hash_set.h"
#include "ds/queue.h"
#include "src/netlist.h"
#include "src/truth.h"

// Total number of strips, two rails plus two halves of every column
static const int STRIP_COUNT = 2 + 2 * (COLUMNS + 1);

int strip_number(const Strip& s) {
    if (s == VCC_STRIP) {
        return 0;
    }
    if (s == GND_STRIP) {
        return 1;
    }
    return 2 + s.col * 2 + (s.half == 'b' ? 1 : 0);
}

// One gate slot as seen on the board, its kind and the nets of its pins
struct BoardGate {
    int chip;
    int slot;
    Kind kind;
    Vec<int> ins;
    int out;
};

VerifyResult verify(const Spec& spec, const Placement& p, const Wiring& w, const Catalog& cat) {
    VerifyResult r;
    int n = spec.n();
    uint32_t full = full_mask(n);

    // Step 1, no hole holds two things and no strip holds more than five
    Vec<Hole> holes;
    for (const PlacedChip& ch : p.chips) {
        for (int k = 1; k <= 14; k++) {
            holes.push(pin_hole(ch.col, k));
        }
    }
    for (const Hole& h : w.io_hole.values()) {
        holes.push(h);
    }
    for (const Wire& x : w.wires) {
        holes.push(x.a);
    }
    for (const Wire& x : w.wires) {
        holes.push(x.b);
    }
    HashSet<Hole> seen;
    HashMap<Strip, int> per_strip;
    for (const Hole& h : holes) {
        if (!seen.insert(h)) {
            r.problems.push("hole " + hole_name(h) + " is used twice");
        }
        Strip s = strip_of(h);
        if (!is_rail(s)) {
            per_strip[s] += 1;
        }
    }
    for (const Strip& s : per_strip.keys()) {
        int count = per_strip.get(s);
        if (count > STRIP_SIZE) {
            r.problems.push("strip " + std::to_string(s.col) + (s.half == 't' ? " top" : " bottom") + " holds " +
                            std::to_string(count) + " things but has only " + std::to_string(STRIP_SIZE) + " holes");
        }
    }

    // Step 2, join strips that wires connect, each group is one net
    DSU dsu(STRIP_COUNT);
    for (const Wire& x : w.wires) {
        dsu.unite(strip_number(strip_of(x.a)), strip_number(strip_of(x.b)));
    }
    int vcc = dsu.find(strip_number(VCC_STRIP));
    int gnd = dsu.find(strip_number(GND_STRIP));

    // Net of the strip under a hole
    auto net_of = [&](const Hole& h) { return dsu.find(strip_number(strip_of(h))); };

    // Step 3, find the drivers of each net
    Vec<BoardGate> gates;
    HashMap<int, Vec<std::string>> drivers;
    for (int ci = 0; ci < p.chips.size(); ci++) {
        const ChipType& ct = cat.chips.get(p.chips[ci].part);
        for (int si = 0; si < ct.slots.size(); si++) {
            const Slot& slot = ct.slots[si];
            BoardGate g{ci, si, ct.kind, Vec<int>(), net_of(pin_hole(p.chips[ci].col, slot.output))};
            for (int pin : slot.inputs) {
                g.ins.push(net_of(pin_hole(p.chips[ci].col, pin)));
            }
            gates.push(g);
            drivers[g.out].push("chip " + std::to_string(ci + 1) + " pin " + std::to_string(slot.output));
        }
    }
    HashMap<int, int> switch_net;
    for (int i = 0; i < spec.inputs.size(); i++) {
        int net = dsu.find(strip_number(p.io_strip.get(spec.inputs[i])));
        switch_net.put(net, i);
        drivers[net].push("switch " + spec.inputs[i]);
    }
    drivers[vcc].push("VCC rail");
    drivers[gnd].push("GND rail");
    for (const Vec<std::string>& who : drivers.values()) {
        if (who.size() > 1) {
            std::string text = "short between " + who[0];
            for (int k = 1; k < who.size(); k++) {
                text += " and " + who[k];
            }
            r.problems.push(text);
        }
    }

    // Every chip needs power on pin 14 and ground on pin 7
    for (int ci = 0; ci < p.chips.size(); ci++) {
        if (net_of(pin_hole(p.chips[ci].col, 14)) != vcc) {
            r.problems.push("chip " + std::to_string(ci + 1) + " pin 14 is not on VCC");
        }
        if (net_of(pin_hole(p.chips[ci].col, 7)) != gnd) {
            r.problems.push("chip " + std::to_string(ci + 1) + " pin 7 is not on GND");
        }
    }

    // A gate input on a net with no driver is floating
    for (const BoardGate& g : gates) {
        for (int k = 0; k < g.ins.size(); k++) {
            if (!drivers.contains(g.ins[k])) {
                int pin = cat.chips.get(p.chips[g.chip].part).slots[g.slot].inputs[k];
                r.problems.push("chip " + std::to_string(g.chip + 1) + " pin " + std::to_string(pin) + " is floating");
            }
        }
    }
    for (const std::string& name : spec.outputs) {
        if (!drivers.contains(dsu.find(strip_number(p.io_strip.get(name))))) {
            r.problems.push("LED " + name + " is not driven");
        }
    }

    // Step 4, order the gates with Kahn topological sort over nets
    HashMap<int, Vec<int>> readers;
    HashMap<int, int> makers;
    for (int k = 0; k < gates.size(); k++) {
        makers.put(gates[k].out, k);
    }
    Vec<int> waiting;
    waiting.resize(gates.size(), 0);
    for (int k = 0; k < gates.size(); k++) {
        HashSet<int> distinct;
        for (int net : gates[k].ins) {
            if (distinct.insert(net)) {
                readers[net].push(k);
                if (makers.contains(net)) {
                    waiting[k]++;
                }
            }
        }
    }
    Queue<int> queue;
    for (int k = 0; k < gates.size(); k++) {
        if (waiting[k] == 0) {
            queue.push(k);
        }
    }
    Vec<int> order;
    while (!queue.empty()) {
        int k = queue.pop();
        order.push(k);
        const Vec<int>* list = readers.find(gates[k].out);
        if (list == nullptr) {
            continue;
        }
        for (int reader : *list) {
            waiting[reader]--;
            if (waiting[reader] == 0) {
                queue.push(reader);
            }
        }
    }
    if (order.size() < gates.size()) {
        r.problems.push("the gates form a loop");
        r.ok = false;
        return r;
    }

    // Step 5, simulate every input row at once with bit masks
    HashMap<int, uint32_t> value;
    value.put(vcc, full);
    value.put(gnd, 0);
    for (int net : switch_net.keys()) {
        value.put(net, var_mask(switch_net.get(net), n));
    }
    for (int k : order) {
        const BoardGate& g = gates[k];
        uint32_t x = value.get_or(g.ins[0], 0);
        uint32_t y = g.ins.size() > 1 ? value.get_or(g.ins[1], 0) : 0;
        value.put(g.out, gate_value(g.kind, x, y, full));
    }
    for (int k = 0; k < spec.outputs.size(); k++) {
        uint32_t got = value.get_or(dsu.find(strip_number(p.io_strip.get(spec.outputs[k]))), 0);
        uint32_t care = full & ~spec.dc[k];
        uint32_t wrong = (got ^ spec.on[k]) & care;
        if (wrong != 0) {
            std::string rows;
            int shown = 0;
            for (int row = 0; row < (1 << n) && shown < 8; row++) {
                if ((wrong >> row) & 1) {
                    rows += (shown == 0 ? "" : ", ") + std::to_string(row);
                    shown++;
                }
            }
            r.problems.push("LED " + spec.outputs[k] + " is wrong on rows [" + rows + "]");
        }
    }
    r.ok = r.problems.empty();
    return r;
}

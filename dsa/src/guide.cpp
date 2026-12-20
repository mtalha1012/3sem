#include "src/guide.h"

#include <cstdio>

#include "ds/sort.h"
#include "src/text.h"
#include "src/wire.h"

std::string slot_text(const Build& b, int gi) {
    const Circuit& c = b.circuit;
    HashMap<int, std::string> names = signal_names(c, b.spec);
    const Gate& g = c.gates[gi];
    std::string out = names.get(c.n_inputs + gi);
    if (g.kind == NOT) {
        return out + " = NOT " + names.get(g.a);
    }
    return out + " = " + names.get(g.a) + " " + kind_name(g.kind) + " " + names.get(g.b);
}

// A step number right aligned in three characters, like Python format with width 3
static std::string step_number(int k) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%3d", k);
    return buffer;
}

void write_guide(const Build& b, const std::string& path) {
    write_file_text(path, guide_text(b));
}

std::string guide_text(const Build& b) {
    const Circuit& c = b.circuit;
    const Placement& p = b.placement;
    const Wiring& w = b.wiring;
    HashMap<int, std::string> names = signal_names(c, b.spec);
    Vec<std::string> lines;
    lines.push("Wiring guide for " + b.spec.name);
    lines.push("");
    lines.push(std::string("Verified: ") + (b.verified ? "yes" : "NO"));
    for (const std::string& problem : b.problems) {
        lines.push("  problem: " + problem);
    }
    lines.push("Chips: " + std::to_string(p.chips.size()) + ", wires: " + std::to_string(w.wires.size()) +
               ", total wire length: " + short_number(total_length(w)) + " holes");
    lines.push("Cost: " + fixed(b.cost.total(), 2) + " PKR (chips " + fixed(b.cost.chips, 2) + ", wires " +
               fixed(b.cost.wires, 2) + ", risk " + fixed(b.cost.risk, 2) + ")");
    if (b.cost.risk != 0) {
        lines.push(ASSUMPTION_NOTE);
    }
    lines.push("");
    Vec<std::string> steps;
    steps.push("Join the top outer rail to the bottom outer rail, and the top inner rail to the bottom inner rail, at the "
               "right edge of the board. The outer rails are the plus rails and the inner rails next to the chips are the "
               "minus rails.");
    steps.push("Connect the 5 V supply to an outer rail and 0 V to an inner rail. Do not switch it on yet. The red and "
               "blue lines printed on the board do not matter.");
    // Chips from left to right
    Vec<int> by_col;
    for (int ci = 0; ci < p.chips.size(); ci++) {
        by_col.push(ci);
    }
    sort_vec(by_col, [&](int a, int b2) { return p.chips[a].col < p.chips[b2].col; });
    for (int ci : by_col) {
        const PlacedChip& chip = p.chips[ci];
        steps.push("Chip " + std::to_string(ci + 1) + ": push a " + chip.part +
                   " across the centre gap with the notch to the left, pin 1 in hole " +
                   hole_name(pin_hole(chip.col, 1)) + " and pin 14 in hole " + hole_name(pin_hole(chip.col, 14)) + ".");
    }
    for (const Wire& x : w.wires) {
        if (x.net == "VCC" || x.net == "GND") {
            steps.push("Power wire (" + x.net + "): from " + hole_name(x.a) + " to " + hole_name(x.b) + ".");
        }
    }
    for (const Wire& x : w.wires) {
        if (x.net != "VCC" && x.net != "GND") {
            steps.push("Signal wire (" + x.net + "): from " + hole_name(x.a) + " to " + hole_name(x.b) + ", length " +
                       short_number(wire_length(x)) + ".");
        }
    }
    for (const std::string& name : b.spec.inputs) {
        steps.push("Switch " + name + ": plug its output lead into hole " + hole_name(w.io_hole.get(name)) +
                   ". Up gives 1 (5 V), down gives 0 (0 V).");
    }
    for (const std::string& name : b.spec.outputs) {
        steps.push("LED " + name + ": plug the long lead into hole " + hole_name(w.io_hole.get(name)) +
                   " and the short lead through a 330 ohm resistor to a minus rail.");
    }
    steps.push("Switch the supply on and test every row of the truth table with the switches.");
    for (int k = 0; k < steps.size(); k++) {
        lines.push(step_number(k + 1) + ". " + steps[k]);
    }
    lines.push("");
    lines.push("What each chip slot does");
    // Gates in order of their chip and slot
    Vec<int> gates = p.slot_of.keys();
    sort_vec(gates, [&](int a, int b2) { return p.slot_of.get(a) < p.slot_of.get(b2); });
    for (int gi : gates) {
        SlotRef ref = p.slot_of.get(gi);
        std::string morph = p.morphed.contains(gi) ? " (used as NOT)" : "";
        lines.push("  chip " + std::to_string(ref.chip + 1) + " (" + p.chips[ref.chip].part + ") slot " +
                   std::to_string(ref.slot + 1) + morph + ": " + slot_text(b, gi));
    }
    bool inside = false;
    for (int sid = c.n_inputs; sid < c.n_inputs + c.gates.size(); sid++) {
        inside = inside || names.get(sid) == "n" + std::to_string(sid);
    }
    if (inside) {
        lines.push("Signals named n and a number are inside the circuit and have no LED.");
    }
    lines.push("Unused gate inputs are wired to GND.");
    std::string text;
    for (const std::string& line : lines) {
        text += line + "\n";
    }
    return text;
}

#include "src/cost.h"

#include <stdexcept>

CostBreakdown cost(const Placement& p, const Wiring& w, const Catalog& cat, const std::string& mode) {
    CostBreakdown b;
    for (const PlacedChip& ch : p.chips) {
        b.chips += cat.chips.get(ch.part).price;
    }
    int length = 0;
    for (const Wire& x : w.wires) {
        length += wire_length(x);
    }
    b.wires = cat.wire.price_per_wire * w.wires.size() + cat.wire.price_per_hole * length;
    if (mode == "expected") {
        double chip_fail = 0;
        for (const PlacedChip& ch : p.chips) {
            chip_fail += cat.chips.get(ch.part).p_fail;
        }
        b.risk = chip_fail * cat.wire.repair_cost;
        b.risk += w.wires.size() * cat.wire.p_fail * cat.wire.repair_cost;
    } else if (mode != "price") {
        throw std::runtime_error("unknown cost mode " + mode);
    }
    return b;
}

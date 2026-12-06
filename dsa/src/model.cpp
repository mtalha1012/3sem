#include "src/model.h"

#include <stdexcept>

// Gate kind names in Kind order
static const char* KIND_NAMES[KIND_COUNT] = {"AND", "OR", "NAND", "NOR", "XOR", "NOT"};

const char* kind_name(Kind kind) {
    return KIND_NAMES[kind];
}

bool kind_from_name(const std::string& name, Kind& kind) {
    for (int k = 0; k < KIND_COUNT; k++) {
        if (name == KIND_NAMES[k]) {
            kind = static_cast<Kind>(k);
            return true;
        }
    }
    return false;
}

bool is_symmetric(Kind kind) {
    return kind != NOT;
}

// Cheapest chip of the kind, ties broken by part number
const ChipType& Catalog::by_kind(Kind kind) const {
    const ChipType* best = nullptr;
    for (int s = 0; s < chips.slots(); s++) {
        if (!chips.alive(s)) {
            continue;
        }
        const ChipType& c = chips.value_at(s);
        if (c.kind != kind) {
            continue;
        }
        if (best == nullptr || c.price < best->price || (c.price == best->price && c.part < best->part)) {
            best = &c;
        }
    }
    if (best == nullptr) {
        throw std::runtime_error(std::string("no chip holds ") + kind_name(kind) + " gates");
    }
    return *best;
}

bool Catalog::has_kind(Kind kind) const {
    for (int s = 0; s < chips.slots(); s++) {
        if (chips.alive(s) && chips.value_at(s).kind == kind) {
            return true;
        }
    }
    return false;
}

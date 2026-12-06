#include "src/catalog.h"

#include <stdexcept>

#include "src/text.h"

Slot parse_slot(const std::string& word) {
    Vec<std::string> sides = split_on(word, '>');
    if (sides.size() != 2) {
        throw std::runtime_error("bad slot '" + word + "'");
    }
    Slot slot;
    for (const std::string& pin : split_on(sides[0], ',')) {
        slot.inputs.push(parse_int(pin));
    }
    slot.output = parse_int(sides[1]);
    return slot;
}

// Header of one chip line, kept until its slots line is read
struct ChipHead {
    Kind kind = AND;
    double price = 0;
    double p_fail = 0;
};

Catalog load_catalog(const std::string& path) {
    return parse_catalog(read_file_text(path), base_name(path));
}

Catalog parse_catalog(const std::string& text, const std::string& label) {
    HashMap<std::string, ChipHead> heads;
    HashMap<std::string, Vec<Slot>> slots;
    Catalog cat;
    bool has_wire = false;
    Vec<std::string> lines = split_lines(text);
    for (int number = 1; number <= lines.size(); number++) {
        std::string line = drop_comment(lines[number - 1]);
        if (line.empty()) {
            continue;
        }
        Vec<std::string> words = split_words(line);
        try {
            if (words[0] == "chip") {
                if (words.size() < 5) {
                    throw std::runtime_error("chip needs part, kind, price and failure chance");
                }
                ChipHead head;
                if (!kind_from_name(words[2], head.kind)) {
                    throw std::runtime_error("unknown gate kind '" + words[2] + "'");
                }
                head.price = parse_double(words[3]);
                head.p_fail = parse_double(words[4]);
                heads.put(words[1], head);
            } else if (words[0] == "slots") {
                if (words.size() < 2) {
                    throw std::runtime_error("slots needs a part number");
                }
                Vec<Slot> list;
                for (int i = 2; i < words.size(); i++) {
                    list.push(parse_slot(words[i]));
                }
                slots.put(words[1], list);
            } else if (words[0] == "wire") {
                if (words.size() < 5) {
                    throw std::runtime_error("wire needs four numbers");
                }
                cat.wire.price_per_wire = parse_double(words[1]);
                cat.wire.price_per_hole = parse_double(words[2]);
                cat.wire.p_fail = parse_double(words[3]);
                cat.wire.repair_cost = parse_double(words[4]);
                has_wire = true;
            } else {
                throw std::runtime_error("unknown keyword '" + words[0] + "'");
            }
        } catch (const std::exception& err) {
            throw std::runtime_error(label + " line " + std::to_string(number) + ": " + err.what());
        }
    }
    if (!has_wire) {
        throw std::runtime_error("the chip file needs a wire line");
    }
    for (const std::string& part : heads.keys()) {
        const Vec<Slot>* list = slots.find(part);
        if (list == nullptr) {
            throw std::runtime_error("chip " + part + " has no slots line");
        }
        const ChipHead& head = heads.get(part);
        ChipType chip;
        chip.part = part;
        chip.kind = head.kind;
        chip.slots = *list;
        chip.price = head.price;
        chip.p_fail = head.p_fail;
        cat.chips.put(part, chip);
    }
    return cat;
}

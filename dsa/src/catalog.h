#pragma once

#include <string>

#include "src/model.h"

// The default chip file, relative to the dsa folder
const char* const DEFAULT_CHIPS = "data/chips.txt";

// Read one slot, the input pins then the output pin after the arrow sign
Slot parse_slot(const std::string& word);

// Read the chip file
Catalog load_catalog(const std::string& path = DEFAULT_CHIPS);

// Build a catalog from the text of a chip file, the label names the file in errors
Catalog parse_catalog(const std::string& text, const std::string& label = "chips.txt");

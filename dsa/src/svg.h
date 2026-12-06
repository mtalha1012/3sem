#pragma once

#include <string>

#include "src/build.h"

// Write a top view of the board as an SVG file
void write_svg(const Build& b, const std::string& path);

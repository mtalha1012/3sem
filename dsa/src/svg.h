#pragma once

#include <string>

#include "src/build.h"

// Write a top view of the board as an SVG file
void write_svg(const Build& b, const std::string& path);

// A top view of the board as SVG text
std::string svg_text(const Build& b);

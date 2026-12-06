#pragma once

#include <string>

#include "ds/vec.h"

// Read a text file into lines, without line endings or a trailing carriage return
Vec<std::string> read_lines(const std::string& path);

// Remove spaces and tabs from both ends
std::string strip(const std::string& s);

// Cut a line at the first hash sign and strip what is left
std::string drop_comment(const std::string& line);

// Split on runs of spaces and tabs, like Python split with no argument
Vec<std::string> split_words(const std::string& s);

// Split on one separator character, keeping empty parts
Vec<std::string> split_on(const std::string& s, char sep);

// True when the text is one or more digits
bool is_digits(const std::string& s);

// Read a whole decimal number or throw with a clear message
int parse_int(const std::string& s);
double parse_double(const std::string& s);

// The file name without its folders
std::string base_name(const std::string& path);

// A number with a fixed count of decimals, like Python format
std::string fixed(double x, int decimals);

#pragma once

#include <string>

#include "ds/vec.h"

// Read a text file into lines, without line endings or a trailing carriage return
Vec<std::string> read_lines(const std::string& path);

// Split text into lines the same way read lines does
Vec<std::string> split_lines(const std::string& text);

// Read a whole file as it is, throws when it cannot be opened
std::string read_file_text(const std::string& path);

// Write text to a file as it is, throws when it cannot be written
void write_file_text(const std::string& path, const std::string& text);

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

// A number with at most two decimals and no zeros at the end, so whole numbers stay short
std::string short_number(double x);

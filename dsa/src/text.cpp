#include "src/text.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>

Vec<std::string> read_lines(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open " + path);
    }
    Vec<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push(line);
    }
    return lines;
}

Vec<std::string> split_lines(const std::string& text) {
    std::istringstream in(text);
    Vec<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push(line);
    }
    return lines;
}

std::string read_file_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open " + path);
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

void write_file_text(const std::string& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        throw std::runtime_error("cannot write " + path);
    }
    out << text;
}

// True for the characters Python split treats as spaces on our files
static bool is_space(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v';
}

std::string strip(const std::string& s) {
    size_t start = 0;
    size_t end = s.size();
    while (start < end && is_space(s[start])) {
        start++;
    }
    while (end > start && is_space(s[end - 1])) {
        end--;
    }
    return s.substr(start, end - start);
}

std::string drop_comment(const std::string& line) {
    size_t hash = line.find('#');
    return strip(hash == std::string::npos ? line : line.substr(0, hash));
}

Vec<std::string> split_words(const std::string& s) {
    Vec<std::string> words;
    std::string word;
    for (char ch : s) {
        if (is_space(ch)) {
            if (!word.empty()) {
                words.push(word);
                word.clear();
            }
        } else {
            word += ch;
        }
    }
    if (!word.empty()) {
        words.push(word);
    }
    return words;
}

Vec<std::string> split_on(const std::string& s, char sep) {
    Vec<std::string> parts;
    std::string part;
    for (char ch : s) {
        if (ch == sep) {
            parts.push(part);
            part.clear();
        } else {
            part += ch;
        }
    }
    parts.push(part);
    return parts;
}

bool is_digits(const std::string& s) {
    if (s.empty()) {
        return false;
    }
    for (char ch : s) {
        if (ch < '0' || ch > '9') {
            return false;
        }
    }
    return true;
}

int parse_int(const std::string& s) {
    std::string t = strip(s);
    bool negative = !t.empty() && t[0] == '-';
    std::string digits = negative || (!t.empty() && t[0] == '+') ? t.substr(1) : t;
    if (!is_digits(digits) || digits.size() > 9) {
        throw std::runtime_error("invalid number '" + s + "'");
    }
    int value = std::atoi(digits.c_str());
    return negative ? -value : value;
}

double parse_double(const std::string& s) {
    std::string t = strip(s);
    if (t.empty()) {
        throw std::runtime_error("invalid number '" + s + "'");
    }
    char* end = nullptr;
    double value = std::strtod(t.c_str(), &end);
    if (end != t.c_str() + t.size()) {
        throw std::runtime_error("invalid number '" + s + "'");
    }
    return value;
}

std::string base_name(const std::string& path) {
    size_t cut = path.find_last_of("/\\");
    return cut == std::string::npos ? path : path.substr(cut + 1);
}

std::string fixed(double x, int decimals) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, x);
    return buffer;
}

std::string short_number(double x) {
    std::string s = fixed(x, 2);
    while (s.back() == '0') {
        s.pop_back();
    }
    if (s.back() == '.') {
        s.pop_back();
    }
    return s;
}

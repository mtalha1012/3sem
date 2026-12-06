#include "src/json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

std::string json_quote(const std::string& s) {
    std::string out = "\"";
    for (char ch : s) {
        unsigned char code = static_cast<unsigned char>(ch);
        if (ch == '"') {
            out += "\\\"";
        } else if (ch == '\\') {
            out += "\\\\";
        } else if (ch == '\n') {
            out += "\\n";
        } else if (ch == '\r') {
            out += "\\r";
        } else if (ch == '\t') {
            out += "\\t";
        } else if (code < 0x20) {
            // Any other control character is written as its number in hex
            char buffer[8];
            std::snprintf(buffer, sizeof(buffer), "\\u%04x", code);
            out += buffer;
        } else {
            out += ch;
        }
    }
    return out + "\"";
}

std::string json_number(double x) {
    if (!std::isfinite(x)) {
        return "null";
    }
    // Fifteen digits are enough for most numbers, seventeen always read back exactly
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.15g", x);
    if (std::strtod(buffer, nullptr) != x) {
        std::snprintf(buffer, sizeof(buffer), "%.17g", x);
    }
    return buffer;
}

std::string json_error(const std::string& message) {
    JsonWriter w;
    w.begin_object();
    w.string_field("error", message);
    w.end_object();
    return w.text();
}

void JsonWriter::before_item() {
    if (after_key_) {
        after_key_ = false;
        return;
    }
    if (first_.empty()) {
        return;
    }
    if (first_.back()) {
        first_.back() = false;
    } else {
        out_ += ",";
    }
}

void JsonWriter::begin_object() {
    before_item();
    out_ += "{";
    first_.push(true);
}

void JsonWriter::end_object() {
    out_ += "}";
    first_.pop();
}

void JsonWriter::begin_array() {
    before_item();
    out_ += "[";
    first_.push(true);
}

void JsonWriter::end_array() {
    out_ += "]";
    first_.pop();
}

void JsonWriter::key(const std::string& name) {
    before_item();
    out_ += json_quote(name) + ":";
    after_key_ = true;
}

void JsonWriter::string_value(const std::string& s) {
    before_item();
    out_ += json_quote(s);
}

void JsonWriter::number(double x) {
    before_item();
    out_ += json_number(x);
}

void JsonWriter::integer(long long x) {
    before_item();
    out_ += std::to_string(x);
}

void JsonWriter::boolean(bool b) {
    before_item();
    out_ += b ? "true" : "false";
}

void JsonWriter::null_value() {
    before_item();
    out_ += "null";
}

void JsonWriter::string_field(const std::string& name, const std::string& s) {
    key(name);
    string_value(s);
}

void JsonWriter::number_field(const std::string& name, double x) {
    key(name);
    number(x);
}

void JsonWriter::int_field(const std::string& name, long long x) {
    key(name);
    integer(x);
}

void JsonWriter::bool_field(const std::string& name, bool b) {
    key(name);
    boolean(b);
}

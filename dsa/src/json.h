#pragma once

#include <string>

#include "ds/vec.h"

// Text in double quotes with the characters JSON does not allow escaped
std::string json_quote(const std::string& s);

// The shortest text that reads back as the same number, null for NaN and infinity
std::string json_number(double x);

// A whole error answer, like the error object of the Python version
std::string json_error(const std::string& message);

// Builds JSON text one piece at a time and adds the commas by itself
// Inside an object call key and then one value, inside an array call only values
class JsonWriter {
public:
    void begin_object();
    void end_object();
    void begin_array();
    void end_array();

    // The name of the next value inside an object
    void key(const std::string& name);

    // One value
    void string_value(const std::string& s);
    void number(double x);
    void integer(long long x);
    void boolean(bool b);
    void null_value();

    // A key and its value in one call
    void string_field(const std::string& name, const std::string& s);
    void number_field(const std::string& name, double x);
    void int_field(const std::string& name, long long x);
    void bool_field(const std::string& name, bool b);

    // The JSON written so far
    const std::string& text() const { return out_; }

private:
    std::string out_;
    // One flag per open object or array, true until its first item is written
    Vec<bool> first_;
    // True right after a key, when the value needs no comma
    bool after_key_ = false;

    // Add a comma when this is not the first item
    void before_item();
};

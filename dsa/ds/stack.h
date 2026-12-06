#pragma once

#include <stdexcept>

#include "ds/vec.h"

// Last in first out, on top of Vec
template <typename T>
class Stack {
public:
    void push(const T& x) { items_.push(x); }

    T pop() {
        if (items_.empty()) {
            throw std::out_of_range("pop from an empty Stack");
        }
        T x = items_.back();
        items_.pop();
        return x;
    }

    T& top() { return items_.back(); }
    bool empty() const { return items_.empty(); }
    int size() const { return items_.size(); }

private:
    Vec<T> items_;
};

#pragma once

#include <stdexcept>

#include "ds/vec.h"

// First in first out, as a ring buffer that doubles when full
template <typename T>
class Queue {
public:
    Queue() : head_(0), count_(0) { ring_.resize(4); }

    void push(const T& x) {
        if (count_ == ring_.size()) {
            grow();
        }
        ring_[(head_ + count_) % ring_.size()] = x;
        count_++;
    }

    T pop() {
        if (count_ == 0) {
            throw std::out_of_range("pop from an empty Queue");
        }
        T x = ring_[head_];
        ring_[head_] = T();
        head_ = (head_ + 1) % ring_.size();
        count_--;
        return x;
    }

    T& front() { return ring_[head_]; }
    bool empty() const { return count_ == 0; }
    int size() const { return count_; }

private:
    Vec<T> ring_;
    int head_;
    int count_;

    // Copy the items in order into a ring twice as big
    void grow() {
        Vec<T> bigger;
        bigger.resize(ring_.size() * 2);
        for (int i = 0; i < count_; i++) {
            bigger[i] = ring_[(head_ + i) % ring_.size()];
        }
        ring_.swap(bigger);
        head_ = 0;
    }
};

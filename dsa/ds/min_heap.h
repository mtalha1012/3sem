#pragma once

#include <stdexcept>
#include <utility>

#include "ds/vec.h"

// Compare with the less than operator of the item type
struct DefaultLess {
    template <typename T>
    bool operator()(const T& a, const T& b) const {
        return a < b;
    }
};

// Binary min heap in an array, the smallest item by Less is on top
template <typename T, typename Less = DefaultLess>
class MinHeap {
public:
    MinHeap() {}
    explicit MinHeap(Less less) : less_(less) {}

    void push(const T& x) {
        items_.push(x);
        sift_up(items_.size() - 1);
    }

    T pop() {
        if (items_.empty()) {
            throw std::out_of_range("pop from an empty MinHeap");
        }
        T top = items_[0];
        items_[0] = items_.back();
        items_.pop();
        if (!items_.empty()) {
            sift_down(0);
        }
        return top;
    }

    const T& top() const { return items_[0]; }
    bool empty() const { return items_.empty(); }
    int size() const { return items_.size(); }
    void clear() { items_.clear(); }

private:
    Vec<T> items_;
    Less less_;

    // Move an item up while it is smaller than its parent
    void sift_up(int i) {
        while (i > 0) {
            int parent = (i - 1) / 2;
            if (!less_(items_[i], items_[parent])) {
                break;
            }
            std::swap(items_[i], items_[parent]);
            i = parent;
        }
    }

    // Move an item down while a child is smaller
    void sift_down(int i) {
        int n = items_.size();
        while (true) {
            int left = 2 * i + 1;
            int right = left + 1;
            int smallest = i;
            if (left < n && less_(items_[left], items_[smallest])) {
                smallest = left;
            }
            if (right < n && less_(items_[right], items_[smallest])) {
                smallest = right;
            }
            if (smallest == i) {
                return;
            }
            std::swap(items_[i], items_[smallest]);
            i = smallest;
        }
    }
};

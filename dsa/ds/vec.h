#pragma once

#include <initializer_list>
#include <stdexcept>
#include <utility>

// Growable array that doubles its capacity when it is full
template <typename T>
class Vec {
public:
    Vec() : data_(nullptr), size_(0), cap_(0) {}

    Vec(std::initializer_list<T> items) : Vec() {
        reserve(static_cast<int>(items.size()));
        for (const T& x : items) {
            push(x);
        }
    }

    Vec(const Vec& other) : Vec() {
        reserve(other.size_);
        for (int i = 0; i < other.size_; i++) {
            data_[i] = other.data_[i];
        }
        size_ = other.size_;
    }

    Vec(Vec&& other) noexcept : data_(other.data_), size_(other.size_), cap_(other.cap_) {
        other.data_ = nullptr;
        other.size_ = 0;
        other.cap_ = 0;
    }

    // Copy and swap handles both copy and move assignment
    Vec& operator=(Vec other) {
        swap(other);
        return *this;
    }

    ~Vec() { delete[] data_; }

    void swap(Vec& other) {
        std::swap(data_, other.data_);
        std::swap(size_, other.size_);
        std::swap(cap_, other.cap_);
    }

    // Make room for at least n items without growing again
    void reserve(int n) {
        if (n <= cap_) {
            return;
        }
        T* bigger = new T[n];
        for (int i = 0; i < size_; i++) {
            bigger[i] = std::move(data_[i]);
        }
        delete[] data_;
        data_ = bigger;
        cap_ = n;
    }

    void push(const T& x) {
        if (size_ == cap_) {
            reserve(cap_ == 0 ? 4 : cap_ * 2);
        }
        data_[size_] = x;
        size_++;
    }

    void push(T&& x) {
        if (size_ == cap_) {
            reserve(cap_ == 0 ? 4 : cap_ * 2);
        }
        data_[size_] = std::move(x);
        size_++;
    }

    void pop() {
        if (size_ == 0) {
            throw std::out_of_range("pop from an empty Vec");
        }
        size_--;
        data_[size_] = T();
    }

    T& operator[](int i) { return data_[i]; }
    const T& operator[](int i) const { return data_[i]; }

    // Checked access for places where a bad index is a real risk
    T& at(int i) {
        if (i < 0 || i >= size_) {
            throw std::out_of_range("Vec index out of range");
        }
        return data_[i];
    }

    T& back() { return data_[size_ - 1]; }
    const T& back() const { return data_[size_ - 1]; }
    int size() const { return size_; }
    bool empty() const { return size_ == 0; }

    void clear() {
        for (int i = 0; i < size_; i++) {
            data_[i] = T();
        }
        size_ = 0;
    }

    // Grow or shrink to n items, new items are copies of fill
    void resize(int n, const T& fill = T()) {
        reserve(n);
        for (int i = size_; i < n; i++) {
            data_[i] = fill;
        }
        for (int i = n; i < size_; i++) {
            data_[i] = T();
        }
        size_ = n;
    }

    // Remove the item at i and shift the rest left to keep the order
    void remove_at(int i) {
        for (int j = i; j + 1 < size_; j++) {
            data_[j] = std::move(data_[j + 1]);
        }
        pop();
    }

    // Insert x at i and shift the rest right
    void insert_at(int i, const T& x) {
        push(x);
        for (int j = size_ - 1; j > i; j--) {
            std::swap(data_[j], data_[j - 1]);
        }
    }

    // Position of the first item equal to x, or minus one
    int index_of(const T& x) const {
        for (int i = 0; i < size_; i++) {
            if (data_[i] == x) {
                return i;
            }
        }
        return -1;
    }

    bool contains(const T& x) const { return index_of(x) != -1; }

    T* begin() { return data_; }
    T* end() { return data_ + size_; }
    const T* begin() const { return data_; }
    const T* end() const { return data_ + size_; }

    bool operator==(const Vec& other) const {
        if (size_ != other.size_) {
            return false;
        }
        for (int i = 0; i < size_; i++) {
            if (!(data_[i] == other.data_[i])) {
                return false;
            }
        }
        return true;
    }

    bool operator!=(const Vec& other) const { return !(*this == other); }

    // Compare item by item like a Python tuple
    bool operator<(const Vec& other) const {
        int n = size_ < other.size_ ? size_ : other.size_;
        for (int i = 0; i < n; i++) {
            if (data_[i] < other.data_[i]) {
                return true;
            }
            if (other.data_[i] < data_[i]) {
                return false;
            }
        }
        return size_ < other.size_;
    }

private:
    T* data_;
    int size_;
    int cap_;
};

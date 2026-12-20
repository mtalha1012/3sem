#pragma once

#include <cstdint>

#include "ds/vec.h"

// Number of bits set in a 64 bit word, without compiler builtins
inline int popcount64(uint64_t x) {
    int count = 0;
    while (x != 0) {
        x &= x - 1;
        count++;
    }
    return count;
}

// Fixed size set of bits stored in 64 bit words
class Bitset {
public:
    explicit Bitset(int bits = 0) : bits_(bits) { words_.resize((bits + 63) / 64, 0); }

    void set(int i) { words_[i / 64] |= uint64_t(1) << (i % 64); }
    void reset(int i) { words_[i / 64] &= ~(uint64_t(1) << (i % 64)); }
    bool test(int i) const { return (words_[i / 64] >> (i % 64)) & 1; }
    int size() const { return bits_; }

    int count() const {
        int total = 0;
        for (uint64_t w : words_) {
            total += popcount64(w);
        }
        return total;
    }

    // Add every bit that is set in another set of the same size
    void add_all(const Bitset& other) {
        for (int i = 0; i < words_.size(); i++) {
            words_[i] |= other.words_[i];
        }
    }

    // Take out every bit that is set in another set of the same size
    void remove_all(const Bitset& other) {
        for (int i = 0; i < words_.size(); i++) {
            words_[i] &= ~other.words_[i];
        }
    }

    bool operator==(const Bitset& other) const { return bits_ == other.bits_ && words_ == other.words_; }

private:
    int bits_;
    Vec<uint64_t> words_;
};

#pragma once

#include <cstdint>
#include <utility>

#include "ds/vec.h"

// Random numbers from the Mersenne Twister, seeded and used exactly like the Python random module
// The same seed gives the same numbers in both languages, so both versions make the same random choices
class Rng {
public:
    explicit Rng(uint32_t seed) {
        // Python first fills the state from a fixed number and then mixes the seed in
        fill_state(19650218U);
        int i = 1;
        for (int k = 0; k < SIZE; k++) {
            state_[i] = (state_[i] ^ (mixed(i) * 1664525U)) + seed;
            i = next_index(i);
        }
        for (int k = 0; k < SIZE - 1; k++) {
            state_[i] = (state_[i] ^ (mixed(i) * 1566083941U)) - static_cast<uint32_t>(i);
            i = next_index(i);
        }
        state_[0] = 0x80000000U;
        at_ = SIZE;
    }

    // Whole number from 0 to n minus 1, drawn again while the random bits give a number that is too big
    int randrange(int n) {
        int bits = 0;
        while ((n >> bits) > 0) {
            bits++;
        }
        uint32_t pick = next() >> (32 - bits);
        while (pick >= static_cast<uint32_t>(n)) {
            pick = next() >> (32 - bits);
        }
        return static_cast<int>(pick);
    }

    // Real number from 0 up to but not including 1, made from 53 random bits
    double random() {
        double high = next() >> 5;
        double low = next() >> 6;
        return (high * 67108864.0 + low) / 9007199254740992.0;
    }

    // Two different whole numbers from 0 to n minus 1
    void sample_two(int n, int& a, int& b) {
        a = randrange(n);
        b = randrange(n - 1);
        // The last number took the place of the one already drawn
        if (b == a) {
            b = n - 1;
        }
    }

    // Put the items in a random order
    template <typename T>
    void shuffle(Vec<T>& items) {
        for (int i = items.size() - 1; i > 0; i--) {
            std::swap(items[i], items[randrange(i + 1)]);
        }
    }

private:
    static const int SIZE = 624;
    static const int SHIFT = 397;
    uint32_t state_[SIZE];
    int at_;

    void fill_state(uint32_t seed) {
        state_[0] = seed;
        for (int i = 1; i < SIZE; i++) {
            state_[i] = 1812433253U * mixed(i) + static_cast<uint32_t>(i);
        }
    }

    // The word before this one with its high bits folded in
    uint32_t mixed(int i) const { return state_[i - 1] ^ (state_[i - 1] >> 30); }

    // The next place in the state, the end wraps round to place 1
    int next_index(int i) {
        if (i + 1 < SIZE) {
            return i + 1;
        }
        state_[0] = state_[SIZE - 1];
        return 1;
    }

    // Make the next block of numbers from the old one
    void twist() {
        for (int i = 0; i < SIZE; i++) {
            uint32_t y = (state_[i] & 0x80000000U) | (state_[(i + 1) % SIZE] & 0x7FFFFFFFU);
            state_[i] = state_[(i + SHIFT) % SIZE] ^ (y >> 1) ^ ((y & 1U) ? 0x9908B0DFU : 0U);
        }
        at_ = 0;
    }

    // The next 32 random bits
    uint32_t next() {
        if (at_ == SIZE) {
            twist();
        }
        uint32_t y = state_[at_];
        at_++;
        y ^= y >> 11;
        y ^= (y << 7) & 0x9D2C5680U;
        y ^= (y << 15) & 0xEFC60000U;
        return y ^ (y >> 18);
    }
};

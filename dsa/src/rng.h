#pragma once

#include <cstdint>
#include <random>

// Random numbers from a seeded Mersenne Twister, with the few calls the searches need
class Rng {
public:
    explicit Rng(uint32_t seed) : gen_(seed) {}

    // Whole number from 0 to n minus 1
    int randrange(int n) {
        std::uniform_int_distribution<int> pick(0, n - 1);
        return pick(gen_);
    }

    // Real number from 0 up to but not including 1
    double random() {
        std::uniform_real_distribution<double> pick(0.0, 1.0);
        return pick(gen_);
    }

    // Two different whole numbers from 0 to n minus 1
    void sample_two(int n, int& a, int& b) {
        a = randrange(n);
        b = randrange(n - 1);
        if (b >= a) {
            b++;
        }
    }

private:
    std::mt19937 gen_;
};

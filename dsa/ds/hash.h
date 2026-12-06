#pragma once

#include <cstdint>
#include <string>

#include "ds/vec.h"

// Spread the bits of a number so that close keys land in different buckets
inline uint64_t hash_mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

// Join a running hash with the hash of one more item
inline uint64_t hash_combine(uint64_t seed, uint64_t h) {
    return hash_mix(seed ^ (h + 0x9E3779B97F4A7C15ULL + (seed << 6) + (seed >> 2)));
}

// Hash functions, one specialisation per key type
template <typename K>
struct Hash;

template <>
struct Hash<int> {
    uint64_t operator()(int x) const { return hash_mix(static_cast<uint64_t>(static_cast<uint32_t>(x))); }
};

template <>
struct Hash<uint32_t> {
    uint64_t operator()(uint32_t x) const { return hash_mix(x); }
};

template <>
struct Hash<uint64_t> {
    uint64_t operator()(uint64_t x) const { return hash_mix(x); }
};

template <>
struct Hash<char> {
    uint64_t operator()(char x) const { return hash_mix(static_cast<unsigned char>(x)); }
};

// FNV 1a over the characters of a string
template <>
struct Hash<std::string> {
    uint64_t operator()(const std::string& s) const {
        uint64_t h = 1469598103934665603ULL;
        for (char ch : s) {
            h ^= static_cast<unsigned char>(ch);
            h *= 1099511628211ULL;
        }
        return h;
    }
};

// A Vec hashes by combining its items in order
template <typename T>
struct Hash<Vec<T>> {
    uint64_t operator()(const Vec<T>& v) const {
        Hash<T> item;
        uint64_t h = hash_mix(static_cast<uint64_t>(v.size()));
        for (const T& x : v) {
            h = hash_combine(h, item(x));
        }
        return h;
    }
};

#pragma once

#include <cstdint>

#include "ds/hash.h"
#include "ds/vec.h"
#include "src/model.h"

// An implicant is a value and a dash mask
// Dash bits are the inputs the term does not care about, and they are always 0 in the value
struct Implicant {
    uint32_t value = 0;
    uint32_t dash = 0;

    bool operator==(const Implicant& o) const { return value == o.value && dash == o.dash; }
    bool operator<(const Implicant& o) const { return value != o.value ? value < o.value : dash < o.dash; }
};

template <>
struct Hash<Implicant> {
    uint64_t operator()(const Implicant& p) const { return hash_mix((uint64_t(p.value) << 32) | p.dash); }
};

// Rows covered by one implicant
Vec<int> covered_rows(const Implicant& imp, int n);

// Number of literals in a term
int literal_count(const Implicant& imp, int n);

// Quine McCluskey, find every prime implicant of the function, sorted
Vec<Implicant> prime_implicants(int n, uint32_t on, uint32_t dc);

// Petrick method, pick the smallest set of primes that covers every 1 row
Vec<Implicant> petrick(int n, uint32_t on, const Vec<Implicant>& primes);

// Minimal sum of products terms for one output
Vec<Implicant> sop_terms(int n, uint32_t on, uint32_t dc);

// Minimized AND OR NOT circuit made of two input gates
Circuit sop_circuit(const Spec& spec);

// The circuit exactly as the formulas in the file are written, sharing repeated parts
Circuit formula_circuit(const Spec& spec);

// Plain AND OR NOT circuit with one term per row, the baseline from the proposal
Circuit canonical_circuit(const Spec& spec);

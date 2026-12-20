#pragma once

#include "ds/vec.h"
#include "src/model.h"
#include "src/rng.h"

// Free nodes added after the seed are as many as the seed has, plus this many
// The free nodes give neutral drift room to build new parts of the circuit
const int EXTRA_NODES = 4;
// Record the best cost once every this many generations
const int HISTORY_STEP = 100;

// One genome node, a kind and two inputs that point to inputs or earlier nodes
struct GeneNode {
    int kind = 0;
    int a = 0;
    int b = 0;
};

// A genome is one row of nodes plus one gene per output
struct Genome {
    int n = 0;
    Vec<GeneNode> nodes;
    Vec<int> outs;

    // Mark the nodes that some output depends on
    Vec<bool> active() const;
};

// Put the seed circuit into the first nodes and fill the rest at random
Genome encode(const Circuit& seed, Rng& rng);

// Change genes at random until one active gene has changed
Genome mutate(const Genome& parent, const Vec<bool>& active, Rng& rng, const Vec<bool>& fixed_outs);

// Turn the active part of a genome into a circuit, merging repeated gates
Circuit decode(const Genome& genome);

// The best circuit found and the best chip cost once every hundred generations
struct CgpResult {
    Circuit best;
    Vec<double> best_cost;
    long long generations = 0;
};

// Options for the evolution
struct CgpOptions {
    long long generations = 100000000;
    double time_limit = 20.0;
    int lam = 4;
    int rng_seed = 0;
    bool morph = true;
    // Stop after this many generations in a row with nothing better, zero means never
    int stall = 0;
};

// Evolve cheaper circuits from a correct seed with a one plus lambda strategy
CgpResult cgp_optimize(const Spec& spec, const Catalog& cat, const Circuit& seed_circuit,
                       const CgpOptions& opt = CgpOptions());

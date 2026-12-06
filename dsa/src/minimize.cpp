#include "src/minimize.h"

#include <stdexcept>
#include <string>

#include "ds/hash_map.h"
#include "ds/hash_set.h"
#include "ds/sort.h"
#include "src/netlist.h"
#include "src/spec_io.h"
#include "src/truth.h"

Vec<int> covered_rows(const Implicant& imp, int n) {
    Vec<int> rows;
    for (int row = 0; row < (1 << n); row++) {
        if ((static_cast<uint32_t>(row) & ~imp.dash) == imp.value) {
            rows.push(row);
        }
    }
    return rows;
}

int literal_count(const Implicant& imp, int n) {
    return n - popcount(imp.dash);
}

Vec<Implicant> prime_implicants(int n, uint32_t on, uint32_t dc) {
    // Start with one implicant per row that is 1 or dont care
    HashSet<Implicant> current;
    for (int row : rows_of(on | dc)) {
        current.insert(Implicant{static_cast<uint32_t>(row), 0});
    }
    HashSet<Implicant> primes;
    while (!current.empty()) {
        // Group the implicants by how many 1 bits they have
        HashMap<int, Vec<Implicant>> groups;
        for (const Implicant& imp : current.items()) {
            groups[popcount(imp.value)].push(imp);
        }
        HashSet<Implicant> merged;
        HashSet<Implicant> used;
        // Combine neighbours that have the same dashes and differ in one bit
        for (int ones : groups.keys()) {
            const Vec<Implicant>* next = groups.find(ones + 1);
            if (next == nullptr) {
                continue;
            }
            for (const Implicant& a : groups.get(ones)) {
                for (const Implicant& b : *next) {
                    if (a.dash != b.dash) {
                        continue;
                    }
                    uint32_t diff = a.value ^ b.value;
                    if (popcount(diff) == 1) {
                        merged.insert(Implicant{a.value, a.dash | diff});
                        used.insert(a);
                        used.insert(b);
                    }
                }
            }
        }
        // Anything that could not be combined is prime
        for (const Implicant& imp : current.items()) {
            if (!used.contains(imp)) {
                primes.insert(imp);
            }
        }
        current = merged;
    }
    // Keep only primes that cover at least one row that must be 1
    Vec<Implicant> useful;
    for (const Implicant& p : primes.items()) {
        for (int r : covered_rows(p, n)) {
            if ((on >> r) & 1) {
                useful.push(p);
                break;
            }
        }
    }
    sort_vec(useful);
    return useful;
}

// True when the sorted set a is a proper subset of the sorted set b
static bool proper_subset(const Vec<int>& a, const Vec<int>& b) {
    if (a.size() >= b.size()) {
        return false;
    }
    int j = 0;
    for (int x : a) {
        while (j < b.size() && b[j] < x) {
            j++;
        }
        if (j == b.size() || b[j] != x) {
            return false;
        }
        j++;
    }
    return true;
}

// True when two sorted sets share an item
static bool intersects(const Vec<int>& a, const Vec<int>& b) {
    int i = 0;
    int j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) {
            return true;
        }
        if (a[i] < b[j]) {
            i++;
        } else {
            j++;
        }
    }
    return false;
}

// A sorted set with one more item
static Vec<int> with_item(const Vec<int>& set, int item) {
    Vec<int> out = set;
    if (!out.contains(item)) {
        out.push(item);
        sort_vec(out);
    }
    return out;
}

// Prefer fewer terms, then fewer literals, then a fixed order
static bool cover_less(const Vec<Implicant>& a, const Vec<Implicant>& b, int n) {
    if (a.size() != b.size()) {
        return a.size() < b.size();
    }
    int la = 0;
    int lb = 0;
    for (const Implicant& p : a) {
        la += literal_count(p, n);
    }
    for (const Implicant& p : b) {
        lb += literal_count(p, n);
    }
    if (la != lb) {
        return la < lb;
    }
    return a < b;
}

Vec<Implicant> petrick(int n, uint32_t on, const Vec<Implicant>& primes) {
    Vec<int> rows = rows_of(on);
    if (rows.empty()) {
        return Vec<Implicant>();
    }
    // For each row, the sorted list of primes that cover it
    Vec<Vec<int>> covers;
    for (int row : rows) {
        Vec<int> clause;
        for (int i = 0; i < primes.size(); i++) {
            if ((static_cast<uint32_t>(row) & ~primes[i].dash) == primes[i].value) {
                clause.push(i);
            }
        }
        if (clause.empty()) {
            throw std::runtime_error("row " + std::to_string(row) + " is not covered by any prime");
        }
        covers.push(clause);
    }
    // A prime is essential when it is the only one covering some row
    Vec<int> chosen;
    for (const Vec<int>& clause : covers) {
        if (clause.size() == 1) {
            chosen = with_item(chosen, clause[0]);
        }
    }
    // Multiply out the remaining clauses, each product is a sorted set of primes
    Vec<Vec<int>> products;
    products.push(Vec<int>());
    for (const Vec<int>& clause : covers) {
        if (intersects(clause, chosen)) {
            continue;
        }
        HashSet<Vec<int>> grown;
        for (const Vec<int>& prod : products) {
            if (intersects(prod, clause)) {
                grown.insert(prod);
            } else {
                for (int i : clause) {
                    grown.insert(with_item(prod, i));
                }
            }
        }
        // Drop any product that contains a smaller product
        Vec<Vec<int>> all = grown.items();
        products.clear();
        for (const Vec<int>& p : all) {
            bool absorbed = false;
            for (const Vec<int>& q : all) {
                if (proper_subset(q, p)) {
                    absorbed = true;
                    break;
                }
            }
            if (!absorbed) {
                products.push(p);
            }
        }
    }
    // Pick the best product
    Vec<Implicant> best;
    bool have_best = false;
    for (const Vec<int>& prod : products) {
        Vec<int> picked = chosen;
        for (int i : prod) {
            picked = with_item(picked, i);
        }
        Vec<Implicant> cover;
        for (int i : picked) {
            cover.push(primes[i]);
        }
        sort_vec(cover);
        if (!have_best || cover_less(cover, best, n)) {
            best = cover;
            have_best = true;
        }
    }
    return best;
}

Vec<Implicant> sop_terms(int n, uint32_t on, uint32_t dc) {
    return petrick(n, on, prime_implicants(n, on, dc));
}

// Signal for one literal, the input itself or its NOT
static int literal(Builder& b, int i, bool positive) {
    return positive ? i : b.gate(NOT, i);
}

// Build a chain of two input gates of one kind over the signals
static int chain(Builder& b, Kind kind, const Vec<int>& signals) {
    int result = signals[0];
    for (int k = 1; k < signals.size(); k++) {
        result = b.gate(kind, result, signals[k]);
    }
    return result;
}

// Build one term as an AND chain of its literals
static int term_signal(Builder& b, int n, const Implicant& imp) {
    Vec<int> lits;
    for (int i = 0; i < n; i++) {
        uint32_t bit = uint32_t(1) << (n - 1 - i);
        if (!(imp.dash & bit)) {
            lits.push(literal(b, i, (imp.value & bit) != 0));
        }
    }
    return chain(b, AND, lits);
}

// Build an output from its terms, or give a constant
static int output_signal(Builder& b, int n, const Vec<Implicant>& terms) {
    if (terms.empty()) {
        return CONST0;
    }
    // One term with every input dashed is always 1
    if (terms.size() == 1 && terms[0].value == 0 && terms[0].dash == (uint32_t(1) << n) - 1) {
        return CONST1;
    }
    Vec<int> signals;
    for (const Implicant& t : terms) {
        signals.push(term_signal(b, n, t));
    }
    return chain(b, OR, signals);
}

Circuit sop_circuit(const Spec& spec) {
    Builder b(spec.n());
    Vec<int> outputs;
    for (int k = 0; k < spec.outputs.size(); k++) {
        outputs.push(output_signal(b, spec.n(), sop_terms(spec.n(), spec.on[k], spec.dc[k])));
    }
    return b.circuit(outputs);
}

// Hooks that build gates instead of truth tables, folding constants and repeated inputs
struct CircuitHooks {
    using Value = int;
    Builder& b;

    explicit CircuitHooks(Builder& builder) : b(builder) {}

    // A constant becomes a constant output id
    int constant(bool bit) { return bit ? CONST1 : CONST0; }

    // An input is its own signal
    int var(int i) { return i; }

    // A NOT gate, or the other constant
    int op_not(int x) {
        if (x == CONST0) {
            return CONST1;
        }
        if (x == CONST1) {
            return CONST0;
        }
        return b.gate(NOT, x);
    }

    // A two input gate, folding away constants and repeated inputs
    int op(Kind kind, int x, int y) {
        if (kind == AND) {
            if (x == CONST0 || y == CONST0) {
                return CONST0;
            }
            if (x == CONST1 || x == y) {
                return y;
            }
            if (y == CONST1) {
                return x;
            }
        } else if (kind == OR) {
            if (x == CONST1 || y == CONST1) {
                return CONST1;
            }
            if (x == CONST0 || x == y) {
                return y;
            }
            if (y == CONST0) {
                return x;
            }
        } else {
            if (x == y) {
                return CONST0;
            }
            if (x == CONST0 || x == CONST1) {
                return x == CONST0 ? y : op_not(y);
            }
            if (y == CONST0 || y == CONST1) {
                return y == CONST0 ? x : op_not(x);
            }
        }
        return b.gate(kind, x, y);
    }
};

Circuit formula_circuit(const Spec& spec) {
    Builder b(spec.n());
    Vec<int> outputs;
    for (int k = 0; k < spec.outputs.size(); k++) {
        if (!spec.exprs[k].empty()) {
            Vec<std::string> tokens = tokenize(spec.exprs[k]);
            CircuitHooks hooks(b);
            ExprParser<CircuitHooks> parser(tokens, spec.inputs, hooks);
            outputs.push(parser.parse());
        } else {
            outputs.push(output_signal(b, spec.n(), sop_terms(spec.n(), spec.on[k], spec.dc[k])));
        }
    }
    return b.circuit(outputs);
}

Circuit canonical_circuit(const Spec& spec) {
    Builder b(spec.n());
    Vec<int> outputs;
    for (int k = 0; k < spec.outputs.size(); k++) {
        Vec<Implicant> terms;
        for (int row : rows_of(spec.on[k])) {
            terms.push(Implicant{static_cast<uint32_t>(row), 0});
        }
        if (terms.size() == (1 << spec.n())) {
            outputs.push(CONST1);
        } else {
            outputs.push(output_signal(b, spec.n(), terms));
        }
    }
    return b.circuit(outputs);
}

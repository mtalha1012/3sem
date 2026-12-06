#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

#include "ds/hash_map.h"
#include "ds/vec.h"
#include "src/model.h"
#include "src/truth.h"

// Split an expression into tokens, each a name, a 0 or 1, or one operator or bracket
Vec<std::string> tokenize(const std::string& text);

// Recursive descent parser, precedence from high to low is not, and, xor, or
// The hooks object decides what a value is, a truth table or a signal id
template <typename Hooks>
class ExprParser {
public:
    using Value = typename Hooks::Value;

    ExprParser(const Vec<std::string>& tokens, const Vec<std::string>& inputs, Hooks& hooks)
        : tokens_(tokens), pos_(0), hooks_(hooks) {
        for (int i = 0; i < inputs.size(); i++) {
            index_[inputs[i]] = i;
        }
    }

    // Parse the whole expression and check nothing is left over
    Value parse() {
        Value value = parse_or();
        if (pos_ < tokens_.size()) {
            throw std::runtime_error("unexpected '" + tokens_[pos_] + "'");
        }
        return value;
    }

private:
    const Vec<std::string>& tokens_;
    int pos_;
    Hooks& hooks_;
    HashMap<std::string, int> index_;

    // Look at the next token without using it, empty at the end
    std::string peek() const { return pos_ < tokens_.size() ? tokens_[pos_] : std::string(); }

    // Use the next token
    std::string take() {
        if (pos_ >= tokens_.size()) {
            throw std::runtime_error("expression ends too early");
        }
        return tokens_[pos_++];
    }

    // Or has the lowest precedence
    Value parse_or() {
        Value value = parse_xor();
        while (peek() == "|") {
            take();
            Value right = parse_xor();
            value = hooks_.op(OR, value, right);
        }
        return value;
    }

    // Xor binds tighter than or
    Value parse_xor() {
        Value value = parse_and();
        while (peek() == "^") {
            take();
            Value right = parse_and();
            value = hooks_.op(XOR, value, right);
        }
        return value;
    }

    // And binds tighter than xor
    Value parse_and() {
        Value value = parse_not();
        while (peek() == "&") {
            take();
            Value right = parse_not();
            value = hooks_.op(AND, value, right);
        }
        return value;
    }

    // Not binds tightest of all
    Value parse_not() {
        if (peek() == "!") {
            take();
            return hooks_.op_not(parse_not());
        }
        return parse_atom();
    }

    // A name, a constant or a bracketed expression
    Value parse_atom() {
        std::string tok = take();
        if (tok == "(") {
            Value value = parse_or();
            if (take() != ")") {
                throw std::runtime_error("missing closing bracket");
            }
            return value;
        }
        if (tok == "0" || tok == "1") {
            return hooks_.constant(tok == "1");
        }
        const int* i = index_.find(tok);
        if (i != nullptr) {
            return hooks_.var(*i);
        }
        throw std::runtime_error("unknown name '" + tok + "'");
    }
};

// Hooks that turn an expression into its truth table
struct MaskHooks {
    using Value = uint64_t;
    int n;
    uint64_t full;

    explicit MaskHooks(int inputs) : n(inputs), full(full_mask(inputs)) {}
    uint64_t constant(bool bit) { return bit ? full : 0; }
    uint64_t var(int i) { return var_mask(i, n); }
    uint64_t op_not(uint64_t x) { return full & ~x; }
    uint64_t op(Kind kind, uint64_t x, uint64_t y) {
        if (kind == AND) {
            return x & y;
        }
        if (kind == XOR) {
            return x ^ y;
        }
        return x | y;
    }
};

// Turn an expression into its truth table mask
uint64_t parse_expr(const std::string& text, const Vec<std::string>& inputs);

// Build a Spec from the text of a circuit file
Spec parse_spec(const Vec<std::string>& lines);
Spec parse_spec_text(const std::string& text);

// Read a circuit file
Spec load_spec(const std::string& path);

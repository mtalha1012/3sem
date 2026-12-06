#pragma once

#include "ds/vec.h"

// Union find over ints 0 to n minus 1 with path compression and union by size
class DSU {
public:
    explicit DSU(int n, bool smart = true) : smart_(smart) {
        parent_.resize(n);
        size_.resize(n, 1);
        for (int i = 0; i < n; i++) {
            parent_[i] = i;
        }
    }

    // Leader of the set that holds x
    int find(int x) {
        int root = x;
        while (parent_[root] != root) {
            root = parent_[root];
        }
        // Point every node on the path straight at the leader
        if (smart_) {
            while (parent_[x] != root) {
                int next = parent_[x];
                parent_[x] = root;
                x = next;
            }
        }
        return root;
    }

    // Join the sets of a and b, false if they were already one set
    bool unite(int a, int b) {
        int ra = find(a);
        int rb = find(b);
        if (ra == rb) {
            return false;
        }
        // Hang the smaller set under the bigger one
        if (smart_ && size_[ra] < size_[rb]) {
            int t = ra;
            ra = rb;
            rb = t;
        }
        parent_[rb] = ra;
        size_[ra] += size_[rb];
        return true;
    }

    int count() const { return parent_.size(); }

private:
    Vec<int> parent_;
    Vec<int> size_;
    bool smart_;
};

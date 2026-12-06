#pragma once

#include "ds/vec.h"

// Step to the next permutation in lexicographic order, false after the last one
inline bool next_permutation(Vec<int>& order) {
    int n = order.size();
    // Find the rightmost place where the order still rises
    int i = n - 2;
    while (i >= 0 && order[i] >= order[i + 1]) {
        i--;
    }
    if (i < 0) {
        return false;
    }
    // Swap it with the smallest bigger item to its right
    int j = n - 1;
    while (order[j] <= order[i]) {
        j--;
    }
    int t = order[i];
    order[i] = order[j];
    order[j] = t;
    // Reverse the tail so it starts from its smallest order
    for (int a = i + 1, b = n - 1; a < b; a++, b--) {
        t = order[a];
        order[a] = order[b];
        order[b] = t;
    }
    return true;
}

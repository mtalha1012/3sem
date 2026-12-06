#pragma once

#include <utility>

#include "ds/min_heap.h"
#include "ds/vec.h"

// Merge the sorted halves lo to mid and mid to hi, taking from the left on ties
template <typename T, typename Less>
void merge_halves(Vec<T>& items, Vec<T>& scratch, int lo, int mid, int hi, Less& less) {
    int i = lo;
    int j = mid;
    int k = lo;
    while (i < mid && j < hi) {
        if (less(items[j], items[i])) {
            scratch[k++] = items[j++];
        } else {
            scratch[k++] = items[i++];
        }
    }
    while (i < mid) {
        scratch[k++] = items[i++];
    }
    while (j < hi) {
        scratch[k++] = items[j++];
    }
    for (int t = lo; t < hi; t++) {
        items[t] = std::move(scratch[t]);
    }
}

// Top down merge sort of the range lo to hi
template <typename T, typename Less>
void merge_sort(Vec<T>& items, Vec<T>& scratch, int lo, int hi, Less& less) {
    if (hi - lo < 2) {
        return;
    }
    int mid = lo + (hi - lo) / 2;
    merge_sort(items, scratch, lo, mid, less);
    merge_sort(items, scratch, mid, hi, less);
    merge_halves(items, scratch, lo, mid, hi, less);
}

// Stable sort, equal items keep their order like Python sorted
template <typename T, typename Less>
void sort_vec(Vec<T>& items, Less less) {
    Vec<T> scratch;
    scratch.resize(items.size());
    merge_sort(items, scratch, 0, items.size(), less);
}

// Stable sort with the less than operator
template <typename T>
void sort_vec(Vec<T>& items) {
    sort_vec(items, DefaultLess());
}

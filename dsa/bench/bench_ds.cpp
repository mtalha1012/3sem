#include <cstdint>
#include <iostream>

#include "bench/bench_common.h"
#include "ds/dsu.h"
#include "ds/hash_map.h"
#include "ds/min_heap.h"
#include "src/catalog.h"
#include "src/rng.h"
#include "src/spec_io.h"
#include "src/synth.h"

// Repetitions of every measurement, the median is reported
static const int REPEATS = 5;

// Keeps results alive so the compiler cannot skip the work
static volatile long long sink = 0;

// Nanoseconds per operation for n inserts then n lookups in our hash map
static void hash_map_rows(Vec<std::string>& csv, Vec<std::string>& md) {
    int sizes[4] = {1000, 10000, 100000, 1000000};
    for (int n : sizes) {
        Vec<double> insert_ns;
        Vec<double> find_ns;
        for (int rep = 0; rep < REPEATS; rep++) {
            HashMap<int, int> m;
            double t = now_seconds();
            for (int i = 0; i < n; i++) {
                m[i * 7919] = i;
            }
            insert_ns.push((now_seconds() - t) * 1e9 / n);
            t = now_seconds();
            long long total = 0;
            for (int i = 0; i < n; i++) {
                total += *m.find(i * 7919);
            }
            find_ns.push((now_seconds() - t) * 1e9 / n);
            sink = sink + total;
        }
        csv.push("hash_map," + std::to_string(n) + ",insert," + fixed(median(insert_ns), 1));
        csv.push("hash_map," + std::to_string(n) + ",find," + fixed(median(find_ns), 1));
        md.push("| " + std::to_string(n) + " | " + fixed(median(insert_ns), 1) + " | " + fixed(median(find_ns), 1) +
                " |");
    }
}

// Insert into a Vec kept sorted, the slow way to keep a frontier
static void sorted_insert(Vec<int>& v, int x) {
    v.push(x);
    int i = v.size() - 1;
    while (i > 0 && v[i - 1] > x) {
        v[i] = v[i - 1];
        i--;
    }
    v[i] = x;
}

// Seconds to push n random numbers and pop them all, with our heap and with a sorted Vec
static void frontier_rows(Vec<std::string>& csv, Vec<std::string>& md) {
    int sizes[4] = {1000, 10000, 30000, 100000};
    for (int n : sizes) {
        Vec<double> heap_s;
        Vec<double> sorted_s;
        for (int rep = 0; rep < REPEATS; rep++) {
            Rng rng(static_cast<uint32_t>(rep));
            Vec<int> values;
            for (int i = 0; i < n; i++) {
                values.push(rng.randrange(1000000000));
            }
            double t = now_seconds();
            MinHeap<int> heap;
            for (int x : values) {
                heap.push(x);
            }
            long long total = 0;
            while (!heap.empty()) {
                total += heap.pop();
            }
            heap_s.push(now_seconds() - t);
            if (n <= 30000) {
                t = now_seconds();
                Vec<int> sorted;
                for (int x : values) {
                    sorted_insert(sorted, x);
                }
                for (int i = 0; i < sorted.size(); i++) {
                    total += sorted[i];
                }
                sorted_s.push(now_seconds() - t);
            }
            sink = sink + total;
        }
        std::string sorted_text = sorted_s.empty() ? "-" : fixed(median(sorted_s) * 1000, 2);
        csv.push("frontier," + std::to_string(n) + ",min_heap_ms," + fixed(median(heap_s) * 1000, 2));
        csv.push("frontier," + std::to_string(n) + ",sorted_vec_ms," + sorted_text);
        md.push("| " + std::to_string(n) + " | " + fixed(median(heap_s) * 1000, 2) + " | " + sorted_text + " |");
    }
}

// Seconds for n random unions and n finds, with and without path compression and union by size
static void dsu_rows(Vec<std::string>& csv, Vec<std::string>& md) {
    int sizes[3] = {1000, 10000, 100000};
    for (int n : sizes) {
        double times[2] = {0, 0};
        for (int smart = 1; smart >= 0; smart--) {
            Vec<double> runs;
            for (int rep = 0; rep < REPEATS; rep++) {
                Rng rng(static_cast<uint32_t>(rep));
                DSU d(n, smart == 1);
                double t = now_seconds();
                long long total = 0;
                for (int i = 0; i < n; i++) {
                    d.unite(rng.randrange(n), rng.randrange(n));
                    total += d.find(rng.randrange(n));
                }
                runs.push(now_seconds() - t);
                sink = sink + total;
            }
            times[smart] = median(runs);
        }
        csv.push("dsu," + std::to_string(n) + ",smart_ms," + fixed(times[1] * 1000, 2));
        csv.push("dsu," + std::to_string(n) + ",plain_ms," + fixed(times[0] * 1000, 2));
        md.push("| " + std::to_string(n) + " | " + fixed(times[1] * 1000, 2) + " | " + fixed(times[0] * 1000, 2) +
                " |");
    }
}

// Seconds for A star on small circuits with the hash map visited set and with a plain list
static void visited_rows(Vec<std::string>& csv, Vec<std::string>& md) {
    Catalog cat = load_catalog("data/chips.txt");
    const char* names[3] = {"half_adder", "majority_3", "full_adder"};
    for (const char* name : names) {
        Spec s = load_spec(std::string("data/circuits/") + name + ".txt");
        double times[2] = {0, 0};
        double expanded = 0;
        for (int linear = 0; linear <= 1; linear++) {
            Vec<double> runs;
            for (int rep = 0; rep < REPEATS; rep++) {
                SynthOptions o;
                o.time_limit = 120;
                o.linear_visited = linear == 1;
                double t = now_seconds();
                SynthResult r = synthesize(s, cat, o);
                runs.push(now_seconds() - t);
                expanded = r.stats.get("expanded");
            }
            times[linear] = median(runs);
        }
        csv.push(std::string("visited,") + name + ",hash_map_s," + fixed(times[0], 4));
        csv.push(std::string("visited,") + name + ",linear_list_s," + fixed(times[1], 4));
        md.push(std::string("| ") + name + " | " + std::to_string(static_cast<long long>(expanded)) + " | " +
                fixed(times[0], 4) + " | " + fixed(times[1], 4) + " | " + fixed(times[1] / times[0], 1) + "x |");
    }
}

// Run every data structure benchmark and write a CSV and a Markdown file
int main() {
    Vec<std::string> csv = {"benchmark,size,measure,value"};
    Vec<std::string> md = {"# Data structure timings", "", "Compiler: " + compiler_name() + ", median of " +
                                                                std::to_string(REPEATS) + " runs.", ""};
    md.push("## Hash map, nanoseconds per operation");
    md.push("");
    md.push("| n | insert | find |");
    md.push("|---|---|---|");
    hash_map_rows(csv, md);
    md.push("");
    md.push("## Frontier, push n items then pop them all, milliseconds");
    md.push("");
    md.push("| n | MinHeap | sorted Vec |");
    md.push("|---|---|---|");
    frontier_rows(csv, md);
    md.push("");
    md.push("## Union find, n unions and n finds, milliseconds");
    md.push("");
    md.push("| n | path compression and union by size | plain |");
    md.push("|---|---|---|");
    dsu_rows(csv, md);
    md.push("");
    md.push("## A star visited set, seconds");
    md.push("");
    md.push("| circuit | nodes expanded | HashMap | linear list | slowdown |");
    md.push("|---|---|---|---|---|");
    visited_rows(csv, md);
    std::string dir = results_dir();
    write_lines(dir + "bench_ds.csv", csv);
    write_lines(dir + "bench_ds.md", md);
    for (const std::string& line : md) {
        std::cout << line << "\n";
    }
    return 0;
}

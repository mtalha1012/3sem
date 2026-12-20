#include <string>

#include "ds/bitset.h"
#include "ds/dsu.h"
#include "ds/hash_map.h"
#include "ds/hash_set.h"
#include "ds/min_heap.h"
#include "ds/perm.h"
#include "ds/queue.h"
#include "ds/sort.h"
#include "ds/stack.h"
#include "ds/vec.h"
#include "src/rng.h"
#include "tests/check.h"

TEST(vec_push_and_index) {
    Vec<int> v;
    for (int i = 0; i < 1000; i++) {
        v.push(i * i);
    }
    CHECK_EQ(v.size(), 1000);
    CHECK_EQ(v[999], 999 * 999);
    v.pop();
    CHECK_EQ(v.back(), 998 * 998);
}

TEST(vec_copy_is_deep) {
    Vec<int> a;
    a.push(1);
    Vec<int> b = a;
    b[0] = 9;
    CHECK_EQ(a[0], 1);
    Vec<int> c;
    c = a;
    c.push(5);
    CHECK_EQ(a.size(), 1);
}

TEST(vec_move_leaves_source_empty) {
    Vec<std::string> a = {"x", "y"};
    Vec<std::string> b = static_cast<Vec<std::string>&&>(a);
    CHECK_EQ(b.size(), 2);
    CHECK_EQ(a.size(), 0);
}

TEST(vec_remove_insert_and_compare) {
    Vec<int> v = {1, 2, 3, 4};
    v.remove_at(1);
    CHECK(v == (Vec<int>{1, 3, 4}));
    v.insert_at(0, 7);
    CHECK(v == (Vec<int>{7, 1, 3, 4}));
    CHECK(v.contains(3) && !v.contains(2));
    CHECK((Vec<int>{1, 2}) < (Vec<int>{1, 3}));
    CHECK((Vec<int>{1, 2}) < (Vec<int>{1, 2, 0}));
    CHECK(!((Vec<int>{2}) < (Vec<int>{1, 9})));
}

TEST(hash_map_keeps_insertion_order) {
    HashMap<std::string, int> m;
    m["c"] = 1;
    m["a"] = 2;
    m["b"] = 3;
    m.erase("a");
    m["a"] = 4;
    Vec<std::string> k = m.keys();
    CHECK(k[0] == "c" && k[1] == "b" && k[2] == "a");
    CHECK_EQ(m.get("a"), 4);
    CHECK_EQ(m.size(), 3);
}

TEST(hash_map_survives_growth) {
    HashMap<int, int> m;
    for (int i = 0; i < 100000; i++) {
        m[i * 7] = i;
    }
    CHECK_EQ(m.size(), 100000);
    CHECK_EQ(*m.find(7 * 4242), 4242);
    CHECK(m.find(5) == nullptr);
    Vec<int> k = m.keys();
    CHECK_EQ(k[0], 0);
    CHECK_EQ(k[99999], 7 * 99999);
}

TEST(hash_map_erase_many_then_reuse) {
    HashMap<int, int> m;
    for (int round = 0; round < 5; round++) {
        for (int i = 0; i < 1000; i++) {
            m[i] = round;
        }
        for (int i = 0; i < 1000; i += 2) {
            m.erase(i);
        }
    }
    CHECK_EQ(m.size(), 500);
    CHECK_EQ(m.get_or(1, -1), 4);
    CHECK_EQ(m.get_or(2, -1), -1);
}

TEST(hash_map_vec_keys) {
    HashMap<Vec<uint32_t>, double> m;
    Vec<uint32_t> a = {1, 2, 3};
    Vec<uint32_t> b = {1, 2, 4};
    m[a] = 1.5;
    m[b] = 2.5;
    CHECK_EQ(m.get(Vec<uint32_t>{1, 2, 3}), 1.5);
    CHECK_EQ(m.size(), 2);
}

TEST(hash_set_basics) {
    HashSet<std::string> s;
    CHECK(s.insert("x"));
    CHECK(!s.insert("x"));
    CHECK(s.insert("y"));
    CHECK(s.contains("y"));
    CHECK(s.erase("x"));
    CHECK_EQ(s.size(), 1);
}

// A key with the position it started at, sorted by key only
struct Tagged {
    int key;
    int pos;
};

TEST(sort_is_stable) {
    Vec<Tagged> items;
    for (int i = 0; i < 200; i++) {
        items.push(Tagged{(i * 37) % 5, i});
    }
    sort_vec(items, [](const Tagged& a, const Tagged& b) { return a.key < b.key; });
    bool ok = true;
    for (int i = 1; i < items.size(); i++) {
        if (items[i - 1].key > items[i].key) {
            ok = false;
        }
        if (items[i - 1].key == items[i].key && items[i - 1].pos > items[i].pos) {
            ok = false;
        }
    }
    CHECK(ok);
}

TEST(sort_numbers) {
    Vec<int> v = {5, 3, 9, 1, 1, 0, -4};
    sort_vec(v);
    CHECK(v == (Vec<int>{-4, 0, 1, 1, 3, 5, 9}));
    Vec<int> empty;
    sort_vec(empty);
    CHECK(empty.empty());
}

TEST(min_heap_pops_in_order) {
    MinHeap<int> h;
    int values[] = {5, 1, 9, 3, 7, 2, 8, 2};
    for (int x : values) {
        h.push(x);
    }
    Vec<int> out;
    while (!h.empty()) {
        out.push(h.pop());
    }
    CHECK(out == (Vec<int>{1, 2, 2, 3, 5, 7, 8, 9}));
}

TEST(stack_and_queue) {
    Stack<int> s;
    s.push(1);
    s.push(2);
    CHECK_EQ(s.pop(), 2);
    CHECK_EQ(s.pop(), 1);
    CHECK(s.empty());
}

TEST(queue_wraps_around) {
    Queue<int> q;
    int next_out = 0;
    for (int i = 0; i < 100; i++) {
        q.push(i);
        if (i % 3 == 0) {
            CHECK_EQ(q.pop(), next_out);
            next_out++;
        }
    }
    while (!q.empty()) {
        CHECK_EQ(q.pop(), next_out);
        next_out++;
    }
    CHECK_EQ(next_out, 100);
}

TEST(dsu_joins_sets) {
    DSU d(6);
    CHECK(d.unite(0, 1));
    CHECK(d.unite(2, 3));
    CHECK(!d.unite(1, 0));
    CHECK(d.find(0) == d.find(1));
    CHECK(d.find(1) != d.find(2));
    d.unite(1, 3);
    CHECK(d.find(0) == d.find(2));
    CHECK(d.find(4) != d.find(5));
}

TEST(bitset_set_and_count) {
    Bitset b(130);
    b.set(0);
    b.set(64);
    b.set(129);
    CHECK(b.test(64) && !b.test(63));
    CHECK_EQ(b.count(), 3);
    b.reset(64);
    CHECK_EQ(b.count(), 2);
}

TEST(bitset_adds_and_removes_whole_sets) {
    Bitset a(130);
    Bitset b(130);
    a.set(1);
    a.set(129);
    b.set(129);
    b.set(64);
    Bitset both = a;
    both.add_all(b);
    CHECK(both.test(1) && both.test(64) && both.test(129) && both.count() == 3);
    both.remove_all(b);
    CHECK(both.test(1) && both.count() == 1);
}

TEST(random_numbers_match_python) {
    // The first numbers Python gives for seed 1, two ranges and one real number
    Rng rng(1);
    CHECK_EQ(rng.randrange(100), 17);
    CHECK_EQ(rng.randrange(100), 72);
    CHECK_EQ(Rng(1).random(), 0.13436424411240122);
}

TEST(next_permutation_matches_itertools_order) {
    Vec<int> order = {0, 1, 2};
    Vec<Vec<int>> seen;
    do {
        seen.push(order);
    } while (next_permutation(order));
    CHECK_EQ(seen.size(), 6);
    CHECK(seen[1] == (Vec<int>{0, 2, 1}));
    CHECK(seen[2] == (Vec<int>{1, 0, 2}));
    CHECK(seen[5] == (Vec<int>{2, 1, 0}));
}

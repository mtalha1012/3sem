#pragma once

#include <stdexcept>
#include <utility>

#include "ds/hash.h"
#include "ds/vec.h"

// Hash map with chaining that remembers insertion order like a Python dict
template <typename K, typename V, typename H = Hash<K>>
class HashMap {
public:
    HashMap() : live_(0) { buckets_.resize(8, -1); }

    int size() const { return live_; }
    bool empty() const { return live_ == 0; }

    V* find(const K& key) {
        int i = find_index(key);
        return i == -1 ? nullptr : &entries_[i].value;
    }

    const V* find(const K& key) const {
        int i = find_index(key);
        return i == -1 ? nullptr : &entries_[i].value;
    }

    bool contains(const K& key) const { return find_index(key) != -1; }

    // Value for a key that must already be present
    const V& get(const K& key) const {
        int i = find_index(key);
        if (i == -1) {
            throw std::out_of_range("key not in HashMap");
        }
        return entries_[i].value;
    }

    // Value for a key, or the fallback when the key is missing
    V get_or(const K& key, const V& fallback) const {
        int i = find_index(key);
        return i == -1 ? fallback : entries_[i].value;
    }

    // Value for a key, adding a default value when the key is new
    V& operator[](const K& key) {
        int i = find_index(key);
        if (i != -1) {
            return entries_[i].value;
        }
        return entries_[add(key, V())].value;
    }

    // Set the value for a key, keeping its old position if it was there
    // The value is a copy, so passing a value from this same map is safe even when the map grows
    void put(const K& key, V value) { (*this)[key] = std::move(value); }

    // Remove a key, a later insert of the same key goes to the end
    bool erase(const K& key) {
        int i = find_index(key);
        if (i == -1) {
            return false;
        }
        entries_[i].alive = false;
        live_--;
        return true;
    }

    void clear() {
        entries_.clear();
        buckets_.clear();
        buckets_.resize(8, -1);
        live_ = 0;
    }

    // Every live key in insertion order
    Vec<K> keys() const {
        Vec<K> out;
        out.reserve(live_);
        for (const Entry& e : entries_) {
            if (e.alive) {
                out.push(e.key);
            }
        }
        return out;
    }

    // Every live value in insertion order
    Vec<V> values() const {
        Vec<V> out;
        out.reserve(live_);
        for (const Entry& e : entries_) {
            if (e.alive) {
                out.push(e.value);
            }
        }
        return out;
    }

    // Slot access for loops that need both key and value without copies
    int slots() const { return entries_.size(); }
    bool alive(int slot) const { return entries_[slot].alive; }
    const K& key_at(int slot) const { return entries_[slot].key; }
    V& value_at(int slot) { return entries_[slot].value; }
    const V& value_at(int slot) const { return entries_[slot].value; }

    bool operator==(const HashMap& other) const {
        if (live_ != other.live_) {
            return false;
        }
        for (const Entry& e : entries_) {
            if (!e.alive) {
                continue;
            }
            const V* v = other.find(e.key);
            if (v == nullptr || !(*v == e.value)) {
                return false;
            }
        }
        return true;
    }

private:
    struct Entry {
        K key;
        V value;
        int next = -1;
        bool alive = false;
    };

    Vec<Entry> entries_;
    Vec<int> buckets_;
    int live_;
    H hasher_;

    int bucket_of(const K& key) const {
        return static_cast<int>(hasher_(key) & static_cast<uint64_t>(buckets_.size() - 1));
    }

    int find_index(const K& key) const {
        for (int i = buckets_[bucket_of(key)]; i != -1; i = entries_[i].next) {
            if (entries_[i].alive && entries_[i].key == key) {
                return i;
            }
        }
        return -1;
    }

    // Append a new entry, growing first when the table is three quarters full
    int add(const K& key, const V& value) {
        if ((entries_.size() + 1) * 4 > buckets_.size() * 3) {
            rebuild();
        }
        Entry e;
        e.key = key;
        e.value = value;
        e.alive = true;
        int b = bucket_of(key);
        e.next = buckets_[b];
        entries_.push(std::move(e));
        buckets_[b] = entries_.size() - 1;
        live_++;
        return entries_.size() - 1;
    }

    // Drop dead entries and double the buckets if needed, keeping the order
    void rebuild() {
        int count = buckets_.size();
        while ((live_ + 1) * 4 > count * 3) {
            count *= 2;
        }
        Vec<Entry> old;
        old.swap(entries_);
        buckets_.clear();
        buckets_.resize(count, -1);
        entries_.reserve(live_ + 1);
        for (Entry& e : old) {
            if (!e.alive) {
                continue;
            }
            int b = bucket_of(e.key);
            e.next = buckets_[b];
            entries_.push(std::move(e));
            buckets_[b] = entries_.size() - 1;
        }
    }
};

#pragma once

#include "ds/hash_map.h"

// Hash set that remembers insertion order, built on our HashMap
template <typename K, typename H = Hash<K>>
class HashSet {
public:
    // Add a key and say whether it was new
    bool insert(const K& key) {
        if (map_.contains(key)) {
            return false;
        }
        map_.put(key, 1);
        return true;
    }

    bool contains(const K& key) const { return map_.contains(key); }
    bool erase(const K& key) { return map_.erase(key); }
    int size() const { return map_.size(); }
    bool empty() const { return map_.empty(); }
    void clear() { map_.clear(); }
    Vec<K> items() const { return map_.keys(); }

    bool operator==(const HashSet& other) const { return map_ == other.map_; }

private:
    HashMap<K, char, H> map_;
};

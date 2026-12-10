#pragma once
#include <string>
#include <vector>
#include "cache/CacheDir.h"
#include "common/errors.h"
#include "common/result.h"
#include "object_storage/ObjectStore.h"

// Makes the trees of a commit out of the index: one tree object per directory
class TreeWriter {
    public:
    explicit TreeWriter(ObjectStore& store_) : store(store_) {}

    // Store a tree object for every directory the index has, and give back the id of the top one.
    // An empty index makes the empty tree
    Result<std::string, errorcode> write_tree(const CacheDir& cache) ;

    private:
    ObjectStore& store ;

    Result<std::string, errorcode> write_dir(const std::vector<cache_entry_ptr>& entries, size_t& pos, const std::string& prefix) ;
} ;

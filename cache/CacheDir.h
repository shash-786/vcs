#pragma once
#include <array>
#include <sys/stat.h>
#include <utility>
#include <vector>
#include "Cache.h"
#include "fs/FSManager.h"
#include "core/repo/Repository.h"

/*
The index (.git/index): the list of files that go into the next commit, kept sorted by name.
It is git's own file format, version 2:

    "DIRC" | version (2) | number of entries            12 bytes
    the entries, sorted by name (see cache_entry in Cache.h)
    SHA-1 of everything above                            20 bytes

so git can read what we write (git ls-files -s, git fsck) and we can read what git writes.
*/
class CacheDir {
    public:
    CacheDir(FS::FSManager& manager_, Repo::Repository& repo_) : manager(manager_), repo(repo_) {} ;

    // Load .git/index. No file yet is an empty index. false (after saying why on stderr) when
    // the file is there but cannot be used.
    bool read_index () ;
    // Write the index back: to .git/index.lock first, then renamed over .git/index, so a crash
    // never leaves half an index behind. false (after saying why on stderr) on failure.
    bool write_index () ;

    // The entries, sorted by name in plain byte order, like git does ("a-b" < "a.txt" < "a/b")
    const std::vector<cache_entry_ptr>& entries () const { return active_cache ; }
    // The entry called `name` (a path relative to the root of the work tree), or nullptr
    const cache_entry* find (const std::string& name) const ;

    // Add the entry for `name`, or replace the one that is there. `st` is the lstat() of the file
    // and `sha1` the 20 raw bytes of the blob that holds its content. Entries that cannot live
    // next to the new one (a file `a` and files below `a/`) are dropped, like git does.
    bool add_entry (const std::string& name, const struct stat& st, const std::array<uint8_t, 20>& sha1) ;
    // true if there was an entry of that name
    bool remove_entry (const std::string& name) ;

    private:
    FS::FSManager& manager ;
    Repo::Repository& repo ;

    std::vector<cache_entry_ptr>active_cache ;

    // where `name` is, or where it would have to go: {position, found}
    std::pair<size_t, bool> find_position_in_sorted_index (const std::string& name) const ;
    cache_entry_ptr make_cache_entry_unique (size_t size) ;
} ;

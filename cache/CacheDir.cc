#include "CacheDir.h"
#include "hash/Hex.h"
#include "hash/SHA1Hash.h"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>

// the timestamp fields of struct stat are named differently on macOS and linux
#ifdef __APPLE__
#define CE_CTIME(st) ((st).st_ctimespec)
#define CE_MTIME(st) ((st).st_mtimespec)
#else
#define CE_CTIME(st) ((st).st_ctim)
#define CE_MTIME(st) ((st).st_mtim)
#endif

static const size_t HEADER_SIZE = sizeof (cache_header) ;
static const size_t CHECKSUM_SIZE = 20 ;
// the part of an entry before the name
static const size_t FIXED_SIZE = offsetof (cache_entry, name) ;

// SHA-1 of `data` as the 20 raw bytes
static bool checksum_of (std::span<const uint8_t> data, Hash::Sha1Raw& out)
{
    Hash::SHA1Hash hasher ;
    auto hex = hasher.compute_hash (data) ;
    if (hex.err_present())
        return false ;
    auto raw = Hash::hex_to_raw (hex.value()) ;
    if (!raw)
        return false ;
    out = *raw ;
    return true ;
}

cache_entry_ptr CacheDir::make_cache_entry_unique(size_t size)
{
    void* ptr = calloc (1, size) ;
    if (!ptr) {
        throw std::bad_alloc();
    }
    cache_entry* p_ce = static_cast<cache_entry*> (ptr) ;
    return cache_entry_ptr(p_ce, std::free);
}

std::pair<size_t, bool> CacheDir::find_position_in_sorted_index(const std::string &name) const
{
    auto it = std::lower_bound (active_cache.begin(), active_cache.end(), name,
        [] (const cache_entry_ptr& e, const std::string& n) { return strcmp (e->name, n.c_str()) < 0 ; }) ;
    size_t pos = it - active_cache.begin() ;
    return { pos, it != active_cache.end() && name == (*it)->name } ;
}

const cache_entry* CacheDir::find (const std::string& name) const
{
    auto [pos, found] = find_position_in_sorted_index (name) ;
    return found ? active_cache[pos].get() : nullptr ;
}

bool CacheDir::read_index()
{
    active_cache.clear() ;

    const auto index_path = repo.getIndexPath() ;
    if (!manager.isPresent(index_path)) {
        // no index yet: nothing is staged
        return true ;
    }

    auto corrupt = [&] (const char* why) {
        std::cerr << "error: " << index_path.string() << ": " << why << std::endl ;
        return false ;
    } ;

    auto res = manager.readFile(index_path) ;
    if (res.err_present())
        return corrupt ("unable to read the index file") ;
    const std::vector<uint8_t> data = res.value() ;

    if (data.size() < HEADER_SIZE + CHECKSUM_SIZE)
        return corrupt ("index file smaller than expected") ;

    cache_header header ;
    std::memcpy (&header, data.data(), sizeof (header)) ;
    if (ntohl (header.hdr_signature) != CACHE_SIGNATURE)
        return corrupt ("bad signature (not an index file)") ;
    // version 3 and 4 have other entry layouts, we only know 2 (which is what git writes by default)
    if (ntohl (header.hdr_version) != 2)
        return corrupt ("unsupported index version") ;

    // entries (and whatever extensions follow them) end where the checksum starts
    const size_t limit = data.size() - CHECKSUM_SIZE ;

    // A checksum of all zeros means "not computed" (git's index.skipHash): nothing to verify
    bool skipped = std::all_of (data.begin() + limit, data.end(), [] (uint8_t b) { return b == 0 ; }) ;
    if (!skipped) {
        Hash::Sha1Raw expected ;
        if (!checksum_of (std::span<const uint8_t> (data.data(), limit), expected)
            || !std::equal (expected.begin(), expected.end(), data.begin() + limit))
            return corrupt ("bad index file sha1 signature") ;
    }

    const uint32_t count = ntohl (header.hdr_entries) ;
    size_t offset = HEADER_SIZE ;
    std::vector<cache_entry_ptr> loaded ;

    for (uint32_t i = 0; i < count; i++) {
        if (limit < offset || limit - offset < FIXED_SIZE)
            return corrupt ("index file ends in the middle of an entry") ;

        uint16_t flags ;
        std::memcpy (&flags, data.data() + offset + offsetof (cache_entry, ce_flags), sizeof (flags)) ;
        // bit 14 is the "extended flags follow" bit, which only exists from version 3 on
        if (ntohs (flags) & 0x4000)
            return corrupt ("entry with extended flags in a version 2 index") ;

        const uint8_t* name = data.data() + offset + FIXED_SIZE ;
        const size_t available = limit - offset - FIXED_SIZE ;
        size_t namelen = CE_NAMEMASK & ntohs (flags) ;
        if (namelen == CE_NAMEMASK) {
            // 0xfff means "this long or longer": measure the name
            const void* nul = std::memchr (name, 0, available) ;
            if (!nul)
                return corrupt ("entry name is not terminated") ;
            namelen = static_cast<const uint8_t*> (nul) - name ;
        } else if (namelen >= available || name[namelen] != 0) {
            return corrupt ("entry name is not terminated") ;
        }

        const size_t bytes = cache_entry_size (namelen) ;
        if (bytes > limit - offset)
            return corrupt ("index file ends in the middle of an entry") ;

        // every entry gets a block of its own: nothing keeps pointing into `data`
        cache_entry_ptr ce = make_cache_entry_unique (bytes) ;
        std::memcpy (ce.get(), data.data() + offset, bytes) ;

        if (!loaded.empty() && strcmp (loaded.back()->name, ce->name) >= 0)
            return corrupt ("entries are not sorted") ;
        loaded.push_back (std::move (ce)) ;
        offset += bytes ;
    }

    // What follows the entries (extensions such as git's TREE cache) is ignored, and so it is
    // not in what write_index writes: git simply rebuilds it
    active_cache = std::move (loaded) ;
    return true ;
}

bool CacheDir::write_index()
{
    cache_header header ;
    header.hdr_signature = htonl (CACHE_SIGNATURE) ;
    header.hdr_version = htonl (2) ;
    header.hdr_entries = htonl (static_cast<uint32_t> (active_cache.size())) ;

    std::vector<uint8_t> data ;
    const uint8_t* h = reinterpret_cast<const uint8_t*> (&header) ;
    data.insert (data.end(), h, h + sizeof (header)) ;
    for (const cache_entry_ptr& ce : active_cache) {
        // the fields are already in network byte order and the padding is zeros (calloc), so the
        // entry goes out exactly as it is
        const uint8_t* p = reinterpret_cast<const uint8_t*> (ce.get()) ;
        data.insert (data.end(), p, p + cache_entry_bytes (ce.get())) ;
    }

    Hash::Sha1Raw checksum ;
    if (!checksum_of (data, checksum)) {
        std::cerr << "error: unable to compute the checksum of the index" << std::endl ;
        return false ;
    }
    data.insert (data.end(), checksum.begin(), checksum.end()) ;

    // Write next to the real thing and rename it over: nobody ever sees half an index
    const std::filesystem::path lock = repo.getGitPath() / "index.lock" ;
    if (manager.isPresent (lock)) {
        std::cerr << "fatal: Unable to create '" << lock.string() << "': File exists." << std::endl ;
        return false ;
    }
    if (!manager.writeFile (repo.getGitPath(), "index.lock", data)) {
        if (manager.isPresent (lock))
            manager.removeFile (lock) ;
        return false ;
    }
    if (!manager.renameFile (lock, repo.getIndexPath())) {
        manager.removeFile (lock) ;
        return false ;
    }
    return true ;
}

bool CacheDir::add_entry (const std::string& name, const struct stat& st, const std::array<uint8_t, 20>& sha1)
{
    if (name.empty() || name[0] == '/' || name.back() == '/' || name.find ('\0') != std::string::npos) {
        std::cerr << "error: '" << name << "' is not a path an index entry can have" << std::endl ;
        return false ;
    }

    size_t nameLen = name.size() ;
    cache_entry_ptr ce = make_cache_entry_unique (cache_entry_size (nameLen)) ;
    // the terminating NUL and the padding are already there: the block came from calloc
    std::memcpy (ce->name, name.c_str(), nameLen) ;

    ce->ce_ctime.sec = htonl (static_cast<uint32_t> (CE_CTIME (st).tv_sec)) ;
    ce->ce_ctime.nsec = htonl (static_cast<uint32_t> (CE_CTIME (st).tv_nsec)) ;
    ce->ce_mtime.sec = htonl (static_cast<uint32_t> (CE_MTIME (st).tv_sec)) ;
    ce->ce_mtime.nsec = htonl (static_cast<uint32_t> (CE_MTIME (st).tv_nsec)) ;
    ce->ce_dev = htonl (static_cast<uint32_t> (st.st_dev)) ;
    ce->ce_ino = htonl (static_cast<uint32_t> (st.st_ino)) ;
    // git does not store the permissions as they are: a file is 100644 or 100755, a symlink 120000
    uint32_t mode = S_ISLNK (st.st_mode) ? 0120000 : (0100000 | ((st.st_mode & 0100) ? 0755 : 0644)) ;
    ce->ce_mode = htonl (mode) ;
    ce->ce_uid = htonl (static_cast<uint32_t> (st.st_uid)) ;
    ce->ce_gid = htonl (static_cast<uint32_t> (st.st_gid)) ;
    ce->ce_size = htonl (static_cast<uint32_t> (st.st_size)) ;
    std::memcpy (ce->sha1, sha1.data(), sha1.size()) ;
    // the name length lives in the low 12 bits of the flags, 0xfff meaning "that long or longer"
    ce->ce_flags = htons (static_cast<uint16_t> (std::min<size_t> (nameLen, CE_NAMEMASK))) ;

    // A file and a directory of the same name cannot both be in the index:
    // adding "a/b/c" drops "a" and "a/b", adding "a" drops everything below "a/"
    for (size_t slash = name.find ('/'); slash != std::string::npos; slash = name.find ('/', slash + 1))
        remove_entry (name.substr (0, slash)) ;
    const std::string below = name + '/' ;
    size_t first = find_position_in_sorted_index (below).first ;
    while (first < active_cache.size() && strncmp (active_cache[first]->name, below.c_str(), below.size()) == 0)
        active_cache.erase (active_cache.begin() + first) ;

    auto [pos, found] = find_position_in_sorted_index (name) ;
    if (found)
        active_cache[pos] = std::move (ce) ;
    else
        active_cache.insert (active_cache.begin() + pos, std::move (ce)) ;
    return true ;
}

bool CacheDir::remove_entry (const std::string& name)
{
    auto [pos, found] = find_position_in_sorted_index (name) ;
    if (!found)
        return false ;
    active_cache.erase (active_cache.begin() + pos) ;
    return true ;
}

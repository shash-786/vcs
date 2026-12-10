#include "TreeWriter.h"
#include "hash/Hex.h"
#include <sstream>

Result<std::string, errorcode> TreeWriter::write_tree(const CacheDir& cache)
{
    size_t pos = 0 ;
    return write_dir(cache.entries(), pos, "") ;
}

// The tree of the entries below `prefix` ("" or "src/api/"), starting at entries[pos]; `pos` ends up after them.
// The index is sorted like a tree is, so the entries of a directory are together and in the right order
Result<std::string, errorcode> TreeWriter::write_dir(const std::vector<cache_entry_ptr>& entries, size_t& pos, const std::string& prefix)
{
    std::string content ;

    while (pos < entries.size()) {
        const cache_entry* ce = entries[pos].get() ;
        std::string name = ce->name ;
        if (name.compare(0, prefix.size(), prefix) != 0)
            break ;         // the next entry is not in this directory: it is done

        std::string rest = name.substr(prefix.size()) ;
        size_t slash = rest.find('/') ;
        if (slash == std::string::npos) {
            // a file: "<mode> <name>\0<20 raw bytes of the blob id>"
            std::ostringstream mode ;
            mode << std::oct << cache_entry_mode(ce) ;
            content += mode.str() + " " + rest + '\0' + std::string(ce->sha1, ce->sha1 + 20) ;
            pos++ ;
        } else {
            // a directory: everything in it is next, and that makes a tree of its own
            std::string dir = rest.substr(0, slash) ;
            auto sub = write_dir(entries, pos, prefix + dir + "/") ;
            if (sub.err_present())
                return sub ;
            auto raw = Hash::hex_to_raw(sub.value()) ;
            content += "40000 " + dir + '\0' + std::string(raw->begin(), raw->end()) ;
        }
    }

    return store.write_object(Object::type::OBJECT_TREE, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(content.data()), content.size())) ;
}

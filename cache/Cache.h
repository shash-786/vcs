#pragma once
#include <arpa/inet.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <sys/stat.h>

#define CACHE_SIGNATURE 0x44495243	/* "DIRC" */
#define CE_NAMEMASK  (0x0fff)
#define CE_VALID     (0x8000)
#define ce_namelen(ce) (CE_NAMEMASK & ntohs((ce)->ce_flags))
#define cache_entry_size(len) ((offsetof(struct cache_entry,name) + (len) + 8) & ~7)
#define ce_size(ce) cache_entry_size(ce_namelen(ce))

struct cache_header {
	uint32_t hdr_signature ;
	uint32_t hdr_version ;
	uint32_t hdr_entries ;
} ;

struct cache_time {
	uint32_t sec ;
	uint32_t nsec ;
} ;

struct cache_entry {
	struct cache_time ce_ctime ;
	struct cache_time ce_mtime ;
	uint32_t ce_dev ;
	uint32_t ce_ino ;
	uint32_t ce_mode ;
	uint32_t ce_uid ;
	uint32_t ce_gid ;
	uint32_t ce_size ;
	uint8_t sha1[20] ;
	uint16_t ce_flags ;
	// We had initially using std::string for this
	char name[0]; 
} ;

using cache_entry_ptr = std::unique_ptr<cache_entry, void(*)(void*)> ;

// the fixed part of an entry is 62 bytes on disk
static_assert (offsetof (cache_entry, name) == 62, "cache_entry no longer matches the on-disk entry layout") ;

// Number of bytes an entry takes: the fixed part, the name and its NULs, a multiple of 8.
// The name length is capped at 0xfff in the flags, so longer names have to be measured
inline size_t cache_entry_bytes (const cache_entry* ce)
{
	size_t len = ce_namelen (ce) ;
	if (len == CE_NAMEMASK)
		len = strlen (ce->name) ;
	return cache_entry_size (len) ;
}

// The fields of a cache_entry are kept in network byte order, exactly as they are on disk.
// This hands out the mode as a plain number: 0100644, 0100755 or 0120000
inline uint32_t cache_entry_mode (const cache_entry* ce)
{
	return ntohl (ce->ce_mode) ;
}

// The mode git records for a file: 100644, or 100755 when the owner may execute it, and 120000
// for a symlink. Any other permission bit is not kept
inline uint32_t cache_mode_of (const struct stat& st)
{
	return S_ISLNK (st.st_mode) ? 0120000 : (0100000 | ((st.st_mode & 0100) ? 0755 : 0644)) ;
}

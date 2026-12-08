#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// A commit object is text: tree, parent (none or more), author, committer, a blank line, the message

// Who and when: "Ada Lovelace <ada@example.com> 1700000000 +0530"
struct Signature {
    std::string name ;
    std::string email ;
    int64_t when = 0 ;              // seconds since 1970
    std::string tz = "+0000" ;      // the zone of the one who made it, as it is written: "+0530", "-0800"

    std::string to_string() const ;
    static std::optional<Signature> parse(const std::string& text) ;
} ;

struct CommitInfo {
    std::string tree ;                      // id of the root tree
    std::vector<std::string> parents ;      // ids of the commits before this one
    Signature author ;
    Signature committer ;
    std::string message ;                   // as it is stored: what follows the blank line

    // the text of the commit object
    std::string serialize() const ;
    // nullopt if `content` is not a commit
    static std::optional<CommitInfo> parse(std::span<const uint8_t> content) ;
} ;

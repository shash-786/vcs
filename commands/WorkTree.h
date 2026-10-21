#pragma once
#include <vector>
#include <string>
#include <memory>

struct worktree_entry {
    std::string name ;
} ;

struct directory_ignore_ruleset {
    int nr = 0 ;
    struct entry {
        // the pattern, without the leading '!' / '/' and the trailing '/' (those are the flags below)
        std::string rule ;
        // directory of the .gitignore the rule came from: "" or "src/"
        std::string base ;
        bool negate = false ;       // started with '!': include instead of exclude
        bool dir_only = false ;     // ended with '/': only matches directories
        bool anchored = false ;     // had a '/' in the beginning or middle: relative to `base`, not any level below it
    } ;
    std::vector<entry>  rules ;
} ;

struct worktree {
    // NOTE: we will only be storing file names here sorted
    std::vector<worktree_entry> files ;
    std::unique_ptr<directory_ignore_ruleset> dr;
} ;

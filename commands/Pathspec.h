#pragma once
#include <optional>
#include <string>

// Pathspecs are what the user types after `add` / `rm`: "src", "src/", "*.cc", "../README" ...
// `add` and `rm` share the rules, so they live here.
namespace Pathspec
{
    // How a pathspec matched a path. The order matters: a pathspec that only ever matched
    // Recursive (it names a directory, or is '.') needs `-r` for `rm`.
    enum class Match { None = 0, Recursive, Fnmatch, Exact } ;

    // `spec` and `path` are both relative to the root of the work tree
    Match match (const std::string& spec, const std::string& path) ;

    // Turn a pathspec typed relative to the current directory into one relative to the root of the
    // work tree.
    //   prefix : the current directory relative to the root: "" at the root, "src/api/" below it
    //   root   : absolute path of the work tree (only needed to accept absolute pathspecs)
    // './' and '../' are folded away wherever they appear; a name that merely starts with a dot
    // (.gitignore, ..foo) is just a name. A trailing '/' is kept, and '.' / '..' name a directory.
    // nullopt when the path points outside the work tree.
    std::optional<std::string> resolve (const std::string& prefix, const std::string& root, const std::string& path) ;
}

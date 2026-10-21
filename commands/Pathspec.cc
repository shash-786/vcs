#include "Pathspec.h"
#include <fnmatch.h>
#include <vector>

Pathspec::Match Pathspec::match (const std::string& spec, const std::string& path)
{
    // Case where the spec is '.' so it was resolved to '' (the root of the work tree): it names everything
    if (!spec.size())
        return Match::Recursive ;

    if (path.compare(0, spec.size(), spec)) {
        // meaning `path` is not matching upto `spec`
        // case could be `spec` = 'README' with path = 'EMDAER'
        // or `spec` = 'src/main.cc' `path` = 'src/main.py'
        // or `spec` = '*.cc' with path = 'main.cc'
        if (fnmatch(spec.c_str(), path.c_str(), 0) == 0)
            return Match::Fnmatch ;
        return Match::None ;
    }

    /*
    This would cover both the cases where the
    2 suspects are exactly equal and the one case
    where spec = 'src' and the path = 'src/main.cc'

    So recursive and equal are being matched here

    but wait this would also match
    `spec` = 'src' and path = 'src_backup', so look at what follows the match
    */
    if (spec.size() == path.size())
        return Match::Exact ;
    // if `spec` = 'src/' or if `spec` = 'src' and path = 'src/main.cc'
    if (spec.back() == '/' || path[spec.size()] == '/')
        return Match::Recursive ;
    return Match::None ;
}

std::optional<std::string> Pathspec::resolve (const std::string& prefix, const std::string& root, const std::string& path)
{
    // the directory the pathspec ends up relative to, one component per element
    std::vector<std::string> parts ;
    std::string rest = path ;

    if (!path.empty() && path[0] == '/') {
        // an absolute path is fine, as long as it is inside the work tree
        bool inside = !root.empty() && path.compare(0, root.size(), root) == 0
                      && (path.size() == root.size() || path[root.size()] == '/') ;
        if (!inside)
            return std::nullopt ;
        rest = path.substr(root.size()) ;
    } else {
        // relative to where the user is: start from `prefix`
        size_t i = 0 ;
        while (i < prefix.size()) {
            size_t end = prefix.find('/', i) ;
            if (end == std::string::npos)
                end = prefix.size() ;
            if (end > i)
                parts.push_back(prefix.substr(i, end - i)) ;
            i = end + 1 ;
        }
    }

    // Walk the components: '.' stays where it is, '..' goes up, anything else goes down.
    // Only a component that is exactly '.' or '..' is special: '.gitignore' and '..foo' are names.
    bool names_a_dir = true ;       // "", ".", ".." and "dir/" all name a directory
    size_t i = 0 ;
    while (i <= rest.size()) {
        size_t end = rest.find('/', i) ;
        if (end == std::string::npos)
            end = rest.size() ;
        std::string component = rest.substr(i, end - i) ;

        if (component.empty() || component == ".") {
            names_a_dir = true ;
        } else if (component == "..") {
            if (parts.empty())
                return std::nullopt ;       // above the root of the work tree
            parts.pop_back() ;
            names_a_dir = true ;
        } else {
            parts.push_back(component) ;
            names_a_dir = false ;
        }
        i = end + 1 ;
    }

    std::string resolved ;
    for (size_t k = 0; k < parts.size(); k++) {
        if (k)
            resolved.push_back('/') ;
        resolved += parts[k] ;
    }
    if (names_a_dir && !resolved.empty())
        resolved.push_back('/') ;
    return resolved ;
}

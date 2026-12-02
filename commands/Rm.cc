#include "Rm.h"
#include "Pathspec.h"
#include "compression/ZlibCompression.h"
#include "hash/Hex.h"
#include "hash/SHA1Hash.h"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <string_view>
#include <sys/stat.h>

namespace
{
    const char* USAGE = "usage: vcs rm [-f | --force] [-n | --dry-run] [-r] [--cached] [--ignore-unmatch] [-q | --quiet] [--] <pathspec>..." ;

    struct Options {
        bool force = false ;            // -f               do not check for local changes
        bool dry_run = false ;          // -n               only show what would be removed
        bool recursive = false ;        // -r               directories are allowed
        bool cached = false ;           // --cached         only remove from the index, keep the files
        bool ignore_unmatch = false ;   // --ignore-unmatch exit with 0 even if nothing matched
        bool quiet = false ;            // -q               do not list the files as they go
    } ;

    // Fills `opts` and `pathspecs`. Returns -1 to go on, otherwise the exit code to stop with
    int parse_options (const std::vector<std::string>& args, Options& opts, std::vector<std::string>& pathspecs)
    {
        bool options_done = false ;
        for (const std::string& a : args) {
            if (!options_done && a == "--") {
                options_done = true ;
                continue ;
            }
            if (!options_done && a.size() > 1 && a[0] == '-') {
                bool known = true ;
                if (a[1] == '-') {
                    if (a == "--force") opts.force = true ;
                    else if (a == "--dry-run") opts.dry_run = true ;
                    else if (a == "--cached") opts.cached = true ;
                    else if (a == "--ignore-unmatch") opts.ignore_unmatch = true ;
                    else if (a == "--quiet") opts.quiet = true ;
                    else known = false ;
                } else {
                    // short flags can be bundled: -rf
                    for (size_t k = 1; k < a.size() && known; k++) {
                        switch (a[k]) {
                        case 'f': opts.force = true ; break ;
                        case 'n': opts.dry_run = true ; break ;
                        case 'r': opts.recursive = true ; break ;
                        case 'q': opts.quiet = true ; break ;
                        default: known = false ;
                        }
                    }
                }
                if (!known) {
                    std::cerr << "error: unknown option '" << a << "'" << std::endl << USAGE << std::endl ;
                    return 129 ;
                }
                continue ;
            }
            pathspecs.push_back (a) ;
        }
        return -1 ;
    }

    // First line of a small text file, without the line ending. "" if it cannot be read
    std::string first_line (const std::filesystem::path& file)
    {
        std::ifstream in (file) ;
        std::string line ;
        if (!in.is_open() || !std::getline (in, line))
            return "" ;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back() ;
        return line ;
    }

    // "100644" -> 0100644
    bool parse_octal (std::string_view text, uint32_t& value)
    {
        if (text.empty())
            return false ;
        value = 0 ;
        for (char c : text) {
            if (c < '0' || c > '7')
                return false ;
            value = value * 8 + (c - '0') ;
        }
        return true ;
    }

    /*
    The tree of the commit HEAD points at, read straight from the loose objects, so that `rm` can
    tell whether what is in the index is what was committed.

    Packed refs and packed objects are not understood. For those a lookup simply fails, which
    makes `rm` cautious (it then thinks the index differs from HEAD), never careless.
    */
    class HeadTree
    {
    public:
        explicit HeadTree (const std::filesystem::path& git_dir_) : git_dir (git_dir_) { load () ; }

        // The mode and the id of `path` (relative to the root of the work tree) in HEAD's tree.
        // false if HEAD has no such file, or if it cannot be read
        bool lookup (const std::string& path, uint32_t& mode, Hash::Sha1Raw& id)
        {
            if (tree_id.empty())
                return false ;

            std::string current = tree_id ;
            size_t start = 0 ;
            while (true) {
                size_t slash = path.find ('/', start) ;
                std::string name = path.substr (start, slash == std::string::npos ? std::string::npos : slash - start) ;

                auto tree = read_object (current, "tree") ;
                if (!tree)
                    return false ;
                uint32_t entry_mode ;
                Hash::Sha1Raw entry_id ;
                if (!find_entry (*tree, name, entry_mode, entry_id))
                    return false ;

                if (slash == std::string::npos) {
                    mode = entry_mode ;
                    id = entry_id ;
                    return true ;
                }
                // there is more path to go: this has to be a directory
                if (entry_mode != 040000)
                    return false ;
                current = Hash::raw_to_hex (entry_id) ;
                start = slash + 1 ;
            }
        }

    private:
        std::filesystem::path git_dir ;
        // hex id of the tree of the HEAD commit. Empty when there is no commit we can read
        std::string tree_id ;
        // loose objects read so far: id -> "<type> <size>\0<content>"
        std::map<std::string, std::string> objects ;

        void load ()
        {
            std::string head = first_line (git_dir / "HEAD") ;
            // "ref: refs/heads/main": the id of the commit is in that file. Otherwise HEAD is detached and holds the id itself
            std::string commit = head.rfind ("ref: ", 0) == 0 ? first_line (git_dir / head.substr (5)) : head ;
            if (!Hash::hex_to_raw (commit))
                return ;        // no commit yet (unborn branch), or a ref that only lives in packed-refs

            auto body = read_object (commit, "commit") ;
            // the first line of a commit is "tree <40 hex digits>"
            if (body && body->size() >= 45 && body->substr (0, 5) == "tree " && Hash::hex_to_raw (body->substr (5, 40)))
                tree_id = std::string (body->substr (5, 40)) ;
        }

        // The content of the loose object `id`, if it exists and is of type `type`
        std::optional<std::string_view> read_object (const std::string& id, const std::string& type)
        {
            auto cached = objects.find (id) ;
            if (cached == objects.end()) {
                std::filesystem::path file = git_dir / "objects" / id.substr (0, 2) / id.substr (2) ;
                if (!std::filesystem::exists (file))
                    return std::nullopt ;
                Compression::ZlibUtils zlib ;
                auto inflated = zlib.decompress (file) ;
                if (inflated.err_present())
                    return std::nullopt ;
                std::vector<uint8_t> bytes = inflated.value() ;
                cached = objects.emplace (id, std::string (bytes.begin(), bytes.end())).first ;
            }

            // "<type> <size>\0<content>"
            const std::string& object = cached->second ;
            size_t nul = object.find ('\0') ;
            if (nul == std::string::npos || object.compare (0, type.size() + 1, type + " ") != 0)
                return std::nullopt ;
            return std::string_view (object).substr (nul + 1) ;
        }

        // `name` in the content of a tree object: "<mode> <name>\0<20 raw bytes>" one after the other
        static bool find_entry (std::string_view tree, std::string_view name, uint32_t& mode, Hash::Sha1Raw& id)
        {
            size_t p = 0 ;
            while (p < tree.size()) {
                size_t space = tree.find (' ', p) ;
                if (space == std::string_view::npos)
                    return false ;
                size_t nul = tree.find ('\0', space + 1) ;
                if (nul == std::string_view::npos || tree.size() - nul - 1 < id.size())
                    return false ;

                if (tree.substr (space + 1, nul - space - 1) == name) {
                    if (!parse_octal (tree.substr (p, space - p), mode))
                        return false ;
                    std::memcpy (id.data(), tree.data() + nul + 1, id.size()) ;
                    return true ;
                }
                p = nul + 1 + id.size() ;
            }
            return false ;
        }
    } ;

    // Does the work tree have something else than the index says about this file?
    bool differs_from_index (const cache_entry* ce, const struct stat& st)
    {
        // the mode the way the index would store it: 100644, 100755 or 120000
        uint32_t mode = S_ISLNK (st.st_mode) ? 0120000 : (0100000 | ((st.st_mode & 0100) ? 0755 : 0644)) ;
        if (mode != cache_entry_mode (ce))
            return true ;

        // the id its content would get as a blob: sha1 of "blob <size>\0<content>"
        Hash::SHA1Hash hasher ;
        Result<std::string, errorcode> id = errorcode::Unknown ;
        if (S_ISLNK (st.st_mode)) {
            // a symlink's blob is the text of the link, not what it points at
            std::error_code ec ;
            std::string target = std::filesystem::read_symlink(std::filesystem::path(ce->name), ec).string();
            if (ec)
                return true ;
            std::string header = "blob " + std::to_string (target.size()) + '\0' ;
            id = hasher.compute_hash (header, std::span<const uint8_t> (reinterpret_cast<const uint8_t*> (target.data()), target.size())) ;
        } else {
            std::string header = "blob " + std::to_string (st.st_size) + '\0' ;
            id = hasher.compute_hash (header, std::filesystem::path (ce->name)) ;
        }
        if (id.err_present())
            return true ;       // cannot tell, so be careful
        auto raw = Hash::hex_to_raw (id.value()) ;
        return !raw || std::memcmp (raw->data(), ce->sha1, raw->size()) != 0 ;
    }

    void print_error_files (const std::vector<std::string>& files, const char* one, const char* many, const char* hint)
    {
        if (files.empty())
            return ;
        std::cerr << "error: " << (files.size() == 1 ? one : many) ;
        for (const std::string& f : files)
            std::cerr << "\n    " << f ;
        std::cerr << "\n" << hint << std::endl ;
    }

    /*
    What git does before it removes anything: do not lose work. For every file that is about to go:

      local changes  = the file in the work tree is not what the index says
      staged changes = what the index says is not what the HEAD commit has
                       (so always true before the first commit)

    Without -f the removal is refused if there are staged changes or local changes.
    With --cached only the index is touched, and it is refused only when the index entry would
    be lost for good: staged changes AND local changes, so neither the file nor HEAD has that content.
    Returns the exit code to stop with, 0 to go on
    */
    int check_local_mod (const std::vector<const cache_entry*>& matched, const std::filesystem::path& git_dir, bool index_only)
    {
        HeadTree head (git_dir) ;
        std::vector<std::string> files_cached, files_staged, files_local ;

        for (const cache_entry* ce : matched) {
            struct stat st ;
            if (lstat (ce->name, &st) < 0)
                continue ;      // already gone from the work tree
            if (S_ISDIR (st.st_mode))
                continue ;      // it was a file and is a directory now

            bool local_changes = differs_from_index (ce, st) ;

            uint32_t mode ;
            Hash::Sha1Raw id ;
            bool staged_changes = !head.lookup (ce->name, mode, id)
                                  || mode != cache_entry_mode (ce)
                                  || std::memcmp (id.data(), ce->sha1, id.size()) != 0 ;

            if (local_changes && staged_changes) {
                files_cached.push_back (ce->name) ;
            } else if (!index_only) {
                if (staged_changes)
                    files_staged.push_back (ce->name) ;
                if (local_changes)
                    files_local.push_back (ce->name) ;
            }
        }

        print_error_files (files_cached,
                           "the following file has staged content different from both the\nfile and the HEAD:",
                           "the following files have staged content different from both the\nfile and the HEAD:",
                           "(use -f to force removal)") ;
        print_error_files (files_staged,
                           "the following file has changes staged in the index:",
                           "the following files have changes staged in the index:",
                           "(use --cached to keep the file, or -f to force removal)") ;
        print_error_files (files_local,
                           "the following file has local modifications:",
                           "the following files have local modifications:",
                           "(use --cached to keep the file, or -f to force removal)") ;

        return (files_cached.empty() && files_staged.empty() && files_local.empty()) ? 0 : 1 ;
    }

    // Delete a tracked path from the work tree. One that is already gone is fine.
    // Like git, take the directories that become empty with it, except the one the user is
    // standing in (`keep_dir`, relative to the root): that would pull the floor from under their shell
    bool remove_path (FS::FSManager& manager, const std::string& name, const std::string& keep_dir)
    {
        std::error_code ec ;
        auto status = std::filesystem::symlink_status (name, ec) ;
        if (!ec && std::filesystem::exists (status) && !manager.removeFile (name))
            return false ;

        for (std::filesystem::path dir = std::filesystem::path (name).parent_path(); !dir.empty(); dir = dir.parent_path()) {
            if (dir.string() == keep_dir)
                break ;
            // this only succeeds on an empty directory
            std::filesystem::remove (dir, ec) ;
            if (ec)
                break ;
        }
        return true ;
    }
}

int Command::Rm::execute (std::vector<std::string>& args)
{
    Options opts ;
    std::vector<std::string> pathspecs ;
    int rc = parse_options (args, opts, pathspecs) ;
    if (rc >= 0)
        return rc ;
    if (pathspecs.empty()) {
        std::cerr << "fatal: No pathspec was given. Which files should I remove?" << std::endl ;
        return 128 ;
    }

    // The pathspecs were typed relative to where the user is, the index speaks from the root of
    // the work tree (which is where we are running, see setup_git_dir)
    std::vector<std::string> resolved ;
    for (const std::string& spec : pathspecs) {
        auto r = Pathspec::resolve (prefix, repo.getRoot().string(), spec) ;
        if (!r) {
            std::cerr << "fatal: " << spec << ": '" << spec << "' is outside repository at '" << repo.getRoot().string() << "'" << std::endl ;
            return 128 ;
        }
        resolved.push_back (*r) ;
    }

    if (!cache.read_index()) {
        std::cerr << "fatal: index file corrupt" << std::endl ;
        return 128 ;
    }

    // Which entries of the index do the pathspecs name, and how did each pathspec match
    std::vector<Pathspec::Match> best (resolved.size(), Pathspec::Match::None) ;
    std::vector<const cache_entry*> matched ;
    for (const cache_entry_ptr& ce : cache.entries()) {
        const std::string name (ce->name) ;
        bool hit = false ;
        for (size_t i = 0; i < resolved.size(); i++) {
            Pathspec::Match m = Pathspec::match (resolved[i], name) ;
            if (m == Pathspec::Match::None)
                continue ;
            hit = true ;
            if (static_cast<int> (m) > static_cast<int> (best[i]))
                best[i] = m ;
        }
        if (hit)
            matched.push_back (ce.get()) ;
    }

    for (size_t i = 0; i < resolved.size(); i++) {
        if (best[i] == Pathspec::Match::None) {
            if (opts.ignore_unmatch)
                continue ;
            std::cerr << "fatal: pathspec '" << pathspecs[i] << "' did not match any files" << std::endl ;
            return 128 ;
        }
        // it only matched because it names a directory (or is '.'): that needs -r
        if (best[i] == Pathspec::Match::Recursive && !opts.recursive) {
            std::cerr << "fatal: not removing '" << (pathspecs[i].empty() ? "." : pathspecs[i]) << "' recursively without -r" << std::endl ;
            return 128 ;
        }
    }
    if (matched.empty())
        return 0 ;

    if (!opts.force) {
        rc = check_local_mod (matched, repo.getGitPath(), opts.cached) ;
        if (rc)
            return rc ;
    }

    // `matched` points into the index: take the names before the entries go
    std::vector<std::string> names ;
    for (const cache_entry* ce : matched)
        names.push_back (ce->name) ;

    // First the index. It only changes in memory, it is written once everything else worked
    for (const std::string& name : names) {
        if (!opts.quiet)
            std::cout << "rm '" << name << "'" << std::endl ;
        cache.remove_entry (name) ;
    }

    if (opts.dry_run)
        return 0 ;

    // Then the work tree. If the very first removal fails we stop before anything is lost, once
    // one worked we carry on (like git) so the index and the work tree do not drift apart
    if (!opts.cached) {
        // the directory the user is standing in, relative to the root ("sub" for "sub/")
        std::string here = prefix ;
        if (!here.empty() && here.back() == '/')
            here.pop_back() ;

        bool removed = false ;
        for (const std::string& name : names) {
            if (remove_path (manager, name, here)) {
                removed = true ;
                continue ;
            }
            if (!removed) {
                std::cerr << "fatal: vcs rm: '" << name << "': unable to remove it" << std::endl ;
                return 128 ;
            }
        }
    }

    if (!cache.write_index()) {
        std::cerr << "fatal: Unable to write new index file" << std::endl ;
        return 128 ;
    }
    return 0 ;
}

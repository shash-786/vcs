#include "Add.h"
#include "Pathspec.h"
#include "hash/Hex.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <dirent.h>
#include <string.h>
#include <fnmatch.h>
#include <sys/stat.h>

bool Command::Add::match (const std::string& to_match, const std::string& with, std::vector<bool>& seen, int i) {
    // The rules themselves (exact, directory prefix, glob) live in Pathspec::match, `rm` shares them
    if (Pathspec::match(to_match, with) == Pathspec::Match::None)
        return false ;
    return seen[i] = true ;
}

void Command::Add::filter_work_tree_files(worktree& w, std::span<const std::string> args, std::vector<bool>& seen)
{
    seen.assign(args.size(), false) ;

    size_t dst = 0 ;
    for (size_t src = 0; src < w.files.size(); src++) {
        bool keep = false ;
        for (size_t i = 0; i < args.size(); i++) {
            // no early break: every pathspec that matches this file has to get its `seen` flag
            if (match(args[i], w.files[src].name, seen, i))
                keep = true ;
        }
        if (!keep)
            continue ;

        // never move an element onto itself: that leaves its name empty
        if (dst != src)
            w.files[dst] = std::move(w.files[src]) ;
        ++dst ;
    }
    w.files.resize(dst) ;
}

bool Command::Add::excluded (const std::string& suspect, worktree& w, bool is_dir) {
    /*
    we are checking for every dir entry whether it matches any of the ignore rules
    we use primarily the function fnmatch for matching the patterns

    The rules were prepared when they were read (push_excludes_from): the '!' and the
    leading / trailing '/' are already cut off and remembered as flags
    */
    for (int i = w.dr->nr - 1; i >= 0; i--) {
        const directory_ignore_ruleset::entry& entry = w.dr->rules[i] ;
        const std::string& base = entry.base ;

        // a rule like 'build/' only ever matches a directory
        if (entry.dir_only && !is_dir)
            continue ;

        bool matched = false ;
        if (!entry.anchored) {
            // The exclude rule does not contain any '/'
            // this means it is a simple rule either regex based or name based:
            // it is matched against the name alone, at whatever level
            size_t pos = suspect.rfind('/') ;
            const char* ptr = pos == std::string::npos ? suspect.c_str() : suspect.c_str() + pos + 1 ;
            matched = fnmatch(entry.rule.c_str(), ptr, 0) == 0 ;
        } else {
            // the rule belongs to the directory of its .gitignore (`base`, "src/" for src/.gitignore)
            // case where suspect = 'a'
            // and we are reading rules of src/ directory so base will be 'src/' rule could be '/api'
            if (suspect.size() < base.size())
                continue ;

            // this will match the suspect = 'api/' and base = 'src/'
            if (suspect.compare(0, base.size(), base) != 0)
                continue ;

            // finally do a match of the pattern
            // let's say pattern is '*.cc' and base is 'src/'
            // suspect is 'src/main.cc' we will compare
            // fnmatch('*.cc' , "main.cc", FNM_PATHNAME)
            // FNM_PATHNAME --> this flag is short for not greedy
            // without it '*.txt' will match both 'f.txt' and 'a/h.txt'
            matched = fnmatch(entry.rule.c_str(), suspect.c_str() + base.size(), FNM_PATHNAME) == 0 ;
        }

        // the last rule that matches wins, and a '!' rule says "include"
        if (matched)
            return !entry.negate ;
    }
    return false ;
}

void Command::Add::dir_add_entry (worktree& w, std::string& name, int len) {
    worktree_entry new_entry ;
    new_entry.name = name ;
    w.files.push_back(std::move(new_entry)) ;
}

int Command::Add::_read_work_tree_recursive(worktree& w, const std::string& path, const std::string& base) {
    DIR* dir = opendir(path.c_str()) ;
    std::string fullname = base ;
    size_t baselen = fullname.size() ;

    int contents = 0 ;
    if (dir) {
        struct dirent* d ;
        int excludes = push_excludes_from(w, base) ;
        while ((d = readdir(dir)) != nullptr) {

            auto type = d->d_type ;
            
            // Check whether the current entry is "." or ".." or ".git" if yes then skip it
            if (d->d_name[0] == '.' && (d->d_name[1] == '\0' || (d->d_name[1] == '.' && d->d_name[2] == '\0') || strcmp(d->d_name, ".git") == 0) ) {
                continue ;
            }

            // After every iteration we resize to the base length size
            // this is because we are reusing the same buffer
            // So for example if base is "src/"
            // first entry would be main.cc so fullname = "src/main.cc"
            // next entry is utils/ so we need to rewind back to "src/" and then
            // append "utils/" to it to make "src/utils/"
            fullname.resize(baselen) ;
            fullname.append(d->d_name) ;
            int de_name_len = strlen(d->d_name) ;

            // Sometimes the d_type field can be DT_UNKNOWN, especially on certain filesystems.
            // Check using the lstat sys call to get the conecrete type of THIS entry (`fullname`
            // is relative to the root of the work tree, which is where we are running)
            if (type == DT_UNKNOWN) {
                struct stat st ;
                if (lstat(fullname.c_str(), &st) == 0) {
                    if (S_ISDIR(st.st_mode)) type = DT_DIR ;
                    else if (S_ISREG(st.st_mode)) type = DT_REG ;
                    else if (S_ISLNK(st.st_mode)) type = DT_LNK ;
                }
            }

            // with -f the ignored files are not skipped
            if (!force && excluded(fullname, w, type == DT_DIR))
                continue ; 

            switch (type)
            {
            // FIXED: Added curly braces to create a specific scope for 'new_base'.
            // Without braces, 'new_base' is visible to the entire switch block.
            // If execution jumped to case DT_REG, it would bypass the constructor,
            // leaving 'new_base' uninitialized. However, the compiler knows the 
            // destructor must run at the end of the switch. Destroying an 
            // uninitialized object causes Undefined Behaviour/crashes, so the
            // compiler forbids it Although it is now being constructed else where 
            // remember the error
            case DT_DIR:
                fullname.push_back('/') ;
                contents += _read_work_tree_recursive(w, fullname, fullname) ;
                continue ; 
            case DT_REG:
                contents++ ;
                break ; 
            case DT_LNK:
                contents++ ;
                break ; 
            default:
                fprintf(stderr, "only regular files allowed skipping %s\n", d->d_name) ;
                continue ;
            }
            dir_add_entry(w, fullname, de_name_len) ;
        }
        // For every directory we read we need to pop the excludes we pushed
        // This is to ensure if we are inside the folder src/ we need to pop
        // rules of src/ because we don't want them to affect the parent directory or any
        // other directory in parent
        pop_excludes(w, excludes) ;
        closedir(dir) ;
    } else if (errno != ENOENT) {
        // a directory that does not exist is simply nothing to crawl (the pathspec check reports it)
        std::cerr << "warning: could not open directory '" << path << "': " << strerror(errno) << std::endl ;
    }
    return contents ;
}

void Command::Add::pop_excludes(worktree& w, int to_pop) {
    std::vector<directory_ignore_ruleset::entry>& rules = w.dr->rules ;
    while (to_pop > 0) {
        if (rules.empty()) {
            fprintf(stderr, "popping more than what was pushed") ;
            exit(1) ;
        }
        w.dr->rules.pop_back() ;
        // missed decrementing the total rules
        w.dr->nr-- ;
        to_pop-- ;
    }
}

int Command::Add::push_excludes_from(worktree& w, const std::filesystem::path& wd) {
    std::filesystem::path from = wd / ".gitignore" ;
    std::ifstream file(from) ;

    if (!file.is_open()) {
        return 0 ;
    }

    // Where this .gitignore lives, always spelled "" or "dir/sub/". The prefix walk in
    // read_work_tree used to say "src" and the crawl "src/", and `excluded` skipped the first kind
    std::string base = wd.string() ;
    if (!base.empty() && base.back() != '/')
        base.push_back('/') ;

    std::string line = "" ;
    int count = 0 ;

    while (std::getline(file, line)) {
        // CRLF files, and trailing spaces (which git ignores unless they are escaped with '\')
        if (!line.empty() && line.back() == '\r')
            line.pop_back() ;
        while (!line.empty() && line.back() == ' ' && (line.size() < 2 || line[line.size() - 2] != '\\'))
            line.pop_back() ;

        if (line.empty() || line[0] == '#') {
            continue ;
        }

        directory_ignore_ruleset::entry e ;
        e.base = base ;

        // If a rule starts with '!'
        // That means it is **TO BE INCLUDED**
        if (line[0] == '!') {
            e.negate = true ;
            line.erase(0, 1) ;
        }
        // A rule ending in '/' only matches directories
        if (!line.empty() && line.back() == '/') {
            e.dir_only = true ;
            line.pop_back() ;
        }
        // A '/' in the beginning or the middle ties the rule to the directory of this .gitignore,
        // without one it applies at any level below it
        e.anchored = line.find('/') != std::string::npos ;
        if (!line.empty() && line[0] == '/')
            line.erase(0, 1) ;
        if (line.empty())
            continue ;

        // Use std::move on line: it's a variable (lvalue) we can steal from to avoid a copy.
        e.rule = std::move(line) ;
        w.dr->rules.push_back(std::move(e)) ;
        ++count ;
    }

    file.close() ;
    w.dr->nr += count ;
    return count ;
}

void Command::Add::read_work_tree(worktree& w, const std::string& path, const std::string& base) {
    // responsible for crawling down the directory from base
    // and gathering all the files in 'w'

    if (base != "") {
        /* 
        common prefix exist **OPTIMISATION** 
        Thanks Linus :)
        only crawl from common prefix and not from

        if common prefix exists you are NOT starting from root
        So push all the exclude rules leading upto the prefix

        if prefix = "src/api/"

        inlcude .gitignore rules from "", "src/" "src/api/"
        */
        std::filesystem::path cwd = "" ;
        std::filesystem::path iter = base ;
        
        // Complexity O (pos + 1)
        // int pos = -1 ;
        // do {
        //     if (pos != -1) {
        //         cwd = cwd / base.substr(0, pos + 1) ;
        //     }

        //     push_excludes_from(cwd) ;
        //     pos = base.find('/', pos + 1) ;
        // } while (pos != std::string::npos) ;
        
        push_excludes_from(w, cwd) ;

        // "src/api/" itself is read by the crawl, so only its ancestors are pushed here:
        // otherwise its rules would be in twice
        size_t components = 0, pushed = 0 ;
        for (std::filesystem::path component: iter) {
            if (!component.empty())
                components++ ;
        }
        for (std::filesystem::path component: iter) {
            if (component.empty()) {
                continue;
            }
            if (++pushed == components)
                break ;
            cwd = cwd / component ;
            push_excludes_from(w, cwd) ;
        }
    }
    _read_work_tree_recursive(w, path, base) ;
    std::sort(w.files.begin(), w.files.end(), [](const worktree_entry& a, const worktree_entry& b) {
        return a.name < b.name ;
    }) ;
}

std::string Command::Add::find_common_root(std::span<const std::string> args) 
{
    if (args.empty())
        return "" ;

    std::string first = args[0] ;
    size_t pos = 0 ;
    // The common directory stops at the first wildcard: 's*/main.cc' has no directory in common
    // with anything, there is no directory called 's*' to crawl
    if ((pos = first.rfind('/', first.find_first_of("*?["))) == std::string::npos) {
        return "" ;
    }

    for (size_t i = 1; i < args.size() ; i++) {

        // if pos is 6 that means the current prefix length is 7
        // if the size of the string you are comparing is less that 7
        // no point in calling the compare function
        while (args[i].size() < pos + 1 || first.compare(0, pos + 1, args[i], 0, pos + 1) != 0) {

            /* 
            ["src/api/main.cc", "src/api/main1.cc", "src/main.cc", "main.cc"]

            at i = 2 pos will be shifted to 3 so prefix would be src/
            at i = 3 pos will be shitted to std::string::npos 

            so OVERALL common prefix will be ""
            */
            if (pos == 0)
                return "" ;
            pos = first.rfind('/', pos - 1) ;
            if (pos == std::string::npos) 
                return "" ;
        }
    }
    return first.substr(0, pos + 1) ;
}

void Command::Add::get_and_filter_work_tree_files(worktree& w, const std::vector<std::string>& args, std::vector<bool>& seen)
{
    std::string common_prefix = find_common_root(args) ;
    std::string base = "" ;
    std::string path = "." ;
    if (common_prefix != "") {
        path = base = common_prefix ;
    }

    read_work_tree(w, path, base) ;
    filter_work_tree_files(w, args, seen) ;
}

std::string Command::Add::_resolve(std::string& path) {
    // Kept for the tests, the work is done by Pathspec::resolve
    auto resolved = Pathspec::resolve(prefix, repo.getRoot().string(), path) ;
    if (!resolved) {
        std::cerr << "fatal: " << path << ": '" << path << "' is outside repository" << std::endl ;
        exit(128) ;
    }
    return *resolved ;
}

bool Command::Add::resolve_paths(std::vector<std::string>& paths)
{
    for (size_t i = 0; i < paths.size(); i++) {
        auto resolved = Pathspec::resolve(prefix, repo.getRoot().string(), paths[i]) ;
        if (!resolved) {
            std::cerr << "fatal: " << paths[i] << ": '" << paths[i] << "' is outside repository at '" << repo.getRoot().string() << "'" << std::endl ;
            return false ;
        }
        paths[i] = *resolved ;
    }
    return true ;
}

int Command::Add::execute(std::vector<std::string> &args) {
    // Flags: -n / --dry-run only shows the files that would be added
    //        -f / --force   does not skip the ignored files
    // Anything else that starts with a '-' is an error, the rest are pathspecs
    std::vector<std::string> pathspecs ;
    bool options_done = false ;
    dry_run = force = false ;
    for (const std::string& a : args) {
        if (!options_done && a == "--") {
            options_done = true ;
            continue ;
        }
        if (!options_done && a.size() > 1 && a[0] == '-') {
            bool known = true ;
            if (a[1] == '-') {
                if (a == "--dry-run") dry_run = true ;
                else if (a == "--force") force = true ;
                else known = false ;
            } else {
                // short flags can be bundled: -nf
                for (size_t k = 1; k < a.size() && known; k++) {
                    if (a[k] == 'n') dry_run = true ;
                    else if (a[k] == 'f') force = true ;
                    else known = false ;
                }
            }
            if (!known) {
                std::cerr << "error: unknown option '" << a << "'" << std::endl ;
                std::cerr << "usage: vcs add [-n | --dry-run] [-f | --force] [--] <pathspec>..." << std::endl ;
                return 129 ;
            }
            continue ;
        }
        pathspecs.push_back(a) ;
    }

    if (pathspecs.empty()) {
        std::cerr << "Nothing specified, nothing added." << std::endl ;
        std::cerr << "hint: Maybe you wanted to say 'vcs add .'?" << std::endl ;
        return 0 ;
    }

    // what the user typed, for the error messages
    const std::vector<std::string> originals = pathspecs ;
    if (!resolve_paths(pathspecs))
        return 128 ;

    if (!cache.read_index()) {
        std::cerr << "fatal: index file corrupt" << std::endl ;
        return 128 ;
    }

    auto w = std::make_unique<worktree>() ;
    w->dr = std::make_unique<directory_ignore_ruleset>() ;
    std::vector<bool> seen ;
    get_and_filter_work_tree_files(*w, pathspecs, seen) ;

    // A file that is in the index and not in the work tree any more was deleted: it leaves the index
    std::vector<std::string> gone ;
    for (const cache_entry_ptr& ce : cache.entries()) {
        bool hit = false ;
        for (size_t i = 0; i < pathspecs.size(); i++) {
            if (Pathspec::match(pathspecs[i], ce->name) != Pathspec::Match::None)
                seen[i] = hit = true ;
        }
        struct stat st ;
        if (hit && (lstat(ce->name, &st) != 0 || S_ISDIR(st.st_mode)))
            gone.push_back(ce->name) ;
    }

    // A pathspec has to name something: a file of the work tree, or one of the index. ("." always does)
    for (size_t i = 0; i < pathspecs.size(); i++) {
        if (!seen[i] && !pathspecs[i].empty()) {
            std::cerr << "fatal: pathspec '" << originals[i] << "' did not match any files" << std::endl ;
            return 128 ;
        }
    }

    // What there is to add: the files that are not in the index yet, and the ones that changed since
    std::vector<Staged> todo ;
    for (const worktree_entry& f : w->files) {
        struct stat st ;
        if (lstat(f.name.c_str(), &st) != 0)
            continue ;      // gone since the crawl

        const cache_entry* ce = cache.find(f.name) ;
        if (!ce || differs_from_index(ce, st))
            todo.push_back({f.name, st}) ;
    }

    if (dry_run) {
        for (const std::string& name : gone)
            std::cout << "remove '" << name << "'" << std::endl ;
        for (const Staged& s : todo)
            std::cout << "add '" << s.name << "'" << std::endl ;
        return 0 ;
    }

    // Every file is tried, so that all the problems get reported at once. But with one problem
    // nothing is added: the index stays what it was
    bool failed = false ;
    for (const Staged& s : todo)
        failed |= !stage(s) ;
    if (failed) {
        std::cerr << "fatal: adding files failed" << std::endl ;
        return 128 ;
    }

    for (const std::string& name : gone)
        cache.remove_entry(name) ;

    if ((!todo.empty() || !gone.empty()) && !cache.write_index()) {
        std::cerr << "fatal: Unable to write new index file" << std::endl ;
        return 128 ;
    }
    return 0 ;
}

// the content of a file, or the text of a symlink: what a blob is made of. false, and `why`, if it cannot be read
static bool read_blob_content(const std::string& path, std::vector<uint8_t>& content, std::string& why)
{
    std::error_code ec ;
    if (std::filesystem::is_symlink(path, ec)) {
        std::string target = std::filesystem::read_symlink(path, ec).string() ;
        if (ec) {
            why = ec.message() ;
            return false ;
        }
        content.assign(target.begin(), target.end()) ;
        return true ;
    }

    std::ifstream in(path, std::ios::binary) ;
    if (!in.is_open()) {
        why = std::strerror(errno) ;
        return false ;
    }
    content.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()) ;
    return true ;
}

// Does the file say something else than its index entry? The mode, or the content (by its blob id)
bool Command::Add::differs_from_index(const cache_entry* ce, const struct stat& st)
{
    if (cache_mode_of(st) != cache_entry_mode(ce))
        return true ;

    std::vector<uint8_t> content ;
    std::string why ;
    if (!read_blob_content(ce->name, content, why))
        return true ;       // cannot tell, so say it changed: staging it reports the problem

    auto id = store.hash_object(Object::type::OBJECT_BLOB, content) ;
    auto raw = id.success() ? Hash::hex_to_raw(id.value()) : std::nullopt ;
    /*
    • Pointer-like syntax. If you have std::optional<std::string> opt = "hello";, writing opt->size() calls .size() 
        directly on the underlying std::string. 
        No safety checks. Like *opt, the -> operator assumes the optional holds a value.
        Calling opt->member when the optional is empty (std::nullopt) results in undefined behavior 
        (typically a crash or segmentation fault)—it does not throw an exception.
    */
    return !raw || std::memcmp(raw->data(), ce->sha1, raw->size()) != 0 ;
}

// Store the file as a blob and put it in the index (in memory: the caller writes the index).
// false, after saying why, if that did not work
bool Command::Add::stage(const Staged& file)
{
    std::vector<uint8_t> content ;
    std::string why ;
    if (!read_blob_content(file.name, content, why)) {
        std::cerr << "error: open(\"" << file.name << "\"): " << why << std::endl ;
        std::cerr << "error: unable to index file '" << file.name << "'" << std::endl ;
        return false ;
    }

    auto id = store.write_object(Object::type::OBJECT_BLOB, content) ;
    if (id.err_present()) {
        std::cerr << "error: unable to index file '" << file.name << "'" << std::endl ;
        return false ;
    }
    return cache.add_entry(file.name, file.st, *Hash::hex_to_raw(id.value())) ;
}

#include "Refs.h"
#include "hash/Hex.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <optional>

namespace
{
    // The first line of a small text file, without the spaces around it. nullopt if there is no such file
    std::optional<std::string> read_file_and_get_first_line(const std::filesystem::path& file)
    {
        std::ifstream in(file) ;
        std::string line ;
        if (!in.is_open() || !std::getline(in, line))
            return std::nullopt ;

        size_t begin = line.find_first_not_of(" \t") ;
        if (begin == std::string::npos)
            return std::string() ;
        return line.substr(begin, line.find_last_not_of(" \t\r") - begin + 1) ;
    }

    std::string lowercase(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [] (unsigned char c) { return std::tolower(c) ; }) ;
        return text ;
    }

    // A ref lives below .git/refs, so it is "refs/..." and does not climb out of there with a ".."
    bool is_safe(const std::string& ref)
    {
        return ref.rfind("refs/", 0) == 0 && ref.find("..") == std::string::npos && ref.back() != '/' ;
    }

    // the id packed-refs has for `ref`: a line is "<id> <name>" (the lines of "#" and "^" are something else)
    std::optional<std::string> packed_ref(const std::filesystem::path& git_dir, const std::string& ref)
    {
        std::ifstream in(git_dir / "packed-refs") ;
        std::string line ;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back() ;
            if (line.size() > 41 && line[0] != '#' && line[0] != '^' && line[40] == ' ' && line.compare(41, std::string::npos, ref) == 0)
                return line.substr(0, 40) ;
        }
        return std::nullopt ;
    }
}

Result<std::string, errorcode> Refs::read_ref(const std::string& ref)
{
    if (!is_safe(ref))
        return errorcode::InvalidArgument ;

    auto id = read_file_and_get_first_line(repo.getGitPath() / ref) ;
    if (!id)
        id = packed_ref(repo.getGitPath(), ref) ;
    if (!id)
        return errorcode::NotFound ;

    if (!Hash::hex_to_raw(*id)) {
        std::cerr << "error: " << ref << " does not hold a commit id" << std::endl ;
        return errorcode::ReadError ;
    }
    return lowercase(*id) ;
}

Result<Refs::Head, errorcode> Refs::read_head()
{
    auto line = read_file_and_get_first_line(repo.getGitPath() / "HEAD") ;
    if (!line) {
        std::cerr << "error: unable to read HEAD" << std::endl ;
        return errorcode::ReadError ;
    }

    Head head ;
    if (line->rfind("ref:", 0) == 0) {
        // find_first_not_of "finds the index of the first character that is not a space or a tab, starting from index 4" 
        // ref:  refs/heads/main
        //       ^
        //       begin
        size_t begin = line->find_first_not_of(" \t", 4) ;
        head.ref = begin == std::string::npos ? "" : line->substr(begin) ;
        if (head.ref.rfind("refs/heads/", 0) != 0 || !is_safe(head.ref)) {
            std::cerr << "error: HEAD points at '" << head.ref << "', which is not a branch" << std::endl ;
            return errorcode::ReadError ;
        }
        // a branch without commits has no file yet, that is not a problem. A broken file is
        auto commit = read_ref(head.ref) ;
        if (commit.success())
            head.commit = commit.value() ;
        else if (commit.error() != errorcode::NotFound)
            return errorcode::ReadError ;

    } else if (Hash::hex_to_raw(*line)) {

        // Detached head situation
        // .git/HEAD will only hold the commit ID
        head.commit = lowercase(*line) ;

    } else {
        std::cerr << "error: HEAD does not hold a branch or a commit id" << std::endl ;
        return errorcode::ReadError ;
    }
    return head ;
}

bool Refs::update_ref(const std::string& ref, const std::string& commit)
{
    if (!is_safe(ref) || !Hash::hex_to_raw(commit)) {
        std::cerr << "error: cannot point '" << ref << "' at '" << commit << "'" << std::endl ;
        return false ;
    }

    std::filesystem::path path = repo.getGitPath() / ref ;
    std::error_code ec ;
    std::filesystem::create_directories(path.parent_path(), ec) ;
    if (ec) {
        std::cerr << "error: unable to create " << path.parent_path().string() << ": " << ec.message() << std::endl ;
        return false ;
    }
    return write_locked(path, lowercase(commit) + "\n") ;
}

// write to "<path>.lock", then rename it over `path`. A .lock that is there already means someone else is writing
bool Refs::write_locked(const std::filesystem::path& path, const std::string& text)
{
    std::filesystem::path lock = path ;
    lock += ".lock" ;
    if (manager.isPresent(lock)) {
        std::cerr << "fatal: Unable to create '" << lock.string() << "': File exists." << std::endl ;
        return false ;
    }

    std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(text.data()), text.size()) ;
    if (!manager.writeFile(lock.parent_path(), lock.filename().string(), bytes) || !manager.renameFile(lock, path)) {
        manager.removeFile(lock) ;
        std::cerr << "error: unable to write " << path.string() << std::endl ;
        return false ;
    }
    return true ;
}

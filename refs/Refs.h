#pragma once
#include <filesystem>
#include <string>
#include "common/errors.h"
#include "common/result.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"

// HEAD is "ref: refs/heads/main", or a commit id when detached. A branch is the file .git/refs/heads/main
// holding a commit id (.git/packed-refs is read too, where git gc moves them: a file wins)
class Refs {
    public:
    Refs(FS::FSManager&, Repo::Repository& repo_) : repo(repo_) {}

    // what HEAD says
    struct Head {
        std::string ref ;       // the branch it is on ("refs/heads/main"), empty when detached
        std::string commit ;    // the commit it names, empty if the branch has no commits yet
    } ;

    // ReadError if HEAD (or the branch it names) cannot be understood
    Result<Head, errorcode> read_head() ;
    // The id the ref ("refs/heads/main") points at. NotFound if there is no such ref, ReadError if it
    // is there but does not hold an id
    Result<std::string, errorcode> read_ref(const std::string& ref) ;

    private:
    Repo::Repository& repo ;
} ;

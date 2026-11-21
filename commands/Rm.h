#pragma once
#include "Command.h"
#include "cache/CacheDir.h"
#include "fs/FSManager.h"

namespace Command
{
    // vcs rm [-f | --force] [-n | --dry-run] [-r] [--cached] [--ignore-unmatch] [-q | --quiet] [--] <pathspec>...
    //
    // Removes the files the pathspecs name from the index and, unless --cached, from the work tree.
    // Like git it refuses to throw work away: see check_local_mod in Rm.cc.
    class Rm : public Command
    {
    public:
        int execute (std::vector<std::string>& args) override ;
        Rm(FS::FSManager& manager_, Repo::Repository& repo_, std::string prefix_) : manager(manager_), repo(repo_), prefix(prefix_), cache(manager_, repo_) {}

    private:
        FS::FSManager& manager ;
        Repo::Repository& repo ;
        // the current directory relative to the root of the work tree: "" or "src/api/"
        std::string prefix ;
        CacheDir cache ;
    } ;
}

#pragma once
#include "Command.h"
#include "cache/CacheDir.h"
#include "fs/FSManager.h"
#include "object_storage/ObjectStore.h"
#include "object_storage/TreeWriter.h"
#include "refs/Refs.h"

namespace Command
{
    // vcs commit -m <message>
    //
    // Records what the index holds as a new commit on the current branch
    class Commit : public Command
    {
    public:
        int execute (std::vector<std::string>& args) override ;
        Commit(FS::FSManager& manager_, Repo::Repository& repo_, std::string) : cache(manager_, repo_), store(manager_, repo_), refs(manager_, repo_), trees(store) {}

    private:
        CacheDir cache ;
        ObjectStore store ;
        Refs refs ;
        TreeWriter trees ;
    } ;
}

#pragma once
#include "Command.h"
#include "fs/FSManager.h"
#include "commands/WorkTree.h"

namespace Command 
{
    class Add : public Command 
    {
    public:
        int execute (std::vector<std::string>& args) override ;
        Add(FS::FSManager& manager_, Repo::Repository& repo_, std::string prefix_) : manager(manager_), repo(repo_), prefix(prefix_) {} 

        std::string _resolve(std::string& path) ;
        std::string find_common_root(std::span<const std::string> args) ;
        bool match (const std::string& to_match, const std::string& with, std::vector<bool>& seen, int i) ;

        // public so the tests can drive them directly
        int filter_work_tree_files(worktree& w, std::span<const std::string> args, std::span<const std::string> originals) ;
        bool excluded(const std::string& suspect, worktree& w, bool is_dir = false) ;
        int push_excludes_from(worktree& w, const std::filesystem::path& wd) ;
        void read_work_tree(worktree& w, const std::string& path, const std::string& base) ;

    private:
        FS::FSManager& manager ;
        Repo::Repository& repo ;
        std::string prefix ;
        bool dry_run = false ;
        bool force = false ;

        int _read_work_tree_recursive(worktree& w, const std::string& path, const std::string& base) ;
        bool resolve_paths(std::vector<std::string>& args) ;
        void pop_excludes(worktree& w, int to_pop) ;
        int get_and_filter_work_tree_files(worktree& w, const std::vector<std::string>& args, const std::vector<std::string>& originals) ;
        void dir_add_entry(worktree& w, std::string& name, int len) ;
    };
};

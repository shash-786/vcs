#pragma once
#include <filesystem>
#include <string>

class Configuration {
    /*
        A much simpler config loader
        we will just be parsing the name and
        email from the configuration files
        git reads: the one in the home directory
        (~/.gitconfig) and then the one of the
        repository (.git/config), which wins

        To set them use git itself, or edit the file
        git config --global user.name "Your Name"
        git config --global user.email "your.email@example.com"
    */
    public:
    // ~/.gitconfig, for every command
    static bool LoadGlobalConfig() ;
    // .git/config, once we know where the repository is
    static void LoadRepoConfig(const std::filesystem::path& git_dir) ;
    static const std::string& get_git_name() ;
    static const std::string& get_git_email() ;

    private:
    static std::string git_name ;
    static std::string git_email ;

    static void load_file(const std::filesystem::path& file) ;
};

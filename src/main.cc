#include <algorithm>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "config/Config.h"
#include "fs/FSManager.h"
#include "core/repo/Repository.h"
#include "commands/Add.h"
#include "commands/Commit.h"
#include "commands/Init.h"
#include "commands/Rm.h"

extern Result<std::string, errorcode> setup_git_dir(Repo::Repository& _r);

// The commands we know, in the order `vcs --help` lists them
static const std::vector<std::pair<std::string, std::string>> COMMANDS = {
    {"init", "Create an empty repository"},
    {"add", "Add file contents to the index"},
    {"rm", "Remove files from the working tree and from the index"},
    {"commit", "Record the changes of the index in a new commit"},
};

static void print_usage(std::ostream& out)
{
    out << "usage: vcs <command> [<args>]\n\ncommands:\n";
    for (const auto& [name, summary] : COMMANDS)
        out << "   " << std::left << std::setw(12) << name << summary << "\n";
}

int main(int argc, char *argv[])
{
    if (argc < 2)
    {
        print_usage(std::cout);
        return EXIT_FAILURE;
    }

    // The first word is the command. Its flags and arguments are the command's business: they go to it as typed
    std::string command = argv[1];
    std::vector<std::string> sub_args(argv + 2, argv + argc);

    if (command == "help" || command == "--help" || command == "-h")
    {
        print_usage(std::cout);
        return EXIT_SUCCESS;
    }

    auto known = std::find_if(COMMANDS.begin(), COMMANDS.end(), [&](const auto& c) { return c.first == command; });
    if (known == COMMANDS.end()) {
        std::cerr << "vcs: '" << command << "' is not a vcs command. See 'vcs --help'.\n";
        return EXIT_FAILURE;
    }

    if (!Configuration::LoadGlobalConfig())
    {
        std::cerr << "Unable to load the global configuration file\n";
        return EXIT_FAILURE;
    }

    auto& _r = Repo::Repository::getInstance() ;
    FS::FSManager _f ;
    std::unique_ptr<Command::Command> c ;

    if (command == "init") {
        c = std::make_unique<Command::Init>(_f, _r) ;
        return c->execute(sub_args) ;
    }

    auto setup = setup_git_dir(_r) ;
    if (setup.err_present())
        return EXIT_FAILURE ;
    Configuration::LoadRepoConfig(_r.getGitPath()) ;

    if (command == "add") {
        c = std::make_unique<Command::Add>(_f, _r, setup.value()) ;
    } else if (command == "rm") {
        c = std::make_unique<Command::Rm>(_f, _r, setup.value()) ;
    } else if (command == "commit") {
        c = std::make_unique<Command::Commit>(_f, _r, setup.value()) ;
    }

    return c->execute(sub_args) ;
}

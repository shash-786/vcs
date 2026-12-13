#include "Commit.h"
#include "config/Config.h"
#include "object_storage/CommitInfo.h"
#include <ctime>
#include <iostream>

static const char* USAGE = "usage: vcs commit -m <message>" ;

int Command::Commit::execute(std::vector<std::string> &args)
{
    if (args.size() != 2 || args[0] != "-m") {
        std::cerr << USAGE << std::endl ;
        return 129 ;
    }

    std::string message = args[1] ;
    message.erase(message.find_last_not_of(" \t\r\n") + 1) ;
    if (message.empty()) {
        std::cerr << "Aborting commit due to empty commit message." << std::endl ;
        return 1 ;
    }
    message += "\n" ;

    const std::string& name = Configuration::get_git_name() ;
    const std::string& email = Configuration::get_git_email() ;
    if (name.empty() || email.empty()) {
        std::cerr << "Author identity unknown\n\n*** Please tell me who you are.\n\nRun\n\n"
                     "  git config --global user.email \"you@example.com\"\n"
                     "  git config --global user.name \"Your Name\"\n\n"
                     "to set your account's default identity." << std::endl ;
        return 128 ;
    }
    // these are the characters a commit uses to tell the name from the address
    if (name.find_first_of("<>\n") != std::string::npos || email.find_first_of("<>\n") != std::string::npos) {
        std::cerr << "fatal: the name and the email cannot have a <, a > or a new line in them" << std::endl ;
        return 128 ;
    }

    if (!cache.read_index()) {
        std::cerr << "fatal: index file corrupt" << std::endl ;
        return 128 ;
    }

    auto head_result = refs.read_head() ;
    if (head_result.err_present())
        return 128 ;
    Refs::Head head = head_result.value() ;
    if (head.ref.empty()) {
        std::cerr << "fatal: HEAD is detached, vcs only commits on a branch" << std::endl ;
        return 128 ;
    }
    // "main" for "refs/heads/main"
    std::string branch = head.ref.substr(11) ;

    // the commit gets the tree of the index, and the commit HEAD is at as its parent
    auto tree = trees.write_tree(cache) ;
    if (tree.err_present()) {
        std::cerr << "fatal: unable to write the tree" << std::endl ;
        return 128 ;
    }

    CommitInfo commit ;
    commit.tree = tree.value() ;
    std::string parent_tree ;
    if (!head.commit.empty()) {
        auto parent = store.read_commit(head.commit) ;
        if (parent.err_present()) {
            std::cerr << "fatal: cannot read the commit " << head.commit << " that HEAD is at" << std::endl ;
            return 128 ;
        }
        parent_tree = parent.value().tree ;
        commit.parents.push_back(head.commit) ;
    }

    // a commit that does not change anything is not made (the first one needs something in it as well)
    bool nothing_new = head.commit.empty() ? cache.entries().empty() : commit.tree == parent_tree ;
    if (nothing_new) {
        std::cout << "On branch " << branch << "\nnothing to commit, use \"vcs add\" to stage changes" << std::endl ;
        return 1 ;
    }

    time_t now = std::time(nullptr) ;
    char zone[8] ;
    std::strftime(zone, sizeof(zone), "%z", std::localtime(&now)) ;           // "+0530"
    commit.author = commit.committer = Signature{name, email, static_cast<int64_t>(now), zone} ;
    commit.message = message ;

    std::string text = commit.serialize() ;
    auto id = store.write_object(Object::type::OBJECT_COMMIT, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size())) ;
    if (id.err_present()) {
        std::cerr << "fatal: unable to write the commit" << std::endl ;
        return 128 ;
    }
    if (!refs.update_ref(head.ref, id.value())) {
        std::cerr << "fatal: unable to update " << head.ref << std::endl ;
        return 128 ;
    }

    // "[main (root-commit) 4f33f20] the first line of the message"
    std::cout << "[" << branch << (head.commit.empty() ? " (root-commit) " : " ") << id.value().substr(0, 7) << "] "
              << message.substr(0, message.find('\n')) << std::endl ;
    return 0 ;
}

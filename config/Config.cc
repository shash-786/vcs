#include "Config.h"
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <fstream>

std::string Configuration::git_name ;
std::string Configuration::git_email ;

namespace
{
    std::string lowercase(std::string text)
    {
        for (char& c : text)
            c = std::tolower(static_cast<unsigned char>(c)) ;
        return text ;
    }

    // `text` without the spaces around it
    std::string trim(const std::string& text)
    {
        size_t begin = text.find_first_not_of(" \t\r") ;
        if (begin == std::string::npos)
            return "" ;
        return text.substr(begin, text.find_last_not_of(" \t\r") - begin + 1) ;
    }

    // What follows the = of a line: the quotes go (and what they hold stays as it is), so does a comment
    // that starts with # or ; outside of quotes, and the spaces at both ends
    std::string parse_value(const std::string& text)
    {
        std::string value ;
        bool quoted = false ;
        for (size_t i = 0; i < text.size(); i++) {
            char c = text[i] ;
            if (c == '\\' && i + 1 < text.size() && (text[i + 1] == '"' || text[i + 1] == '\\'))
                value += text[++i] ;
            else if (c == '"')
                quoted = !quoted ;
            else if (!quoted && (c == '#' || c == ';'))
                break ;
            else
                value += c ;
        }
        return trim(value) ;
    }
}

void Configuration::load_file(const std::filesystem::path& file)
{
    std::ifstream in(file) ;

    // we only want [user], not [user "work"] or any other section
    bool in_user = false ;
    std::string line ;
    while (std::getline(in, line)) {
        line = trim(line) ;
        if (line.empty() || line[0] == '#' || line[0] == ';')
            continue ;

        if (line[0] == '[') {
            in_user = lowercase(trim(line.substr(1, line.find(']') - 1))) == "user" ;
            continue ;
        }

        size_t equals = line.find('=') ;
        if (!in_user || equals == std::string::npos)
            continue ;
        std::string key = lowercase(trim(line.substr(0, equals))) ;
        if (key == "name")
            git_name = parse_value(line.substr(equals + 1)) ;
        else if (key == "email")
            git_email = parse_value(line.substr(equals + 1)) ;
    }
}

bool Configuration::LoadGlobalConfig()
{
    git_name.clear() ;
    git_email.clear() ;

    const char* home = std::getenv("HOME") ;
    if (home && *home)
        load_file(std::filesystem::path(home) / ".gitconfig") ;
    return true ;
}

void Configuration::LoadRepoConfig(const std::filesystem::path& git_dir)
{
    load_file(git_dir / "config") ;
}

const std::string &Configuration::get_git_name()
{
    return git_name ;
}

const std::string &Configuration::get_git_email()
{
    return git_email ;
}

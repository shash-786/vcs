#include "Config.h"

std::string Configuration::git_name ;
std::string Configuration::git_email ;

bool Configuration::LoadGlobalConfig()
{
    // TODO: parse user.name / user.email out of ~/.gitconfig. Only `commit` needs them,
    // so until then loading is a no-op that succeeds and doesn't block init/add/rm.
    return true ;
}

const std::string &Configuration::get_git_name()
{
    return git_name ;
}

const std::string &Configuration::get_git_email()
{
    return git_email ;
}
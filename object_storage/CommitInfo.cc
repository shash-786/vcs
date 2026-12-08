#include "CommitInfo.h"
#include "hash/Hex.h"
#include <cctype>

// the offset of a zone like "+0530" or "-0800" in seconds, nullopt if it is not one
// for indian timezone
// +0530 meaning 
// Hours: 05 -> 5 * 3600 = 18000 seconds
// Minutes: 30 -> 30 * 60 = 1800 seconds
// Total: +19800 seconds (+5h 30m ahead of UTC)
static std::optional<long> tz_seconds(const std::string& tz)
{
    if (tz.size() != 5 || (tz[0] != '+' && tz[0] != '-'))
        return std::nullopt ;
    for (size_t i = 1; i < tz.size(); i++) {
        if (!std::isdigit(static_cast<unsigned char>(tz[i])))
            return std::nullopt ;
    }
    long seconds = std::stol(tz.substr(1, 2)) * 3600 + std::stol(tz.substr(3, 2)) * 60 ;
    return tz[0] == '-' ? -seconds : seconds ;
}

std::string Signature::to_string() const
{
    return name + " <" + email + "> " + std::to_string(when) + " " + tz ;
}

std::optional<Signature> Signature::parse(const std::string& text)
{
    // the address is between the last < and the last >
    // shash-786 <ssalian60@yahoo.com> 1796750738 +0530
    size_t close = text.rfind('>') ;
    size_t open = close == std::string::npos ? std::string::npos : text.rfind('<', close) ;
    if (open == std::string::npos)
        return std::nullopt ;

    Signature sig ;
    sig.name = text.substr(0, open) ;
    if (!sig.name.empty() && sig.name.back() == ' ')
        sig.name.pop_back() ;
    sig.email = text.substr(open + 1, close - open - 1) ;

    // " <seconds> <zone>" follows
    // <ssalian60@yahoo.com> 1796750738 +0530
    //                      ^          ^
    //                      space      zone
    size_t space = text.find(' ', close) ;
    size_t zone = space == std::string::npos ? std::string::npos : text.find(' ', space + 1) ;
    if (zone == std::string::npos || zone == space + 1)
        return std::nullopt ;
    std::string seconds = text.substr(space + 1, zone - space - 1) ;
    if (seconds.size() > 15 || seconds.find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt ;
    sig.when = std::stoll(seconds) ;
    sig.tz = text.substr(zone + 1) ;
    if (!tz_seconds(sig.tz))
        return std::nullopt ;
    return sig ;
}

std::string CommitInfo::serialize() const
{
    std::string text = "tree " + tree + "\n" ;
    for (const std::string& parent : parents)
        text += "parent " + parent + "\n" ;
    text += "author " + author.to_string() + "\n" ;
    text += "committer " + committer.to_string() + "\n" ;
    return text + "\n" + message ;
}

std::optional<CommitInfo> CommitInfo::parse(std::span<const uint8_t> content)
{
    std::string text(content.begin(), content.end()) ;

    // the headers end at the first empty line, the message is the rest
    CommitInfo commit ;
    size_t blank = text.find("\n\n") ;
    std::string headers = text.substr(0, blank == std::string::npos ? text.size() : blank) ;
    if (blank != std::string::npos)
        commit.message = text.substr(blank + 2) ;

    bool has_tree = false, has_author = false, has_committer = false ;
    size_t pos = 0 ;
    while (pos < headers.size()) {
        size_t end = headers.find('\n', pos) ;
        if (end == std::string::npos)
            end = headers.size() ;
        std::string line = headers.substr(pos, end - pos) ;
        pos = end + 1 ;

        // a line that starts with a space goes on with the header before it (a signature, say)
        size_t space = line.find(' ') ;
        if (line.empty() || line[0] == ' ' || space == std::string::npos)
            continue ;
        std::string key = line.substr(0, space), value = line.substr(space + 1) ;

        if (key == "tree" && !has_tree) {
            if (!Hash::hex_to_raw(value))
                return std::nullopt ;
            commit.tree = value ;
            has_tree = true ;
        } else if (key == "parent") {
            if (!Hash::hex_to_raw(value))
                return std::nullopt ;
            commit.parents.push_back(value) ;
        } else if (key == "author" && !has_author) {
            auto sig = Signature::parse(value) ;
            if (!sig)
                return std::nullopt ;
            commit.author = *sig ;
            has_author = true ;
        } else if (key == "committer" && !has_committer) {
            auto sig = Signature::parse(value) ;
            if (!sig)
                return std::nullopt ;
            commit.committer = *sig ;
            has_committer = true ;
        }
    }

    if (!has_tree || !has_author || !has_committer)
        return std::nullopt ;
    return commit ;
}

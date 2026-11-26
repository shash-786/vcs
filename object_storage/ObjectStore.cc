#include "ObjectStore.h"
#include "hash/Hex.h"
#include "hash/SHA1Hash.h"
#include <algorithm>
#include <cctype>

std::optional<std::string> ObjectStore::normalize_id(std::string_view text)
{
    if (!Hash::hex_to_raw(text))
        return std::nullopt ;

    std::string id(text) ;
    std::transform(id.begin(), id.end(), id.begin(), [] (unsigned char c) { return std::tolower(c) ; }) ;
    return id ;
}

std::vector<uint8_t> ObjectStore::make_payload(Object::type type, std::span<const uint8_t> content)
{
    std::string header = Object::enum_to_str.at(type) + ' ' + std::to_string(content.size()) + '\0' ;

    std::vector<uint8_t> payload(header.begin(), header.end()) ;
    payload.insert(payload.end(), content.begin(), content.end()) ;
    return payload ;
}

std::filesystem::path ObjectStore::object_path(const std::string& id) const
{
    auto key = normalize_id(id) ;
    if (!key)
        return {} ;

    // the first two digits name the directory, so no single directory gets huge
    return repo.getGitPath() / "objects" / key->substr(0, 2) / key->substr(2) ;
}

bool ObjectStore::has_object(const std::string& id) const
{
    std::filesystem::path path = object_path(id) ;
    return !path.empty() && manager.isPresent(path) ;
}

Result<std::string, errorcode> ObjectStore::hash_object(Object::type type, std::span<const uint8_t> content)
{
    Hash::SHA1Hash hasher ;
    return hasher.compute_hash(make_payload(type, content)) ;
}

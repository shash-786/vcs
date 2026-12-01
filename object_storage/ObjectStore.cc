#include "ObjectStore.h"
#include "compression/ZlibCompression.h"
#include "hash/Hex.h"
#include "hash/SHA1Hash.h"
#include <algorithm>
#include <cctype>
#include <iostream>
#include <unistd.h>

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

Result<std::string, errorcode> ObjectStore::write_object(Object::type type, std::span<const uint8_t> content)
{
    std::vector<uint8_t> payload = make_payload(type, content) ;

    Hash::SHA1Hash hasher ;
    auto id = hasher.compute_hash(payload) ;
    if (id.err_present())
        return id.error() ;

    // same content, same id: if it is there already there is nothing to do
    if (has_object(id.value()))
        return id.value() ;

    Compression::ZlibUtils zlib ;
    auto packed = zlib.compress(payload) ;
    if (packed.err_present())
        return packed.error() ;

    std::filesystem::path path = object_path(id.value()) ;
    std::error_code ec ;
    std::filesystem::create_directories(path.parent_path(), ec) ;
    if (ec) {
        std::cerr << "error: unable to create " << path.parent_path().string() << ": " << ec.message() << std::endl ;
        return errorcode::WriteError ;
    }

    // write to a temp file first, then rename it into place
    std::filesystem::path objects = repo.getGitPath() / "objects" ;
    std::string tmp_name = "tmp_obj_" + std::to_string(getpid()) ;
    std::filesystem::path tmp = objects / tmp_name ;
    if (!manager.writeFile(objects, tmp_name, packed.value())) {
        manager.removeFile(tmp) ;
        std::cerr << "error: unable to write " << tmp.string() << std::endl ;
        return errorcode::WriteError ;
    }

    // objects never change: make the file read-only (not worth failing for)
    using std::filesystem::perms ;
    std::filesystem::permissions(tmp, perms::owner_read | perms::group_read | perms::others_read, ec) ;

    if (!manager.renameFile(tmp, path)) {
        manager.removeFile(tmp) ;
        return errorcode::WriteError ;
    }
    return id.value() ;
}

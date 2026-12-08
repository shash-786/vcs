#include "ObjectStore.h"
#include "compression/ZlibCompression.h"
#include "hash/Hex.h"
#include "hash/SHA1Hash.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <iostream>
#include <unistd.h>

static std::optional<Object::type> type_from_name(std::string_view name)
{
    for (const auto& [type, text] : Object::enum_to_str) {
        if (text == name)
            return type ;
    }
    return std::nullopt ;
}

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

Result<ObjectStore::RawObject, errorcode> ObjectStore::read_object(const std::string& id)
{
    auto key = normalize_id(id) ;
    if (!key)
        return errorcode::InvalidArgument ;

    std::filesystem::path path = object_path(*key) ;
    if (!manager.isPresent(path))
        return errorcode::NotFound ;

    auto corrupt = [&] () {
        std::cerr << "error: object " << *key << " is corrupt" << std::endl ;
        return errorcode::ReadError ;
    } ;

    Compression::ZlibUtils zlib ;
    auto inflated = zlib.decompress(path) ;
    if (inflated.err_present())
        return corrupt() ;
    std::vector<uint8_t> payload = inflated.value() ;

    // "<type> <size>\0<content>"
    auto nul = std::find(payload.begin(), payload.end(), 0) ;
    if (nul == payload.end())
        return corrupt() ;
    std::string header(payload.begin(), nul) ;

    size_t space = header.find(' ') ;
    if (space == std::string::npos)
        return corrupt() ;
    auto type = type_from_name(std::string_view(header).substr(0, space)) ;
    if (!type)
        return corrupt() ;

    size_t size = 0 ;
    const char* digits = header.data() + space + 1 ;
    const char* end = header.data() + header.size() ;
    auto parsed = std::from_chars(digits, end, size) ;
    if (parsed.ec != std::errc() || parsed.ptr != end)
        return corrupt() ;

    RawObject object ;
    object.type = *type ;
    object.content.assign(nul + 1, payload.end()) ;
    // a size that does not match is how a truncated file shows
    if (object.content.size() != size)
        return corrupt() ;
    return object ;
}

Result<CommitInfo, errorcode> ObjectStore::read_commit(const std::string& id)
{
    auto object = read_object(id) ;
    if (object.err_present())
        return object.error() ;
    RawObject raw = object.value() ;
    if (raw.type != Object::type::OBJECT_COMMIT)
        return errorcode::InvalidArgument ;

    auto commit = CommitInfo::parse(raw.content) ;
    if (!commit) {
        std::cerr << "error: commit " << id << " is corrupt" << std::endl ;
        return errorcode::ReadError ;
    }
    return *commit ;
}

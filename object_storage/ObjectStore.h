#pragma once
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "common/errors.h"
#include "common/result.h"
#include "core/object/GitObject.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"
#include "object_storage/CommitInfo.h"

// Loose objects: .git/objects/ce/013625... (the first two hex digits are the directory). The file is the zlib
// compressed "<type> <size>\0<content>", the same text the id is the SHA-1 of
class ObjectStore {
    public:
    // what read_object hands back: the type and the content, without the "<type> <size>\0" in front
    struct RawObject {
        Object::type type ;
        std::vector<uint8_t> content ;
    } ;

    ObjectStore(FS::FSManager& manager_, Repo::Repository& repo_) : manager(manager_), repo(repo_) {}

    // `text` as the lowercase 40 hex digits of an id, nullopt if it is not an id
    static std::optional<std::string> normalize_id(std::string_view text) ;

    // "<type> <size>\0<content>": the text an id is the SHA-1 of
    static std::vector<uint8_t> make_payload(Object::type type, std::span<const uint8_t> content) ;

    // where the object `id` is, or would be. Empty if `id` is not an id
    std::filesystem::path object_path(const std::string& id) const ;
    bool has_object(const std::string& id) const ;

    // the id (40 hex digits) the object gets. Nothing is written
    Result<std::string, errorcode> hash_object(Object::type type, std::span<const uint8_t> content) ;
    // hash_object, and the object is stored in .git/objects too (unless it is already there)
    Result<std::string, errorcode> write_object(Object::type type, std::span<const uint8_t> content) ;
    // Load the object `id`. InvalidArgument if it is not an id, NotFound if there is no such object,
    // ReadError if the file is there but is not a proper object
    Result<RawObject, errorcode> read_object(const std::string& id) ;
    // read_object for a commit. InvalidArgument if the object is something else, ReadError if it is a damaged commit
    Result<CommitInfo, errorcode> read_commit(const std::string& id) ;

    private:
    FS::FSManager& manager ;
    Repo::Repository& repo ;
} ;

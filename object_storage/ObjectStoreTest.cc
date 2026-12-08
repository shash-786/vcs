#include <gtest/gtest.h>
#include <filesystem>
#include <set>
#include <string>
#include <unistd.h>
#include "ObjectStore.h"
#include "compression/ZlibCompression.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"

// Loose objects as git itself wrote them (git 2.50, level 1 compression, so they start with 78 01):
// the blob "hello\n", the tree that holds it as a.txt and the commit of that tree.
static const std::vector<uint8_t> GIT_WRITTEN_BLOB = {
    0x78, 0x01, 0x4b, 0xca, 0xc9, 0x4f, 0x52, 0x30, 0x63, 0xc8,
    0x48, 0xcd, 0xc9, 0xc9, 0xe7, 0x02, 0x00, 0x1d, 0xc5, 0x04,
    0x14,
} ;
static const std::vector<uint8_t> GIT_WRITTEN_TREE = {
    0x78, 0x01, 0x2b, 0x29, 0x4a, 0x4d, 0x55, 0x30, 0x36, 0x66,
    0x30, 0x34, 0x30, 0x30, 0x33, 0x31, 0x51, 0x48, 0xd4, 0x2b,
    0xa9, 0x28, 0x61, 0x38, 0xc7, 0x68, 0xa6, 0xca, 0xcc, 0xbd,
    0xe2, 0xf6, 0x4a, 0xb6, 0xef, 0x61, 0xd3, 0xea, 0xe7, 0xcd,
    0x59, 0x3c, 0xc5, 0xcd, 0x0b, 0x00, 0xff, 0x85, 0x0e, 0x42,
} ;

// every test gets an empty repository to work in
class ObjectStoreTest : public ::testing::Test {
    protected:
    FS::FSManager manager ;
    Repo::Repository& repo = Repo::Repository::getInstance() ;
    ObjectStore store{manager, repo} ;
    std::filesystem::path root ;

    void SetUp() override {
        root = std::filesystem::temp_directory_path() / "OBJECT_STORE_TEST" ;
        std::filesystem::remove_all(root) ;
        std::filesystem::create_directories(root / ".git" / "objects") ;
        repo.setRoot(root) ;
    }

    void TearDown() override {
        std::filesystem::remove_all(root) ;
    }

    static std::vector<uint8_t> bytes(const std::string& s) {
        return std::vector<uint8_t>(s.begin(), s.end()) ;
    }

    // put `file` where the object `id` would be, whatever it is
    void plant(const std::string& id, const std::vector<uint8_t>& file) {
        std::filesystem::path path = store.object_path(id) ;
        std::filesystem::create_directories(path.parent_path()) ;
        ASSERT_TRUE(manager.writeFile(path.parent_path(), path.filename().string(), file)) ;
    }

    // plant() with `payload` compressed: it is a proper zlib file, but maybe not a proper object
    void plant_payload(const std::string& id, const std::string& payload) {
        Compression::ZlibUtils zlib ;
        std::vector<uint8_t> raw = bytes(payload) ;
        plant(id, zlib.compress(std::span<const uint8_t>(raw)).value()) ;
    }

    // what is inside the object file, once unpacked
    std::string unpack(const std::string& id) {
        Compression::ZlibUtils zlib ;
        auto result = zlib.decompress(store.object_path(id)) ;
        EXPECT_TRUE(result.success()) ;
        if (result.err_present())
            return "" ;
        std::vector<uint8_t> raw = result.value() ;
        return std::string(raw.begin(), raw.end()) ;
    }
} ;

TEST_F(ObjectStoreTest, PayloadIsTypeSizeNulContent) {
    std::vector<uint8_t> payload = ObjectStore::make_payload(Object::type::OBJECT_BLOB, bytes("hello\n")) ;
    EXPECT_EQ(payload, bytes(std::string("blob 6\0hello\n", 13))) ;

    payload = ObjectStore::make_payload(Object::type::OBJECT_COMMIT, bytes("abc")) ;
    EXPECT_EQ(payload, bytes(std::string("commit 3\0abc", 12))) ;
}

TEST_F(ObjectStoreTest, PayloadOfNothingIsJustTheHeader) {
    std::vector<uint8_t> payload = ObjectStore::make_payload(Object::type::OBJECT_TREE, {}) ;
    EXPECT_EQ(payload, bytes(std::string("tree 0\0", 7))) ;
}

// the expected ids come from `git hash-object`
TEST_F(ObjectStoreTest, BlobIdsMatchGit) {
    auto id = [&] (const std::string& content) {
        return store.hash_object(Object::type::OBJECT_BLOB, bytes(content)).value() ;
    } ;

    EXPECT_EQ(id("hello\n"), "ce013625030ba8dba906f756967f9e9ca394464a") ;
    EXPECT_EQ(id(""), "e69de29bb2d1d6434b8b29ae775ad8c2e48c5391") ;
    EXPECT_EQ(id("hello world"), "95d09f2b10159347eece71399a7e2e907ea3df4f") ;
    // a NUL inside the content is nothing special, only the one after the size counts
    EXPECT_EQ(id(std::string("a\0b", 3)), "20b5be91886d0b6f26dc98a225c0dac05fe2c86e") ;
    EXPECT_EQ(id("h\xc3\xa9llo w\xc3\xb6rld \xe2\x9c\x93\n"), "2b03fb79bec73ce6b02bf976ef7c9f9ff36ec1ff") ;
}

TEST_F(ObjectStoreTest, EveryByteValueIsHashedAsIs) {
    std::vector<uint8_t> all ;
    for (int b = 0; b < 256; b++)
        all.push_back(static_cast<uint8_t>(b)) ;
    EXPECT_EQ(store.hash_object(Object::type::OBJECT_BLOB, all).value(), "c86626638e0bc8cf47ca49bb1525b40e9737ee64") ;
}

TEST_F(ObjectStoreTest, TheTypeIsPartOfTheId) {
    // the empty tree is a well known id
    EXPECT_EQ(store.hash_object(Object::type::OBJECT_TREE, {}).value(), "4b825dc642cb6eb9a060e54bf8d69288fbee4904") ;

    EXPECT_EQ(store.hash_object(Object::type::OBJECT_COMMIT, bytes("hello\n")).value(), "656d88de433ec9f9c5d4ed9b2c643844127a0fb4") ;
    EXPECT_EQ(store.hash_object(Object::type::OBJECT_TREE, bytes("hello\n")).value(), "149e5b19a5281f340f976d2ba38d4f02d8a6e967") ;
}

TEST_F(ObjectStoreTest, HashingWritesNothing) {
    ASSERT_TRUE(store.hash_object(Object::type::OBJECT_BLOB, bytes("hello\n")).success()) ;
    EXPECT_TRUE(std::filesystem::is_empty(root / ".git" / "objects")) ;
}

TEST_F(ObjectStoreTest, ObjectPathUsesTheFirstTwoDigitsAsDirectory) {
    EXPECT_EQ(store.object_path("ce013625030ba8dba906f756967f9e9ca394464a"),
              root / ".git" / "objects" / "ce" / "013625030ba8dba906f756967f9e9ca394464a") ;
}

TEST_F(ObjectStoreTest, IdsAreCaseInsensitive) {
    EXPECT_EQ(store.object_path("CE013625030BA8DBA906F756967F9E9CA394464A"),
              store.object_path("ce013625030ba8dba906f756967f9e9ca394464a")) ;
    EXPECT_EQ(ObjectStore::normalize_id("CE013625030BA8DBA906F756967F9E9CA394464A").value(),
              "ce013625030ba8dba906f756967f9e9ca394464a") ;
}

TEST_F(ObjectStoreTest, NotAnId) {
    EXPECT_FALSE(ObjectStore::normalize_id("").has_value()) ;
    EXPECT_FALSE(ObjectStore::normalize_id("ce01362").has_value()) ;                                     // too short
    EXPECT_FALSE(ObjectStore::normalize_id("ce013625030ba8dba906f756967f9e9ca394464a0").has_value()) ;   // too long
    EXPECT_FALSE(ObjectStore::normalize_id("ge013625030ba8dba906f756967f9e9ca394464a").has_value()) ;    // not hex

    EXPECT_TRUE(store.object_path("zz").empty()) ;
    EXPECT_FALSE(store.has_object("zz")) ;
    EXPECT_FALSE(store.has_object("../../etc/passwd")) ;
}

TEST_F(ObjectStoreTest, NothingIsThereInAFreshRepository) {
    EXPECT_FALSE(store.has_object("ce013625030ba8dba906f756967f9e9ca394464a")) ;
}

TEST_F(ObjectStoreTest, WriteBlob) {
    auto result = store.write_object(Object::type::OBJECT_BLOB, bytes("hello\n")) ;
    ASSERT_TRUE(result.success()) ;
    std::string id = result.value() ;

    EXPECT_EQ(id, "ce013625030ba8dba906f756967f9e9ca394464a") ;
    EXPECT_TRUE(store.has_object(id)) ;
    EXPECT_TRUE(std::filesystem::is_regular_file(root / ".git" / "objects" / "ce" / "013625030ba8dba906f756967f9e9ca394464a")) ;
    // the file holds the zlib compressed payload, not the bare content
    EXPECT_EQ(unpack(id), std::string("blob 6\0hello\n", 13)) ;
}

TEST_F(ObjectStoreTest, WriteEmptyBlob) {
    auto result = store.write_object(Object::type::OBJECT_BLOB, {}) ;
    ASSERT_TRUE(result.success()) ;
    EXPECT_EQ(result.value(), "e69de29bb2d1d6434b8b29ae775ad8c2e48c5391") ;
    EXPECT_EQ(unpack(result.value()), std::string("blob 0\0", 7)) ;
}

TEST_F(ObjectStoreTest, WriteTreeAndCommitObjects) {
    auto tree = store.write_object(Object::type::OBJECT_TREE, {}) ;
    ASSERT_TRUE(tree.success()) ;
    EXPECT_EQ(tree.value(), "4b825dc642cb6eb9a060e54bf8d69288fbee4904") ;
    EXPECT_EQ(unpack(tree.value()), std::string("tree 0\0", 7)) ;

    auto commit = store.write_object(Object::type::OBJECT_COMMIT, bytes("hello\n")) ;
    ASSERT_TRUE(commit.success()) ;
    EXPECT_EQ(unpack(commit.value()), std::string("commit 6\0hello\n", 15)) ;
}

TEST_F(ObjectStoreTest, ObjectFilesAreReadOnly) {
    std::string id = store.write_object(Object::type::OBJECT_BLOB, bytes("hello\n")).value() ;
    auto perms = std::filesystem::status(store.object_path(id)).permissions() ;
    using std::filesystem::perms ;
    EXPECT_EQ(perms & (perms::owner_write | perms::group_write | perms::others_write), perms::none) ;
    EXPECT_NE(perms & perms::owner_read, perms::none) ;
}

TEST_F(ObjectStoreTest, WritingTheSameObjectAgainLeavesItAlone) {
    std::string id = store.write_object(Object::type::OBJECT_BLOB, bytes("hello\n")).value() ;
    std::filesystem::path path = store.object_path(id) ;

    // pretend the file is old: a second write must not touch it
    auto then = std::filesystem::file_time_type::clock::now() - std::chrono::hours(48) ;
    std::filesystem::last_write_time(path, then) ;

    auto again = store.write_object(Object::type::OBJECT_BLOB, bytes("hello\n")) ;
    ASSERT_TRUE(again.success()) ;
    EXPECT_EQ(again.value(), id) ;
    EXPECT_EQ(std::filesystem::last_write_time(path), then) ;
}

TEST_F(ObjectStoreTest, NoTemporaryFilesAreLeftBehind) {
    store.write_object(Object::type::OBJECT_BLOB, bytes("hello\n")) ;
    store.write_object(Object::type::OBJECT_BLOB, bytes("world\n")) ;

    // two objects, two fan-out directories (ce for hello, cc for world) and nothing else
    std::set<std::string> names ;
    for (const auto& entry : std::filesystem::directory_iterator(root / ".git" / "objects"))
        names.insert(entry.path().filename().string()) ;
    EXPECT_EQ(names, (std::set<std::string>{"cc", "ce"})) ;
}

TEST_F(ObjectStoreTest, DifferentContentGetsDifferentFiles) {
    std::string a = store.write_object(Object::type::OBJECT_BLOB, bytes("one")).value() ;
    std::string b = store.write_object(Object::type::OBJECT_BLOB, bytes("two")).value() ;
    EXPECT_NE(a, b) ;
    EXPECT_EQ(unpack(a), std::string("blob 3\0one", 10)) ;
    EXPECT_EQ(unpack(b), std::string("blob 3\0two", 10)) ;
}

TEST_F(ObjectStoreTest, WriteBigObject) {
    std::string big ;
    for (int i = 0; i < 400000; i++)
        big += "line " + std::to_string(i) + "\n" ;        // a few MB, more than one zlib chunk
    auto result = store.write_object(Object::type::OBJECT_BLOB, bytes(big)) ;
    ASSERT_TRUE(result.success()) ;
    EXPECT_EQ(result.value(), store.hash_object(Object::type::OBJECT_BLOB, bytes(big)).value()) ;
    EXPECT_TRUE(unpack(result.value()) == "blob " + std::to_string(big.size()) + std::string(1, '\0') + big) ;
}

TEST_F(ObjectStoreTest, WriteFailsWhenObjectsCannotBeWritten) {
    if (geteuid() == 0)
        return ;        // root can write anywhere
    std::filesystem::permissions(root / ".git" / "objects", std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec) ;
    auto result = store.write_object(Object::type::OBJECT_BLOB, bytes("hello\n")) ;
    std::filesystem::permissions(root / ".git" / "objects", std::filesystem::perms::owner_all) ;
    ASSERT_TRUE(result.err_present()) ;
    EXPECT_EQ(result.error(), errorcode::WriteError) ;
    EXPECT_FALSE(store.has_object("ce013625030ba8dba906f756967f9e9ca394464a")) ;
}

TEST_F(ObjectStoreTest, ReadBackWhatWasWritten) {
    for (auto type : {Object::type::OBJECT_BLOB, Object::type::OBJECT_TREE, Object::type::OBJECT_COMMIT}) {
        std::vector<uint8_t> content = bytes("some content\nover two lines\n") ;
        std::string id = store.write_object(type, content).value() ;

        auto result = store.read_object(id) ;
        ASSERT_TRUE(result.success()) ;
        ObjectStore::RawObject object = result.value() ;
        EXPECT_EQ(object.type, type) ;
        EXPECT_EQ(object.content, content) ;
    }
}

TEST_F(ObjectStoreTest, ReadEmptyObject) {
    std::string id = store.write_object(Object::type::OBJECT_BLOB, {}).value() ;
    auto result = store.read_object(id) ;
    ASSERT_TRUE(result.success()) ;
    EXPECT_TRUE(result.value().content.empty()) ;
}

TEST_F(ObjectStoreTest, ContentMayHaveNulBytes) {
    std::vector<uint8_t> content = bytes(std::string("a\0b\0\0c", 6)) ;
    std::string id = store.write_object(Object::type::OBJECT_BLOB, content).value() ;
    auto result = store.read_object(id) ;
    ASSERT_TRUE(result.success()) ;
    EXPECT_EQ(result.value().content, content) ;
}

TEST_F(ObjectStoreTest, ReadBigObject) {
    std::string big ;
    for (int i = 0; i < 400000; i++)
        big += "line " + std::to_string(i) + "\n" ;
    std::string id = store.write_object(Object::type::OBJECT_BLOB, bytes(big)).value() ;
    auto result = store.read_object(id) ;
    ASSERT_TRUE(result.success()) ;
    EXPECT_TRUE(result.value().content == bytes(big)) ;
}

TEST_F(ObjectStoreTest, ReadObjectsWrittenByGit) {
    plant("ce013625030ba8dba906f756967f9e9ca394464a", GIT_WRITTEN_BLOB) ;
    plant("2e81171448eb9f2ee3821e3d447aa6b2fe3ddba1", GIT_WRITTEN_TREE) ;

    auto blob = store.read_object("ce013625030ba8dba906f756967f9e9ca394464a") ;
    ASSERT_TRUE(blob.success()) ;
    EXPECT_EQ(blob.value().type, Object::type::OBJECT_BLOB) ;
    EXPECT_EQ(blob.value().content, bytes("hello\n")) ;

    // "<mode> <name>\0<20 raw bytes of the id>": 13 bytes of text, then the id of the blob
    auto tree_result = store.read_object("2e81171448eb9f2ee3821e3d447aa6b2fe3ddba1") ;
    ASSERT_TRUE(tree_result.success()) ;
    ObjectStore::RawObject tree = tree_result.value() ;
    EXPECT_EQ(tree.type, Object::type::OBJECT_TREE) ;
    ASSERT_EQ(tree.content.size(), 33u) ;
    EXPECT_EQ(std::string(tree.content.begin(), tree.content.begin() + 13), std::string("100644 a.txt\0", 13)) ;
    EXPECT_EQ(tree.content[13], 0xce) ;     // the blob id ce0136...
}

TEST_F(ObjectStoreTest, WhatWeWriteIsWhatGitWrites) {
    // the compressed bytes differ (git uses level 1) but what is inside is the same
    store.write_object(Object::type::OBJECT_BLOB, bytes("hello\n")) ;
    EXPECT_EQ(unpack("ce013625030ba8dba906f756967f9e9ca394464a"), std::string("blob 6\0hello\n", 13)) ;

    Compression::ZlibUtils zlib ;
    std::filesystem::path theirs = root / "theirs" ;
    ASSERT_TRUE(manager.writeFile(root, "theirs", GIT_WRITTEN_BLOB)) ;
    auto inflated = zlib.decompress(theirs) ;
    ASSERT_TRUE(inflated.success()) ;
    std::vector<uint8_t> raw = inflated.value() ;
    EXPECT_EQ(std::string(raw.begin(), raw.end()), unpack("ce013625030ba8dba906f756967f9e9ca394464a")) ;
}

TEST_F(ObjectStoreTest, ReadIdInAnyCase) {
    store.write_object(Object::type::OBJECT_BLOB, bytes("hello\n")) ;
    EXPECT_TRUE(store.read_object("CE013625030BA8DBA906F756967F9E9CA394464A").success()) ;
}

TEST_F(ObjectStoreTest, ReadMissingObject) {
    auto result = store.read_object("ce013625030ba8dba906f756967f9e9ca394464a") ;
    ASSERT_TRUE(result.err_present()) ;
    EXPECT_EQ(result.error(), errorcode::NotFound) ;
}

TEST_F(ObjectStoreTest, ReadNotAnId) {
    for (const std::string& id : {"", "ce01362", "main", "../../../etc/passwd", "ge013625030ba8dba906f756967f9e9ca394464a"}) {
        auto result = store.read_object(id) ;
        ASSERT_TRUE(result.err_present()) ;
        EXPECT_EQ(result.error(), errorcode::InvalidArgument) ;
    }
}

TEST_F(ObjectStoreTest, ReadFileThatIsNotZlib) {
    std::string id = "ce013625030ba8dba906f756967f9e9ca394464a" ;
    plant(id, bytes("this is not a zlib stream at all")) ;
    auto result = store.read_object(id) ;
    ASSERT_TRUE(result.err_present()) ;
    EXPECT_EQ(result.error(), errorcode::ReadError) ;
}

TEST_F(ObjectStoreTest, ReadTruncatedFile) {
    std::string id = "ac1bbd6b29d52a2408a307f942c3a4175c5482e6" ;
    // the commit git wrote, without its last 40 bytes
    plant(id, std::vector<uint8_t>(GIT_WRITTEN_TREE.begin(), GIT_WRITTEN_TREE.end() - 40)) ;
    auto result = store.read_object(id) ;
    ASSERT_TRUE(result.err_present()) ;
    EXPECT_EQ(result.error(), errorcode::ReadError) ;
}

TEST_F(ObjectStoreTest, ReadObjectWithABrokenHeader) {
    std::string id = "ce013625030ba8dba906f756967f9e9ca394464a" ;
    std::vector<std::string> payloads = {
        std::string(),                                  // nothing at all
        std::string("blob 3abc"),                       // no NUL
        std::string("blob3\0abc", 9),                   // no space
        std::string("\0abc", 4),                        // no header
        std::string("blorb 3\0abc", 11),                // type that does not exist
        std::string("blob x\0abc", 10),                 // size is not a number
        std::string("blob -3\0abc", 11),
        std::string("blob +3\0abc", 11),
        std::string("blob \0abc", 9),                   // size is missing
        std::string("blob 3 \0abc", 11),
        std::string("blob 99999999999999999999999999\0abc", 33),   // size does not fit
        std::string("blob 4\0abc", 10),                 // size too big for the content
        std::string("blob 2\0abc", 10),                 // size too small
    } ;
    for (const std::string& payload : payloads) {
        plant_payload(id, payload) ;
        auto result = store.read_object(id) ;
        ASSERT_TRUE(result.err_present()) << "payload: " << payload ;
        EXPECT_EQ(result.error(), errorcode::ReadError) ;
    }
}

TEST_F(ObjectStoreTest, ReadACommit) {
    std::string text = "tree 4b825dc642cb6eb9a060e54bf8d69288fbee4904\n"
                       "author Ada Lovelace <ada@example.com> 1700000000 +0530\n"
                       "committer Ada Lovelace <ada@example.com> 1700000000 +0530\n\nfirst commit\n";
    std::string id = store.write_object(Object::type::OBJECT_COMMIT, bytes(text)).value();

    auto result = store.read_commit(id);
    ASSERT_TRUE(result.success());
    CommitInfo commit = result.value();
    EXPECT_EQ(commit.tree, "4b825dc642cb6eb9a060e54bf8d69288fbee4904");
    EXPECT_TRUE(commit.parents.empty());
    EXPECT_EQ(commit.author.name, "Ada Lovelace");
    EXPECT_EQ(commit.message, "first commit\n");
}

TEST_F(ObjectStoreTest, ReadCommitErrors) {
    std::string blob = store.write_object(Object::type::OBJECT_BLOB, bytes("hello\n")).value();
    EXPECT_EQ(store.read_commit(blob).error(), errorcode::InvalidArgument);          // not a commit
    EXPECT_EQ(store.read_commit("ce013625030ba8dba906f756967f9e9ca394464b").error(), errorcode::NotFound);

    std::string damaged = store.write_object(Object::type::OBJECT_COMMIT, bytes("no tree line here\n")).value();
    EXPECT_EQ(store.read_commit(damaged).error(), errorcode::ReadError);
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv) ;
    return RUN_ALL_TESTS() ;
}

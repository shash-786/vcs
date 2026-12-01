#include <gtest/gtest.h>
#include <filesystem>
#include <set>
#include <string>
#include <unistd.h>
#include "ObjectStore.h"
#include "compression/ZlibCompression.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"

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

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv) ;
    return RUN_ALL_TESTS() ;
}

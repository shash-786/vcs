#include <gtest/gtest.h>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include "CacheDir.h"
#include "hash/Hex.h"
#include "hash/SHA1Hash.h"

// What git itself wrote to .git/index after `git add a.txt` for a file holding "hello\n":
// 12 bytes header, one 72 byte entry, 20 bytes checksum
static const std::vector<uint8_t> GIT_WRITTEN_INDEX = {
    0x44, 0x49, 0x52, 0x43, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01,       // "DIRC", version 2, 1 entry
    0x6a, 0xd7, 0x33, 0x22, 0x0e, 0xf5, 0x0e, 0xe8,                               // ctime
    0x6a, 0xd7, 0x33, 0x22, 0x0e, 0xf5, 0x0e, 0xe8,                               // mtime
    0x01, 0x00, 0x00, 0x10, 0x02, 0xc2, 0xaf, 0xeb,                               // dev, ino
    0x00, 0x00, 0x81, 0xa4, 0x00, 0x00, 0x01, 0xf7, 0x00, 0x00, 0x00, 0x00,       // mode 100644, uid, gid
    0x00, 0x00, 0x00, 0x06,                                                       // size
    0xce, 0x01, 0x36, 0x25, 0x03, 0x0b, 0xa8, 0xdb, 0xa9, 0x06,                   // sha1 of the blob
    0xf7, 0x56, 0x96, 0x7f, 0x9e, 0x9c, 0xa3, 0x94, 0x46, 0x4a,
    0x00, 0x05,                                                                   // flags: the name is 5 long
    'a', '.', 't', 'x', 't', 0x00, 0x00, 0x00, 0x00, 0x00,                        // name and padding
    0xe2, 0xb3, 0x47, 0x9c, 0x21, 0xbf, 0x63, 0xe1, 0x36, 0x3c,                   // sha1 of everything above
    0xd4, 0xa7, 0x90, 0x99, 0x31, 0x7e, 0xbb, 0x75, 0x60, 0x62,
};

class CacheDirTest : public ::testing::Test {
protected:
    FS::FSManager manager;
    Repo::Repository& repo = Repo::Repository::getInstance();
    CacheDir cache{manager, repo};
    std::filesystem::path root;

    void SetUp() override {
        root = std::filesystem::temp_directory_path() / "CACHE_TEST";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / ".git");
        repo.setRoot(root);
    }

    void TearDown() override {
        std::filesystem::remove_all(root);
    }

    // what lstat() would say about a file
    static struct stat fake_stat(mode_t mode, off_t size = 0) {
        struct stat st;
        std::memset(&st, 0, sizeof(st));
        st.st_mode = mode;
        st.st_size = size;
        st.st_uid = 503;
        return st;
    }

    static std::array<uint8_t, 20> sha(uint8_t fill) {
        std::array<uint8_t, 20> id;
        id.fill(fill);
        return id;
    }

    std::vector<uint8_t> index_bytes() {
        auto res = manager.readFile(repo.getIndexPath());
        EXPECT_TRUE(res.success());
        return res.value();
    }

    void write_index_bytes(const std::vector<uint8_t>& bytes) {
        ASSERT_TRUE(manager.writeFile(repo.getGitPath(), "index", bytes));
    }

    // the checksum at the end has to follow whatever was changed before it
    static void fix_checksum(std::vector<uint8_t>& bytes) {
        bytes.resize(bytes.size() - 20);
        Hash::SHA1Hash hasher;
        auto raw = Hash::hex_to_raw(hasher.compute_hash(bytes).value());
        bytes.insert(bytes.end(), raw->begin(), raw->end());
    }

    std::vector<std::string> names() {
        std::vector<std::string> result;
        for (const auto& ce : cache.entries())
            result.push_back(ce->name);
        return result;
    }

    // run something that is going to complain on stderr without cluttering the test output
    template <class F> auto quietly(F f) {
        std::ostringstream sink;
        auto* old = std::cerr.rdbuf(sink.rdbuf());
        auto result = f();
        std::cerr.rdbuf(old);
        return result;
    }
};

TEST_F(CacheDirTest, EntriesAreSortedByNameInPlainBytes) {
    for (const char* name : {"b", "a.txt", "a/b", "a-b"})
        ASSERT_TRUE(cache.add_entry(name, fake_stat(S_IFREG | 0644), sha(1)));
    EXPECT_TRUE((names() == std::vector<std::string>{"a-b", "a.txt", "a/b", "b"}));
}

TEST_F(CacheDirTest, AddingTheSameNameReplacesTheEntry) {
    ASSERT_TRUE(cache.add_entry("a", fake_stat(S_IFREG | 0644, 1), sha(1)));
    ASSERT_TRUE(cache.add_entry("a", fake_stat(S_IFREG | 0644, 2), sha(2)));
    ASSERT_EQ(cache.entries().size(), 1u);
    EXPECT_EQ(cache.entries()[0]->sha1[0], 2);
    EXPECT_EQ(ntohl(cache.entries()[0]->ce_size), 2u);
}

TEST_F(CacheDirTest, ModesAreNormalisedTheWayGitDoesIt) {
    ASSERT_TRUE(cache.add_entry("plain", fake_stat(S_IFREG | 0664), sha(1)));
    ASSERT_TRUE(cache.add_entry("exec", fake_stat(S_IFREG | 0775), sha(1)));
    ASSERT_TRUE(cache.add_entry("link", fake_stat(S_IFLNK | 0777), sha(1)));
    EXPECT_EQ(cache_entry_mode(cache.find("plain")), 0100644u);
    EXPECT_EQ(cache_entry_mode(cache.find("exec")), 0100755u);
    EXPECT_EQ(cache_entry_mode(cache.find("link")), 0120000u);
}

TEST_F(CacheDirTest, FindReturnsTheEntryOrNothing) {
    ASSERT_TRUE(cache.add_entry("a/b.txt", fake_stat(S_IFREG | 0644), sha(7)));
    ASSERT_TRUE(cache.find("a/b.txt") != nullptr);
    EXPECT_EQ(cache.find("a/b.txt")->sha1[0], 7);
    EXPECT_TRUE(cache.find("a/b") == nullptr);
    EXPECT_TRUE(cache.find("a") == nullptr);
    EXPECT_TRUE(cache.find("zzz") == nullptr);
}

TEST_F(CacheDirTest, RemoveEntry) {
    ASSERT_TRUE(cache.add_entry("a", fake_stat(S_IFREG | 0644), sha(1)));
    ASSERT_TRUE(cache.add_entry("b", fake_stat(S_IFREG | 0644), sha(1)));
    EXPECT_TRUE(cache.remove_entry("a"));
    EXPECT_FALSE(cache.remove_entry("a"));
    EXPECT_TRUE((names() == std::vector<std::string>{"b"}));
}

TEST_F(CacheDirTest, AFileAndADirectoryOfTheSameNameCannotBothBeThere) {
    ASSERT_TRUE(cache.add_entry("a", fake_stat(S_IFREG | 0644), sha(1)));
    ASSERT_TRUE(cache.add_entry("a/b", fake_stat(S_IFREG | 0644), sha(1)));         // `a` becomes a directory
    EXPECT_TRUE((names() == std::vector<std::string>{"a/b"}));

    ASSERT_TRUE(cache.add_entry("a/c/d", fake_stat(S_IFREG | 0644), sha(1)));
    ASSERT_TRUE(cache.add_entry("x", fake_stat(S_IFREG | 0644), sha(1)));
    ASSERT_TRUE(cache.add_entry("a", fake_stat(S_IFREG | 0644), sha(1)));           // a directory becomes a file
    EXPECT_TRUE((names() == std::vector<std::string>{"a", "x"}));

    // a neighbour with a similar name is not in the way
    ASSERT_TRUE(cache.add_entry("a.txt", fake_stat(S_IFREG | 0644), sha(1)));
    ASSERT_TRUE(cache.add_entry("a-b/c", fake_stat(S_IFREG | 0644), sha(1)));
    EXPECT_TRUE((names() == std::vector<std::string>{"a", "a-b/c", "a.txt", "x"}));
}

TEST_F(CacheDirTest, BadNamesAreRefused) {
    EXPECT_FALSE(quietly([&] { return cache.add_entry("", fake_stat(S_IFREG | 0644), sha(1)); }));
    EXPECT_FALSE(quietly([&] { return cache.add_entry("/abs", fake_stat(S_IFREG | 0644), sha(1)); }));
    EXPECT_FALSE(quietly([&] { return cache.add_entry("dir/", fake_stat(S_IFREG | 0644), sha(1)); }));
    EXPECT_EQ(cache.entries().size(), 0u);
}

TEST_F(CacheDirTest, WriteThenReadGivesTheSameEntries) {
    ASSERT_TRUE(cache.add_entry("src/main.cc", fake_stat(S_IFREG | 0644, 120), sha(0x11)));
    ASSERT_TRUE(cache.add_entry("run.sh", fake_stat(S_IFREG | 0755, 7), sha(0x22)));
    ASSERT_TRUE(cache.add_entry("link", fake_stat(S_IFLNK | 0777, 5), sha(0x33)));
    ASSERT_TRUE(cache.write_index());
    EXPECT_FALSE(std::filesystem::exists(root / ".git" / "index.lock"));

    CacheDir again(manager, repo);
    ASSERT_TRUE(again.read_index());
    ASSERT_EQ(again.entries().size(), 3u);
    for (size_t i = 0; i < 3; i++) {
        const cache_entry* a = cache.entries()[i].get();
        const cache_entry* b = again.entries()[i].get();
        EXPECT_EQ(std::string(a->name), std::string(b->name));
        EXPECT_EQ(cache_entry_bytes(a), cache_entry_bytes(b));
        EXPECT_EQ(std::memcmp(a, b, cache_entry_bytes(a)), 0);
    }
    EXPECT_EQ(cache_entry_mode(again.find("run.sh")), 0100755u);
    EXPECT_EQ(again.find("link")->sha1[0], 0x33);
}

TEST_F(CacheDirTest, NoIndexFileIsAnEmptyIndex) {
    ASSERT_TRUE(cache.add_entry("a", fake_stat(S_IFREG | 0644), sha(1)));
    ASSERT_TRUE(cache.read_index());                 // there is no file: reading forgets what was in memory
    EXPECT_EQ(cache.entries().size(), 0u);
    EXPECT_FALSE(std::filesystem::exists(repo.getIndexPath()));        // and does not create one
}

TEST_F(CacheDirTest, AnEmptyIndexIsHeaderAndChecksum) {
    ASSERT_TRUE(cache.write_index());
    auto bytes = index_bytes();
    EXPECT_EQ(bytes.size(), 32u);
    CacheDir again(manager, repo);
    EXPECT_TRUE(again.read_index());
    EXPECT_EQ(again.entries().size(), 0u);
}

TEST_F(CacheDirTest, EntrySizesArePaddedToAMultipleOfEight) {
    // 12 header + entry + 20 checksum; the entry is (62 + name length + 1..8 NULs) rounded to 8
    for (size_t len = 1; len <= 24; len++) {
        CacheDir one(manager, repo);
        ASSERT_TRUE(one.add_entry(std::string(len, 'x'), fake_stat(S_IFREG | 0644), sha(1)));
        ASSERT_TRUE(one.write_index());
        size_t entry = (62 + len + 8) & ~size_t(7);
        EXPECT_EQ(index_bytes().size(), 12 + entry + 20) << "name length " << len;
        EXPECT_EQ(entry % 8, 0u);
    }
}

TEST_F(CacheDirTest, LongNamesSurviveTheTwelveBitLengthField) {
    // the length in the flags stops at 0xfff: longer names have to be measured
    for (size_t len : {4094u, 4095u, 4096u, 6000u}) {
        CacheDir one(manager, repo);
        std::string name(len, 'n');
        ASSERT_TRUE(one.add_entry(name, fake_stat(S_IFREG | 0644), sha(1)));
        ASSERT_TRUE(one.write_index());
        CacheDir again(manager, repo);
        ASSERT_TRUE(again.read_index()) << "name length " << len;
        ASSERT_EQ(again.entries().size(), 1u);
        EXPECT_EQ(std::string(again.entries()[0]->name), name);
    }
}

TEST_F(CacheDirTest, ReadsAnIndexThatGitWrote) {
    write_index_bytes(GIT_WRITTEN_INDEX);
    ASSERT_TRUE(cache.read_index());
    ASSERT_EQ(cache.entries().size(), 1u);
    const cache_entry* ce = cache.find("a.txt");
    ASSERT_TRUE(ce != nullptr);
    EXPECT_EQ(cache_entry_mode(ce), 0100644u);
    EXPECT_EQ(ntohl(ce->ce_size), 6u);
    EXPECT_EQ(Hash::raw_to_hex(std::span<const uint8_t>(ce->sha1, 20)), "ce013625030ba8dba906f756967f9e9ca394464a");
}

TEST_F(CacheDirTest, WritesTheVeryBytesGitWrote) {
    write_index_bytes(GIT_WRITTEN_INDEX);
    ASSERT_TRUE(cache.read_index());
    ASSERT_TRUE(cache.write_index());
    EXPECT_TRUE(index_bytes() == GIT_WRITTEN_INDEX);       // header, entry, padding and checksum alike
}

TEST_F(CacheDirTest, ExtensionsAfterTheEntriesAreIgnored) {
    // git appends things like a "TREE" cache after the entries once a commit was made
    write_index_bytes(GIT_WRITTEN_INDEX);
    auto bytes = GIT_WRITTEN_INDEX;
    bytes.resize(bytes.size() - 20);
    const std::string extension = std::string("TREE") + std::string("\0\0\0\x05", 4) + "abcde";
    bytes.insert(bytes.end(), extension.begin(), extension.end());
    bytes.resize(bytes.size() + 20);
    fix_checksum(bytes);
    write_index_bytes(bytes);

    ASSERT_TRUE(cache.read_index());
    ASSERT_EQ(cache.entries().size(), 1u);
    EXPECT_EQ(std::string(cache.entries()[0]->name), "a.txt");
    // and writing drops them: git rebuilds that cache by itself
    ASSERT_TRUE(cache.write_index());
    EXPECT_TRUE(index_bytes() == GIT_WRITTEN_INDEX);
}

TEST_F(CacheDirTest, ACorruptChecksumIsRefused) {
    auto bytes = GIT_WRITTEN_INDEX;
    bytes.back() ^= 0xff;
    write_index_bytes(bytes);
    EXPECT_FALSE(quietly([&] { return cache.read_index(); }));
}

TEST_F(CacheDirTest, DamagedFilesAreRefused) {
    auto truncated = GIT_WRITTEN_INDEX;
    truncated.resize(truncated.size() - 1);
    write_index_bytes(truncated);
    EXPECT_FALSE(quietly([&] { return cache.read_index(); }));

    auto short_file = GIT_WRITTEN_INDEX;
    short_file.resize(20);
    write_index_bytes(short_file);
    EXPECT_FALSE(quietly([&] { return cache.read_index(); }));

    auto bad_signature = GIT_WRITTEN_INDEX;
    bad_signature[0] = 'X';
    fix_checksum(bad_signature);
    write_index_bytes(bad_signature);
    EXPECT_FALSE(quietly([&] { return cache.read_index(); }));

    auto version_three = GIT_WRITTEN_INDEX;
    version_three[7] = 3;
    fix_checksum(version_three);
    write_index_bytes(version_three);
    EXPECT_FALSE(quietly([&] { return cache.read_index(); }));

    // says it has 2 entries but only holds 1
    auto lying_count = GIT_WRITTEN_INDEX;
    lying_count[11] = 2;
    fix_checksum(lying_count);
    write_index_bytes(lying_count);
    EXPECT_FALSE(quietly([&] { return cache.read_index(); }));
}

TEST_F(CacheDirTest, AnIndexThatIsNotSortedIsRefused) {
    ASSERT_TRUE(cache.add_entry("a", fake_stat(S_IFREG | 0644), sha(1)));
    ASSERT_TRUE(cache.add_entry("b", fake_stat(S_IFREG | 0644), sha(1)));
    ASSERT_TRUE(cache.write_index());
    auto bytes = index_bytes();
    // each entry is 64 bytes here (62 + a 1 byte name, rounded up to a multiple of 8): swap the names "a" and "b"
    bytes[12 + 62] = 'b';
    bytes[12 + 64 + 62] = 'a';
    fix_checksum(bytes);
    write_index_bytes(bytes);
    EXPECT_FALSE(quietly([&] { return cache.read_index(); }));
}

TEST_F(CacheDirTest, ALockFileStopsTheWriteAndLeavesTheIndexAlone) {
    ASSERT_TRUE(cache.add_entry("a", fake_stat(S_IFREG | 0644), sha(1)));
    ASSERT_TRUE(cache.write_index());
    auto before = index_bytes();

    ASSERT_TRUE(manager.writeFile(repo.getGitPath(), "index.lock", std::vector<uint8_t>{'x'}));
    ASSERT_TRUE(cache.add_entry("b", fake_stat(S_IFREG | 0644), sha(1)));
    EXPECT_FALSE(quietly([&] { return cache.write_index(); }));
    EXPECT_TRUE(index_bytes() == before);
    EXPECT_TRUE(std::filesystem::exists(root / ".git" / "index.lock"));     // not ours to remove
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv) ;
    return RUN_ALL_TESTS();
}

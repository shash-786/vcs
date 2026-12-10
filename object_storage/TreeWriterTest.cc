#include <gtest/gtest.h>
#include <cstring>
#include "TreeWriter.h"
#include "cache/CacheDir.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"
#include "hash/Hex.h"

// The expected ids are what `git write-tree` made of the same files
class TreeWriterTest : public ::testing::Test {
protected:
    FS::FSManager manager;
    Repo::Repository& repo = Repo::Repository::getInstance();
    ObjectStore store{manager, repo};
    CacheDir cache{manager, repo};
    TreeWriter writer{store};
    std::filesystem::path root;

    void SetUp() override {
        root = std::filesystem::temp_directory_path() / "TREE_WRITER_TEST";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / ".git" / "objects");
        repo.setRoot(root);
    }

    void TearDown() override {
        std::filesystem::remove_all(root);
    }

    // a file of the index: the blob of `content` is stored, `mode_bits` is what the file system says about the file
    void add(const std::string& name, const std::string& content, mode_t mode_bits = S_IFREG | 0644) {
        struct stat st;
        std::memset(&st, 0, sizeof(st));
        st.st_mode = mode_bits;
        st.st_size = content.size();
        std::vector<uint8_t> bytes(content.begin(), content.end());
        std::string id = store.write_object(Object::type::OBJECT_BLOB, bytes).value();
        ASSERT_TRUE(cache.add_entry(name, st, *Hash::hex_to_raw(id)));
    }

    std::string write() {
        auto result = writer.write_tree(cache);
        EXPECT_TRUE(result.success());
        return result.success() ? result.value() : "";
    }
};

TEST_F(TreeWriterTest, AnEmptyIndexIsTheEmptyTree) {
    EXPECT_EQ(write(), "4b825dc642cb6eb9a060e54bf8d69288fbee4904");
    EXPECT_TRUE(store.has_object("4b825dc642cb6eb9a060e54bf8d69288fbee4904"));
}

TEST_F(TreeWriterTest, OneFile) {
    add("a.txt", "hello\n");
    EXPECT_EQ(write(), "2e81171448eb9f2ee3821e3d447aa6b2fe3ddba1");
}

TEST_F(TreeWriterTest, DirectoriesAndTheOrderOfTheNames) {
    // a directory sorts as if its name ended in '/': so a/ comes after a-b and a.txt, but before a0
    add("a-b", "1\n");
    add("a.txt", "2\n");
    add("a/x", "3\n");
    add("a0", "4\n");
    add("run.sh", "#!/bin/sh\n", S_IFREG | 0755);
    add("link", "a.txt", S_IFLNK | 0777);
    add("sub/deep/f.txt", "deep\n");
    add("sub/g.txt", "g\n");

    std::string top = write();
    EXPECT_EQ(top, "5ad2eee96fc608a8fd5e6f5c932d698dc9901543");

    // the trees below are there too: a, and sub
    EXPECT_TRUE(store.has_object("edc566508fc1a91964d1ad1c27574fdab11e3da1"));
    EXPECT_TRUE(store.has_object("82e94bd9378729d03b30c409eb8f7323b9a2a095"));
}

TEST_F(TreeWriterTest, ADirectoryOnItsOwn) {
    add("sub/deep/f.txt", "deep\n");
    add("sub/g.txt", "g\n");
    // the tree of sub in the example above is the top tree here, and the top tree has nothing but sub
    EXPECT_EQ(write(), "3eaf7b053b211cf142ae4534b4a47c0f3832499a");
    EXPECT_TRUE(store.has_object("82e94bd9378729d03b30c409eb8f7323b9a2a095"));
}

TEST_F(TreeWriterTest, TheSameFilesMakeTheSameTree) {
    add("b.txt", "2\n");
    add("a.txt", "1\n");
    std::string first = write();
    EXPECT_EQ(write(), first);
}

TEST_F(TreeWriterTest, AChangedFileMakesANewTree) {
    add("a.txt", "1\n");
    std::string before = write();
    add("a.txt", "2\n");
    EXPECT_NE(write(), before);
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

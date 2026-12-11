#include <gtest/gtest.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include "Refs.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"

static const std::string ID_A = "ce013625030ba8dba906f756967f9e9ca394464a";
static const std::string ID_B = "cc628ccd10742baea8241c5924df992b5c019f71";

// Every test gets an empty repository: a HEAD on the branch main, and no commits
class RefsTest : public ::testing::Test {
protected:
    FS::FSManager manager;
    Repo::Repository& repo = Repo::Repository::getInstance();
    Refs refs{manager, repo};
    std::filesystem::path root;

    void SetUp() override {
        root = std::filesystem::temp_directory_path() / "REFS_TEST";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / ".git" / "refs" / "heads");
        repo.setRoot(root);
        write(".git/HEAD", "ref: refs/heads/main\n");
    }

    void TearDown() override {
        std::filesystem::remove_all(root);
    }

    void write(const std::string& path, const std::string& content) {
        std::filesystem::create_directories((root / path).parent_path());
        std::ofstream(root / path, std::ios::binary) << content;
    }

    std::string read(const std::string& path) {
        std::ifstream in(root / path, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    // anything that is printed on stderr is not what the test is about
    struct Quiet {
        std::ostringstream sink;
        std::streambuf* old = std::cerr.rdbuf(sink.rdbuf());
        ~Quiet() { std::cerr.rdbuf(old); }
    };
};

TEST_F(RefsTest, AFreshRepositoryIsOnABranchWithoutCommits) {
    auto result = refs.read_head();
    ASSERT_TRUE(result.success());
    Refs::Head head = result.value();
    EXPECT_EQ(head.ref, "refs/heads/main");
    EXPECT_EQ(head.commit, "");
}

TEST_F(RefsTest, HeadOnABranchThatHasACommit) {
    write(".git/refs/heads/main", ID_A + "\n");
    Refs::Head head = refs.read_head().value();
    EXPECT_EQ(head.ref, "refs/heads/main");
    EXPECT_EQ(head.commit, ID_A);
}

TEST_F(RefsTest, HeadWithoutNewlineOrWithExtraSpaces) {
    write(".git/refs/heads/main", ID_A);                    // no line ending
    write(".git/HEAD", "ref: refs/heads/main");             // that is what vcs init wrote
    EXPECT_EQ(refs.read_head().value().commit, ID_A);

    write(".git/HEAD", "ref:   refs/heads/main  \r\n");
    Refs::Head head = refs.read_head().value();
    EXPECT_EQ(head.ref, "refs/heads/main");
    EXPECT_EQ(head.commit, ID_A);
}

TEST_F(RefsTest, ADetachedHead) {
    write(".git/HEAD", ID_B + "\n");
    Refs::Head head = refs.read_head().value();
    EXPECT_EQ(head.ref, "");
    EXPECT_EQ(head.commit, ID_B);
}

TEST_F(RefsTest, HeadThatMakesNoSense) {
    Quiet quiet;
    for (const char* content : {"", "\n", "garbage\n", "ref:\n", "ref: nowhere\n", "ref: refs/heads/../x\n", "ref: refs/tags/v1\n", "ce01362\n", "ref: HEAD\n"}) {
        write(".git/HEAD", content);
        auto result = refs.read_head();
        ASSERT_TRUE(result.err_present()) << content;
        EXPECT_EQ(result.error(), errorcode::ReadError);
    }
    std::filesystem::remove(root / ".git" / "HEAD");
    EXPECT_TRUE(refs.read_head().err_present());
}

TEST_F(RefsTest, ABrokenBranchIsNotMistakenForAnEmptyOne) {
    Quiet quiet;
    // a commit made now would be a root commit and the branch would lose its history
    write(".git/refs/heads/main", "this is not an id\n");
    auto result = refs.read_head();
    ASSERT_TRUE(result.err_present());
    EXPECT_EQ(result.error(), errorcode::ReadError);
}

TEST_F(RefsTest, ReadsARef) {
    write(".git/refs/heads/topic", ID_A + "\n");
    write(".git/refs/heads/feature/x", ID_B + "\n");
    write(".git/refs/tags/v1", ID_A + "\n");
    EXPECT_EQ(refs.read_ref("refs/heads/topic").value(), ID_A);
    EXPECT_EQ(refs.read_ref("refs/heads/feature/x").value(), ID_B);
    EXPECT_EQ(refs.read_ref("refs/tags/v1").value(), ID_A);
}

TEST_F(RefsTest, APackedBranchIsNotAnEmptyBranch) {
    // after `git gc` the branch of HEAD is only a line in packed-refs
    write(".git/packed-refs", ID_A + " refs/heads/main\n");
    Refs::Head head = refs.read_head().value();
    EXPECT_EQ(head.ref, "refs/heads/main");
    EXPECT_EQ(head.commit, ID_A);
}

TEST_F(RefsTest, AFileBeatsTheLineInPackedRefs) {
    write(".git/packed-refs", ID_A + " refs/heads/main\n");
    write(".git/refs/heads/main", ID_B + "\n");
    EXPECT_EQ(refs.read_ref("refs/heads/main").value(), ID_B);
}

TEST_F(RefsTest, UpdateRefCreatesAndReplaces) {
    ASSERT_TRUE(refs.update_ref("refs/heads/topic", ID_A));
    EXPECT_EQ(read(".git/refs/heads/topic"), ID_A + "\n");

    ASSERT_TRUE(refs.update_ref("refs/heads/topic", ID_B));
    EXPECT_EQ(read(".git/refs/heads/topic"), ID_B + "\n");
    EXPECT_FALSE(std::filesystem::exists(root / ".git" / "refs" / "heads" / "topic.lock"));
}

TEST_F(RefsTest, UpdateRefMakesTheDirectories) {
    ASSERT_TRUE(refs.update_ref("refs/heads/feature/deep/x", ID_A));
    EXPECT_EQ(read(".git/refs/heads/feature/deep/x"), ID_A + "\n");
    ASSERT_TRUE(refs.update_ref("refs/tags/v1", ID_A));
    EXPECT_EQ(read(".git/refs/tags/v1"), ID_A + "\n");
}

TEST_F(RefsTest, UpdateRefStopsWhenSomeoneElseHoldsTheLock) {
    Quiet quiet;
    write(".git/refs/heads/topic", ID_A + "\n");
    write(".git/refs/heads/topic.lock", "");
    EXPECT_FALSE(refs.update_ref("refs/heads/topic", ID_B));
    EXPECT_NE(quiet.sink.str().find("Unable to create"), std::string::npos);
    EXPECT_EQ(read(".git/refs/heads/topic"), ID_A + "\n");          // untouched
    EXPECT_TRUE(std::filesystem::exists(root / ".git" / "refs" / "heads" / "topic.lock"));  // and not ours to delete
}

TEST_F(RefsTest, ErrorsOfReadRef) {
    Quiet quiet;
    EXPECT_EQ(refs.read_ref("refs/heads/nope").error(), errorcode::NotFound);
    EXPECT_EQ(refs.read_ref("refs/heads/../../x").error(), errorcode::InvalidArgument);
    EXPECT_EQ(refs.read_ref("HEAD").error(), errorcode::InvalidArgument);
    write(".git/refs/heads/broken", "xyz\n");
    EXPECT_EQ(refs.read_ref("refs/heads/broken").error(), errorcode::ReadError);
}

TEST_F(RefsTest, PackedRefs) {
    write(".git/packed-refs",
          "# pack-refs with: peeled fully-peeled sorted \n" +
          ID_A + " refs/heads/main\n" +
          ID_B + " refs/tags/v1\n" +
          "^" + ID_A + "\n");
    EXPECT_EQ(refs.read_ref("refs/heads/main").value(), ID_A);
    EXPECT_EQ(refs.read_ref("refs/tags/v1").value(), ID_B);
    EXPECT_EQ(refs.read_ref("refs/heads/mai").error(), errorcode::NotFound);        // the start of a name is not a name
}

TEST_F(RefsTest, UpdateRefRefusesWhatIsNotARefOrNotAnId) {
    Quiet quiet;
    EXPECT_FALSE(refs.update_ref("HEAD", ID_A));
    EXPECT_FALSE(refs.update_ref("main", ID_A));
    EXPECT_FALSE(refs.update_ref("refs/heads/../x", ID_A));
    EXPECT_FALSE(refs.update_ref("refs/heads/topic", "not an id"));
    EXPECT_FALSE(std::filesystem::exists(root / ".git" / "refs" / "heads" / "topic"));
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

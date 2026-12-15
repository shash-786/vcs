#include <gtest/gtest.h>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include "Add.h"
#include "Commit.h"
#include "cache/CacheDir.h"
#include "config/Config.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"
#include "hash/Hex.h"
#include "object_storage/CommitInfo.h"
#include "object_storage/ObjectStore.h"
#include "refs/Refs.h"

// Every test runs in a throw-away repository on the branch main, with a user who is Ada
class CommitTest : public ::testing::Test {
protected:
    FS::FSManager manager;
    Repo::Repository& repo = Repo::Repository::getInstance();
    ObjectStore store{manager, repo};
    Refs refs{manager, repo};
    std::filesystem::path root, old_cwd;
    std::string old_home;
    bool had_home = false;
    std::string out, err;           // what the last command printed

    void SetUp() override {
        if (const char* value = std::getenv("HOME")) {
            had_home = true;
            old_home = value;
        }
        old_cwd = std::filesystem::current_path();
        root = std::filesystem::temp_directory_path() / "COMMIT_TEST";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "home");
        std::filesystem::create_directories(root / "repo" / ".git" / "objects");
        std::filesystem::create_directories(root / "repo" / ".git" / "refs" / "heads");
        write("repo/.git/HEAD", "ref: refs/heads/main\n");
        write("home/.gitconfig", "[user]\n\tname = Ada Lovelace\n\temail = ada@example.com\n");
        setenv("HOME", (root / "home").c_str(), 1);
        Configuration::LoadGlobalConfig();

        // like vcs: setup_git_dir moved us to the root of the work tree
        std::filesystem::current_path(root / "repo");
        repo.setRoot(root / "repo");
    }

    void TearDown() override {
        std::filesystem::current_path(old_cwd);
        if (had_home)
            setenv("HOME", old_home.c_str(), 1);
        else
            unsetenv("HOME");
        Configuration::LoadGlobalConfig();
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

    // a file in the work tree that is added to the index
    void stage(const std::string& name, const std::string& content) {
        write("repo/" + name, content);
        run_add({name});
    }

    void run_add(std::vector<std::string> args) {
        Command::Add add(manager, repo, "");
        std::ostringstream sink;
        auto* old = std::cerr.rdbuf(sink.rdbuf());
        EXPECT_EQ(add.execute(args), 0);
        std::cerr.rdbuf(old);
    }

    int commit(std::vector<std::string> args) {
        Command::Commit cmd(manager, repo, "");
        std::ostringstream o, e;
        auto* old_out = std::cout.rdbuf(o.rdbuf());
        auto* old_err = std::cerr.rdbuf(e.rdbuf());
        int rc = cmd.execute(args);
        std::cout.rdbuf(old_out);
        std::cerr.rdbuf(old_err);
        out = o.str();
        err = e.str();
        return rc;
    }

    CommitInfo read_commit(const std::string& id) {
        auto result = store.read_commit(id);
        EXPECT_TRUE(result.success());
        return result.success() ? result.value() : CommitInfo();
    }

    std::string head() { return refs.read_head().value().commit; }
};

TEST_F(CommitTest, TheFirstCommit) {
    stage("a.txt", "hello\n");
    EXPECT_EQ(commit({"-m", "first commit"}), 0);
    std::string id = head();
    ASSERT_EQ(id.size(), 40u);
    EXPECT_EQ(out, "[main (root-commit) " + id.substr(0, 7) + "] first commit\n");
    EXPECT_EQ(err, "");

    CommitInfo info = read_commit(id);
    EXPECT_EQ(info.tree, "2e81171448eb9f2ee3821e3d447aa6b2fe3ddba1");          // the tree git makes of a.txt: hello
    EXPECT_TRUE(info.parents.empty());
    EXPECT_EQ(info.author.name, "Ada Lovelace");
    EXPECT_EQ(info.author.email, "ada@example.com");
    EXPECT_EQ(info.message, "first commit\n");
    EXPECT_TRUE(store.has_object(info.tree));

    // the branch is the file, and HEAD still points at the branch
    EXPECT_EQ(read("repo/.git/refs/heads/main"), id + "\n");
    EXPECT_EQ(read("repo/.git/HEAD"), "ref: refs/heads/main\n");
}

TEST_F(CommitTest, TheNextCommitHasTheOneBeforeAsItsParent) {
    stage("a.txt", "hello\n");
    ASSERT_EQ(commit({"-m", "first"}), 0);
    std::string first = head();

    stage("b.txt", "world\n");
    EXPECT_EQ(commit({"-m", "second"}), 0);
    std::string second = head();
    EXPECT_NE(first, second);
    EXPECT_EQ(out, "[main " + second.substr(0, 7) + "] second\n");              // no "(root-commit)" now

    CommitInfo info = read_commit(second);
    EXPECT_EQ(info.parents, std::vector<std::string>{first});
    EXPECT_NE(info.tree, read_commit(first).tree);
    EXPECT_EQ(info.message, "second\n");
}

TEST_F(CommitTest, WhoAndWhen) {
    stage("a.txt", "hello\n");
    time_t before = std::time(nullptr);
    ASSERT_EQ(commit({"-m", "first"}), 0);
    time_t after = std::time(nullptr);

    CommitInfo info = read_commit(head());
    EXPECT_GE(info.author.when, before);
    EXPECT_LE(info.author.when, after);
    EXPECT_TRUE(std::regex_match(info.author.tz, std::regex("[+-][0-9]{4}")));
    // there is only one of us: the author and the committer are the same
    EXPECT_EQ(info.author.to_string(), info.committer.to_string());
}

TEST_F(CommitTest, TheMessageMayHaveSeveralLines) {
    stage("a.txt", "hello\n");
    ASSERT_EQ(commit({"-m", "subject line\n\nfirst paragraph\nof the body"}), 0);
    EXPECT_EQ(read_commit(head()).message, "subject line\n\nfirst paragraph\nof the body\n");
    EXPECT_EQ(out.substr(out.find("] ") + 2), "subject line\n");
}

TEST_F(CommitTest, TheMessageEndsWithOneNewLine) {
    stage("a.txt", "hello\n");
    ASSERT_EQ(commit({"-m", "subject  \n\n\n"}), 0);
    EXPECT_EQ(read_commit(head()).message, "subject\n");
}

TEST_F(CommitTest, AnEmptyMessage) {
    stage("a.txt", "hello\n");
    EXPECT_EQ(commit({"-m", ""}), 1);
    EXPECT_EQ(err, "Aborting commit due to empty commit message.\n");
    EXPECT_EQ(commit({"-m", "  \n "}), 1);
    EXPECT_FALSE(std::filesystem::exists(root / "repo" / ".git" / "refs" / "heads" / "main"));
}

TEST_F(CommitTest, UsageErrors) {
    stage("a.txt", "hello\n");
    EXPECT_EQ(commit({}), 129);
    EXPECT_NE(err.find("usage: vcs commit"), std::string::npos);
    EXPECT_EQ(commit({"-m"}), 129);
    EXPECT_EQ(commit({"-x", "-m", "message"}), 129);
    EXPECT_EQ(commit({"message"}), 129);
    EXPECT_FALSE(std::filesystem::exists(root / "repo" / ".git" / "refs" / "heads" / "main"));
}

TEST_F(CommitTest, NothingToCommit) {
    // nothing in the index at all
    EXPECT_EQ(commit({"-m", "first"}), 1);
    EXPECT_EQ(out, "On branch main\nnothing to commit, use \"vcs add\" to stage changes\n");
    EXPECT_FALSE(std::filesystem::exists(root / "repo" / ".git" / "refs" / "heads" / "main"));

    // or nothing that is new since the last commit
    stage("a.txt", "hello\n");
    ASSERT_EQ(commit({"-m", "first"}), 0);
    std::string first = head();
    EXPECT_EQ(commit({"-m", "again"}), 1);
    EXPECT_EQ(head(), first);
}

TEST_F(CommitTest, AFileThatChangedIsNewEnough) {
    stage("a.txt", "hello\n");
    ASSERT_EQ(commit({"-m", "first"}), 0);
    stage("a.txt", "world\n");
    EXPECT_EQ(commit({"-m", "second"}), 0);
}

TEST_F(CommitTest, NoNameNoCommit) {
    stage("a.txt", "hello\n");
    write("home/.gitconfig", "[user]\n\temail = ada@example.com\n");
    Configuration::LoadGlobalConfig();
    EXPECT_EQ(commit({"-m", "first"}), 128);
    EXPECT_NE(err.find("Author identity unknown"), std::string::npos);
    EXPECT_NE(err.find("git config --global user.name"), std::string::npos);

    write("home/.gitconfig", "[user]\n\tname = Ada\n");
    Configuration::LoadGlobalConfig();
    EXPECT_EQ(commit({"-m", "first"}), 128);
    EXPECT_FALSE(std::filesystem::exists(root / "repo" / ".git" / "refs" / "heads" / "main"));
}

TEST_F(CommitTest, AnIdentityThatWouldBreakTheCommit) {
    stage("a.txt", "hello\n");
    write("home/.gitconfig", "[user]\n\tname = Ada <Lovelace>\n\temail = ada@example.com\n");
    Configuration::LoadGlobalConfig();
    EXPECT_EQ(commit({"-m", "first"}), 128);
    EXPECT_NE(err.find("cannot have a <"), std::string::npos);
}

TEST_F(CommitTest, TheRepositoryConfigNamesTheCommitter) {
    stage("a.txt", "hello\n");
    write("repo/.git/config", "[user]\n\tname = Grace Hopper\n\temail = grace@example.org\n");
    Configuration::LoadRepoConfig(root / "repo" / ".git");
    ASSERT_EQ(commit({"-m", "first"}), 0);
    EXPECT_EQ(read_commit(head()).author.name, "Grace Hopper");
    EXPECT_EQ(read_commit(head()).author.email, "grace@example.org");
}

TEST_F(CommitTest, ABranchWithASlashInItsName) {
    write("repo/.git/HEAD", "ref: refs/heads/feature/x\n");
    stage("a.txt", "hello\n");
    ASSERT_EQ(commit({"-m", "first"}), 0);
    EXPECT_EQ(out, "[feature/x (root-commit) " + head().substr(0, 7) + "] first\n");
    EXPECT_EQ(read("repo/.git/refs/heads/feature/x"), head() + "\n");
}

TEST_F(CommitTest, ADetachedHeadIsRefused) {
    stage("a.txt", "hello\n");
    ASSERT_EQ(commit({"-m", "first"}), 0);
    std::string first = head();

    write("repo/.git/HEAD", first + "\n");
    stage("b.txt", "world\n");
    EXPECT_EQ(commit({"-m", "second"}), 128);
    EXPECT_NE(err.find("HEAD is detached"), std::string::npos);
    EXPECT_EQ(read("repo/.git/HEAD"), first + "\n");
    EXPECT_EQ(read("repo/.git/refs/heads/main"), first + "\n");
}

TEST_F(CommitTest, WhenHeadMakesNoSenseNothingIsWritten) {
    stage("a.txt", "hello\n");
    write("repo/.git/HEAD", "garbage\n");
    EXPECT_EQ(commit({"-m", "first"}), 128);
    EXPECT_FALSE(std::filesystem::exists(root / "repo" / ".git" / "refs" / "heads" / "main"));
    EXPECT_EQ(read("repo/.git/HEAD"), "garbage\n");
}

TEST_F(CommitTest, AParentThatCannotBeReadStopsTheCommit) {
    stage("a.txt", "hello\n");
    // the branch names a commit that is not in the database: committing now would cut the history off
    write("repo/.git/refs/heads/main", "0000000000000000000000000000000000000001\n");
    EXPECT_EQ(commit({"-m", "second"}), 128);
    EXPECT_NE(err.find("cannot read the commit"), std::string::npos);
    EXPECT_EQ(read("repo/.git/refs/heads/main"), "0000000000000000000000000000000000000001\n");
}

TEST_F(CommitTest, ACorruptIndexStopsTheCommit) {
    write("repo/.git/index", "this is not an index");
    EXPECT_EQ(commit({"-m", "first"}), 128);
    EXPECT_NE(err.find("index file corrupt"), std::string::npos);
}

TEST_F(CommitTest, TheIndexIsNotTouched) {
    stage("a.txt", "hello\n");
    std::string before = read("repo/.git/index");
    ASSERT_EQ(commit({"-m", "first"}), 0);
    EXPECT_EQ(read("repo/.git/index"), before);
}

TEST_F(CommitTest, DirectoriesBecomeTrees) {
    stage("src/api/main.cc", "int main() {}\n");
    stage("src/util.cc", "// util\n");
    stage("README", "hi\n");
    ASSERT_EQ(commit({"-m", "a project"}), 0);

    // the top tree has README and src, and src has api and util.cc
    auto top = store.read_object(read_commit(head()).tree).value();
    std::string text(top.content.begin(), top.content.end());
    EXPECT_NE(text.find("100644 README"), std::string::npos);
    EXPECT_NE(text.find("40000 src"), std::string::npos);
    EXPECT_EQ(text.find("main.cc"), std::string::npos);                  // that one is two directories down
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

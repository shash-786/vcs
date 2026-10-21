#include <gtest/gtest.h>
#include "Add.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"
#include <fstream>
#include <iostream>
#include <sstream>

class AddTest : public ::testing::Test {
protected:
    FS::FSManager manager;
    Repo::Repository& repo = Repo::Repository::getInstance();
    Command::Add add_cmd{manager, repo, ""};
};

TEST_F(AddTest, FindCommonRoot_Simple) {
    std::vector<std::string> args = {"src/main.cc", "src/utils.cc"};
    std::string root = add_cmd.find_common_root(args);
    EXPECT_EQ(root, "src/");
}

TEST_F(AddTest, FindCommonRoot_Deep) {
    std::vector<std::string> args = {"src/api/v1/main.cc", "src/api/v1/utils.cc"};
    std::string root = add_cmd.find_common_root(args);
    EXPECT_EQ(root, "src/api/v1/");
}

TEST_F(AddTest, FindCommonRoot_NoCommon) {
    std::vector<std::string> args = {"src/main.cc", "include/utils.h"};
    std::string root = add_cmd.find_common_root(args);
    EXPECT_EQ(root, "");
}

TEST_F(AddTest, FindCommonRoot_RootFile) {
    std::vector<std::string> args = {"main.cc", "utils.cc"};
    std::string root = add_cmd.find_common_root(args);
    EXPECT_EQ(root, "");
}

TEST_F(AddTest, Match_Exact) {
    std::vector<bool> seen(1, false);
    bool res = add_cmd.match("main.cc", "main.cc", seen, 0);
    EXPECT_TRUE(res);
    EXPECT_TRUE(seen[0]);
}

TEST_F(AddTest, Match_Pattern) {
    std::vector<bool> seen(1, false);
    bool res = add_cmd.match("*.cc", "main.cc", seen, 0);
    EXPECT_TRUE(res);
    EXPECT_TRUE(seen[0]);
}

TEST_F(AddTest, Match_Fail) {
    std::vector<bool> seen(1, false);
    bool res = add_cmd.match("*.h", "main.cc", seen, 0);
    EXPECT_FALSE(res);
    EXPECT_FALSE(seen[0]);
}

TEST_F(AddTest, Resolve_Simple) {
    Command::Add cmd(manager, repo, "src/");
    std::string path = "main.cc";
    std::string resolved = cmd._resolve(path);
    EXPECT_EQ(resolved, "src/main.cc");
}

TEST_F(AddTest, Resolve_Parent) {
    Command::Add cmd(manager, repo, "src/api/");
    std::string path = "../main.cc";
    std::string resolved = cmd._resolve(path);
    EXPECT_EQ(resolved, "src/main.cc");
}

TEST_F(AddTest, Resolve_Dotfile) {
    // the dot of a name that merely starts with one used to be thrown away: '.gitignore' became 'gitignore'
    Command::Add cmd(manager, repo, "src/");
    std::string a = ".gitignore", b = "./.env", c = "../.hidden/file";
    EXPECT_EQ(cmd._resolve(a), "src/.gitignore");
    EXPECT_EQ(cmd._resolve(b), "src/.env");
    EXPECT_EQ(cmd._resolve(c), ".hidden/file");
}

// The tests below run in a throw-away work tree. The crawl works from the current directory, like
// vcs does once setup_git_dir has moved it to the root of the work tree
class AddWorkTreeTest : public ::testing::Test {
protected:
    FS::FSManager manager;
    Repo::Repository& repo = Repo::Repository::getInstance();
    std::filesystem::path root, old_cwd;
    std::string last_err;

    void SetUp() override {
        old_cwd = std::filesystem::current_path();
        root = std::filesystem::temp_directory_path() / "ADD_WORKTREE_TEST";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / ".git");
        std::filesystem::current_path(root);
        repo.setRoot(root);
    }

    void TearDown() override {
        std::filesystem::current_path(old_cwd);
        std::filesystem::remove_all(root);
    }

    void touch(const std::string& path, const std::string& content = "x\n") {
        std::filesystem::path p(path);
        if (!p.parent_path().empty())
            std::filesystem::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << content;
    }

    // run `vcs add <args>`: what it printed on stdout is returned, stderr goes to last_err
    std::string run(Command::Add& add, std::vector<std::string> args, int* rc = nullptr) {
        std::ostringstream out, err;
        auto* old_out = std::cout.rdbuf(out.rdbuf());
        auto* old_err = std::cerr.rdbuf(err.rdbuf());
        int code = add.execute(args);
        std::cout.rdbuf(old_out);
        std::cerr.rdbuf(old_err);
        if (rc)
            *rc = code;
        last_err = err.str();
        return out.str();
    }

    worktree crawl(Command::Add& add, const std::string& path = ".", const std::string& base = "") {
        worktree w;
        w.dr = std::make_unique<directory_ignore_ruleset>();
        add.read_work_tree(w, path, base);
        return w;
    }
};

TEST_F(AddWorkTreeTest, FilterKeepsTheNamesWhenNothingIsDropped) {
    // used to leave every name empty: an element was moved onto itself
    touch("a.txt"); touch("sub/b.txt"); touch("c.txt");
    Command::Add add(manager, repo, "");
    worktree w = crawl(add);
    ASSERT_EQ(w.files.size(), 3u);

    std::vector<std::string> args = {""}, originals = {"."};
    EXPECT_EQ(add.filter_work_tree_files(w, args, originals), 0);
    ASSERT_EQ(w.files.size(), 3u);
    EXPECT_EQ(w.files[0].name, "a.txt");
    EXPECT_EQ(w.files[1].name, "c.txt");
    EXPECT_EQ(w.files[2].name, "sub/b.txt");
}

TEST_F(AddWorkTreeTest, OverlappingPathspecsKeepEachFileOnce) {
    // used to fail with "top.txt did not match": the file had been moved by the first pathspec
    touch("top.txt"); touch("sub/a.txt");
    Command::Add add(manager, repo, "");
    worktree w = crawl(add);

    std::vector<std::string> args = {"", "top.txt"}, originals = {".", "top.txt"};
    EXPECT_EQ(add.filter_work_tree_files(w, args, originals), 0);
    ASSERT_EQ(w.files.size(), 2u);
    EXPECT_EQ(w.files[0].name, "sub/a.txt");
    EXPECT_EQ(w.files[1].name, "top.txt");
}

TEST_F(AddWorkTreeTest, FilterDropsWhatNoPathspecNames) {
    touch("a.txt"); touch("b.txt"); touch("c.cc");
    Command::Add add(manager, repo, "");
    worktree w = crawl(add);
    std::vector<std::string> args = {"b.txt", "*.cc"}, originals = args;
    EXPECT_EQ(add.filter_work_tree_files(w, args, originals), 0);
    ASSERT_EQ(w.files.size(), 2u);
    EXPECT_EQ(w.files[0].name, "b.txt");
    EXPECT_EQ(w.files[1].name, "c.cc");
}

TEST_F(AddWorkTreeTest, APathspecThatMatchesNothingIsAnError) {
    touch("a.txt");
    Command::Add add(manager, repo, "");
    int rc = 0;
    run(add, {"nope.txt"}, &rc);
    EXPECT_EQ(rc, 128);
    EXPECT_EQ(last_err, "fatal: pathspec 'nope.txt' did not match any files\n");
}

TEST_F(AddWorkTreeTest, NoPathspecIsNotACrash) {
    Command::Add add(manager, repo, "");
    int rc = -1;
    run(add, {}, &rc);
    EXPECT_EQ(rc, 0);
    EXPECT_TRUE(last_err.find("Nothing specified, nothing added.") != std::string::npos);
}

TEST_F(AddWorkTreeTest, DryRunListsTheFiles) {
    touch("b.txt"); touch("a.txt"); touch("sub/c.txt");
    Command::Add add(manager, repo, "");
    EXPECT_EQ(run(add, {"-n", "."}), "add 'a.txt'\nadd 'b.txt'\nadd 'sub/c.txt'\n");
    EXPECT_EQ(run(add, {"--dry-run", "sub"}), "add 'sub/c.txt'\n");
    EXPECT_EQ(run(add, {"-n", "a.txt", "b.txt"}), "add 'a.txt'\nadd 'b.txt'\n");
}

TEST_F(AddWorkTreeTest, AGlobInADirectoryComponentIsNotACrawlRoot) {
    // 's*/a.txt' used to make the crawl open a directory called "s*/": it does not exist, and that crashed
    touch("src/a.txt"); touch("other/a.txt");
    Command::Add add(manager, repo, "");
    int rc = -1;
    EXPECT_EQ(run(add, {"-n", "s*/a.txt"}, &rc), "add 'src/a.txt'\n");
    EXPECT_EQ(rc, 0);
}

TEST_F(AddWorkTreeTest, DotfilesAreNames) {
    touch(".env"); touch(".gitignore", "*.log\n"); touch("a.log");
    Command::Add add(manager, repo, "");
    EXPECT_EQ(run(add, {"-n", ".env"}), "add '.env'\n");
    EXPECT_EQ(run(add, {"-n", "./.env"}), "add '.env'\n");
    EXPECT_EQ(run(add, {"-n", ".gitignore"}), "add '.gitignore'\n");
}

TEST_F(AddWorkTreeTest, NothingOutsideTheWorkTreeCanBeAdded) {
    // these used to be happily selected: '..' in the middle and absolute paths led out of the work tree
    touch("a/keep.txt");
    Command::Add add(manager, repo, "");
    int rc = 0;
    EXPECT_EQ(run(add, {"-n", "../x"}, &rc), "");
    EXPECT_EQ(rc, 128);
    EXPECT_EQ(run(add, {"-n", "a/../../x"}, &rc), "");
    EXPECT_EQ(rc, 128);
    EXPECT_EQ(run(add, {"-n", (root.parent_path() / "x").string()}, &rc), "");
    EXPECT_EQ(rc, 128);
    EXPECT_TRUE(last_err.find("is outside repository") != std::string::npos);

    // while an absolute path inside the work tree is fine
    EXPECT_EQ(run(add, {"-n", (root / "a" / "keep.txt").string()}), "add 'a/keep.txt'\n");
}

TEST_F(AddWorkTreeTest, IgnoreRules) {
    touch(".gitignore", "*.log\nbuild/\n!keep.log\nsecret.txt\n");
    touch("a.log"); touch("keep.log"); touch("ok.txt");
    touch("secret.txt"); touch("sub/secret.txt");
    touch("build/x.o"); touch("sub/build/y.o");
    touch("src/build");                 // a FILE called build: the rule 'build/' is only for directories
    Command::Add add(manager, repo, "");

    EXPECT_EQ(run(add, {"-n", "."}), "add '.gitignore'\nadd 'keep.log'\nadd 'ok.txt'\nadd 'src/build'\n");
    // -f does not skip the ignored files
    EXPECT_EQ(run(add, {"-nf", "."}),
              "add '.gitignore'\nadd 'a.log'\nadd 'build/x.o'\nadd 'keep.log'\nadd 'ok.txt'\n"
              "add 'secret.txt'\nadd 'src/build'\nadd 'sub/build/y.o'\nadd 'sub/secret.txt'\n");
}

TEST_F(AddWorkTreeTest, GitignoreWithCrlfAndTrailingSpaces) {
    touch(".gitignore", "*.log\r\n*.tmp \r\n# a comment\r\n\r\n");
    touch("a.log"); touch("b.tmp"); touch("c.txt");
    Command::Add add(manager, repo, "");
    EXPECT_EQ(run(add, {"-n", "."}), "add '.gitignore'\nadd 'c.txt'\n");
}

TEST_F(AddWorkTreeTest, AnchoredRules) {
    touch(".gitignore", "/top.txt\ndocs/tmp\n*.o\n");
    touch("top.txt"); touch("sub/top.txt");     // '/top.txt' is the one in this directory only
    touch("docs/tmp"); touch("sub/docs/tmp");   // 'docs/tmp' has a '/' in the middle: relative to here too
    touch("x.o"); touch("sub/y.o");             // '*.o' has none: any level
    Command::Add add(manager, repo, "");
    EXPECT_EQ(run(add, {"-n", "."}), "add '.gitignore'\nadd 'sub/docs/tmp'\nadd 'sub/top.txt'\n");
}

TEST_F(AddWorkTreeTest, RulesOfADirectoryOnlyApplyBelowIt) {
    touch("src/.gitignore", "*.gen\n");
    touch("src/a.gen"); touch("src/deep/b.gen"); touch("other.gen"); touch("src/a.cc");
    Command::Add add(manager, repo, "");
    EXPECT_EQ(run(add, {"-n", "."}), "add 'other.gen'\nadd 'src/.gitignore'\nadd 'src/a.cc'\n");
}

TEST_F(AddWorkTreeTest, RulesOfAncestorDirectoriesApplyWhenTheCrawlStartsBelowThem) {
    // the prefix walk used to spell "src" and the crawl "src/": the rules of the first kind never matched
    touch("src/.gitignore", "gen/out.txt\n");
    touch("src/gen/out.txt"); touch("src/gen/keep.txt"); touch("src/a.txt");
    Command::Add add(manager, repo, "");

    EXPECT_EQ(run(add, {"-n", "."}), "add 'src/.gitignore'\nadd 'src/a.txt'\nadd 'src/gen/keep.txt'\n");
    // starting the crawl in src/gen/ has to give the same answer for what is in there
    EXPECT_EQ(run(add, {"-n", "src/gen/"}), "add 'src/gen/keep.txt'\n");
}

TEST_F(AddWorkTreeTest, ARuleIsNotReadTwiceWhenTheCrawlStartsInADirectory) {
    touch("src/api/.gitignore", "*.gen\n!keep.gen\n");
    touch("src/api/a.gen"); touch("src/api/keep.gen");
    Command::Add add(manager, repo, "");
    worktree w = crawl(add, "src/api/", "src/api/");
    // the root and src/ have no .gitignore: what is loaded is exactly the 2 rules of src/api/, popped again afterwards
    EXPECT_EQ(w.dr->nr, 0);
    EXPECT_EQ(w.dr->rules.size(), 0u);
    ASSERT_EQ(w.files.size(), 2u);                    // .gitignore and keep.gen
    EXPECT_EQ(w.files[1].name, "src/api/keep.gen");
}

TEST_F(AddWorkTreeTest, FromASubdirectory) {
    touch("sub/a.txt"); touch("top.txt");
    Command::Add add(manager, repo, "sub/");        // as if the user typed it inside sub/ (the process itself sits at the root)
    EXPECT_EQ(run(add, {"-n", "a.txt"}), "add 'sub/a.txt'\n");
    EXPECT_EQ(run(add, {"-n", "../top.txt"}), "add 'top.txt'\n");
    EXPECT_EQ(run(add, {"-n", "."}), "add 'sub/a.txt'\n");
    EXPECT_EQ(run(add, {"-n", ".."}), "add 'sub/a.txt'\nadd 'top.txt'\n");
}

TEST_F(AddWorkTreeTest, SymlinksAreCollectedAsFiles) {
    touch("t.txt");
    std::filesystem::create_symlink("t.txt", root / "link");
    std::filesystem::create_symlink("nowhere", root / "dangling");
    Command::Add add(manager, repo, "");
    EXPECT_EQ(run(add, {"-n", "."}), "add 'dangling'\nadd 'link'\nadd 't.txt'\n");
}

TEST_F(AddWorkTreeTest, UnknownOptionIsRejected) {
    touch("a.txt");
    Command::Add add(manager, repo, "");
    int rc = 0;
    run(add, {"--bogus", "a.txt"}, &rc);
    EXPECT_EQ(rc, 129);
    EXPECT_TRUE(last_err.find("unknown option '--bogus'") != std::string::npos);
    run(add, {"-nx", "a.txt"}, &rc);
    EXPECT_EQ(rc, 129);
}

TEST_F(AddWorkTreeTest, DashDashEndsTheOptions) {
    touch("-n");
    Command::Add add(manager, repo, "");
    EXPECT_EQ(run(add, {"-n", "--", "-n"}), "add '-n'\n");
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

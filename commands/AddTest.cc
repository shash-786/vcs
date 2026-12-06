#include <gtest/gtest.h>
#include "Add.h"
#include "cache/CacheDir.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"
#include "hash/Hex.h"
#include "object_storage/ObjectStore.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <unistd.h>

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

    std::vector<std::string> args = {""};
    std::vector<bool> seen;
    add.filter_work_tree_files(w, args, seen);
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

    std::vector<std::string> args = {"", "top.txt"};
    std::vector<bool> seen;
    add.filter_work_tree_files(w, args, seen);
    EXPECT_TRUE(seen[0] && seen[1]);
    ASSERT_EQ(w.files.size(), 2u);
    EXPECT_EQ(w.files[0].name, "sub/a.txt");
    EXPECT_EQ(w.files[1].name, "top.txt");
}

TEST_F(AddWorkTreeTest, FilterDropsWhatNoPathspecNames) {
    touch("a.txt"); touch("b.txt"); touch("c.cc");
    Command::Add add(manager, repo, "");
    worktree w = crawl(add);
    std::vector<std::string> args = {"b.txt", "*.cc"};
    std::vector<bool> seen;
    add.filter_work_tree_files(w, args, seen);
    EXPECT_TRUE(seen[0] && seen[1]);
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

// `vcs add` with the index and the object database: what gets staged
class AddStageTest : public AddWorkTreeTest {
protected:
    ObjectStore store{manager, repo};

    static std::vector<uint8_t> bytes(const std::string& s) {
        return std::vector<uint8_t>(s.begin(), s.end());
    }

    std::string blob_id(const std::string& content) {
        return store.hash_object(Object::type::OBJECT_BLOB, bytes(content)).value();
    }

    // "<mode> <id> <name>" for every entry of the index
    std::vector<std::string> staged() {
        CacheDir cache(manager, repo);
        EXPECT_TRUE(cache.read_index());
        std::vector<std::string> lines;
        for (const auto& ce : cache.entries()) {
            std::ostringstream line;
            line << std::oct << cache_entry_mode(ce.get()) << std::dec << " "
                 << Hash::raw_to_hex(std::span<const uint8_t>(ce->sha1, 20)) << " " << ce->name;
            lines.push_back(line.str());
        }
        return lines;
    }

    // what the blob `id` holds
    std::string blob_content(const std::string& id) {
        auto object = store.read_object(id);
        EXPECT_TRUE(object.success());
        if (object.err_present())
            return "";
        std::vector<uint8_t> raw = object.value().content;
        return std::string(raw.begin(), raw.end());
    }

    std::string file_text(const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    int add(std::vector<std::string> args, const std::string& prefix = "") {
        Command::Add cmd(manager, repo, prefix);
        int rc = -1;
        out = run(cmd, args, &rc);
        return rc;
    }

    std::string out;
};

TEST_F(AddStageTest, StagesANewFile) {
    touch("a.txt", "hello\n");
    EXPECT_EQ(add({"a.txt"}), 0);
    EXPECT_EQ(out, "");
    EXPECT_EQ(last_err, "");

    EXPECT_EQ(staged(), (std::vector<std::string>{"100644 ce013625030ba8dba906f756967f9e9ca394464a a.txt"}));
    // and the content is in the object database
    EXPECT_EQ(blob_content("ce013625030ba8dba906f756967f9e9ca394464a"), "hello\n");
}

TEST_F(AddStageTest, StagesEverythingBelowADirectory) {
    touch("top.txt", "world\n");
    touch("sub/b.txt", "hello\n");
    touch("sub/deep/c.txt", "hello\n");
    EXPECT_EQ(add({"."}), 0);
    EXPECT_EQ(staged(), (std::vector<std::string>{
        "100644 ce013625030ba8dba906f756967f9e9ca394464a sub/b.txt",
        "100644 ce013625030ba8dba906f756967f9e9ca394464a sub/deep/c.txt",
        "100644 cc628ccd10742baea8241c5924df992b5c019f71 top.txt",
    }));
    // the same content is one object
    EXPECT_TRUE(store.has_object("ce013625030ba8dba906f756967f9e9ca394464a"));
}

TEST_F(AddStageTest, TheExecutableBitIsKept) {
    touch("run.sh", "#!/bin/sh\n");
    touch("plain.txt", "x\n");
    std::filesystem::permissions("run.sh", std::filesystem::perms::owner_exec, std::filesystem::perm_options::add);
    EXPECT_EQ(add({"."}), 0);
    std::vector<std::string> entries = staged();
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].substr(0, 6), "100644");     // plain.txt
    EXPECT_EQ(entries[1].substr(0, 6), "100755");     // run.sh
}

TEST_F(AddStageTest, ASymlinkIsStoredAsItsText) {
    touch("a.txt", "hello\n");
    std::filesystem::create_symlink("a.txt", "link");
    std::filesystem::create_symlink("nowhere", "dangling");
    EXPECT_EQ(add({"."}), 0);
    EXPECT_EQ(staged(), (std::vector<std::string>{
        "100644 ce013625030ba8dba906f756967f9e9ca394464a a.txt",
        "120000 5425ec0feb1edc20db0d742ffb8877b972b46134 dangling",     // "nowhere"
        "120000 8d14cbf983b3fad683171c9418998d9f68340823 link",         // "a.txt": not the content it points at
    }));
    EXPECT_EQ(blob_content("8d14cbf983b3fad683171c9418998d9f68340823"), "a.txt");
}

TEST_F(AddStageTest, EmptyAndBinaryFiles) {
    touch("empty", "");
    touch("nul.bin", std::string("a\0b\0\0c", 6));
    EXPECT_EQ(add({"."}), 0);
    EXPECT_EQ(staged(), (std::vector<std::string>{
        "100644 e69de29bb2d1d6434b8b29ae775ad8c2e48c5391 empty",
        "100644 " + blob_id(std::string("a\0b\0\0c", 6)) + " nul.bin",
    }));
    EXPECT_EQ(blob_content(blob_id(std::string("a\0b\0\0c", 6))), std::string("a\0b\0\0c", 6));
}

TEST_F(AddStageTest, TheEntryHasTheFileStat) {
    touch("a.txt", "hello\n");
    EXPECT_EQ(add({"a.txt"}), 0);

    struct stat st;
    ASSERT_EQ(lstat("a.txt", &st), 0);
    CacheDir cache(manager, repo);
    ASSERT_TRUE(cache.read_index());
    const cache_entry* ce = cache.find("a.txt");
    ASSERT_TRUE(ce != nullptr);
    EXPECT_EQ(ntohl(ce->ce_size), 6u);
    EXPECT_EQ(ntohl(ce->ce_mtime.sec), static_cast<uint32_t>(st.st_mtime));
    EXPECT_EQ(ntohl(ce->ce_ino), static_cast<uint32_t>(st.st_ino));
}

TEST_F(AddStageTest, AFileThatChangedIsStagedAgain) {
    touch("a.txt", "hello\n");
    EXPECT_EQ(add({"a.txt"}), 0);

    touch("a.txt", "world\n");
    EXPECT_EQ(add({"a.txt"}), 0);
    EXPECT_EQ(staged(), (std::vector<std::string>{"100644 cc628ccd10742baea8241c5924df992b5c019f71 a.txt"}));
    EXPECT_EQ(blob_content("cc628ccd10742baea8241c5924df992b5c019f71"), "world\n");
    // the first version stays in the database: objects are never deleted
    EXPECT_TRUE(store.has_object("ce013625030ba8dba906f756967f9e9ca394464a"));
}

TEST_F(AddStageTest, AChangedModeIsStagedToo) {
    touch("a.txt", "hello\n");
    EXPECT_EQ(add({"a.txt"}), 0);
    std::filesystem::permissions("a.txt", std::filesystem::perms::owner_exec, std::filesystem::perm_options::add);

    EXPECT_EQ(add({"-n", "a.txt"}), 0);
    EXPECT_EQ(out, "add 'a.txt'\n");
    EXPECT_EQ(add({"a.txt"}), 0);
    EXPECT_EQ(staged(), (std::vector<std::string>{"100755 ce013625030ba8dba906f756967f9e9ca394464a a.txt"}));
}

TEST_F(AddStageTest, AnUnchangedFileLeavesTheIndexAlone) {
    touch("a.txt", "hello\n");
    EXPECT_EQ(add({"."}), 0);
    std::string before = file_text(repo.getIndexPath());

    // even if it was touched: same content, nothing to stage
    auto then = std::filesystem::file_time_type::clock::now() + std::chrono::hours(1);
    std::filesystem::last_write_time("a.txt", then);
    EXPECT_EQ(add({"-n", "."}), 0);
    EXPECT_EQ(out, "");
    EXPECT_EQ(add({"."}), 0);
    EXPECT_EQ(file_text(repo.getIndexPath()), before);
}

TEST_F(AddStageTest, TheOtherEntriesStayAsTheyAre) {
    touch("a.txt", "hello\n");
    touch("b.txt", "world\n");
    EXPECT_EQ(add({"."}), 0);
    touch("a.txt", "changed\n");
    touch("b.txt", "changed\n");
    touch("c.txt", "new\n");

    EXPECT_EQ(add({"a.txt"}), 0);
    std::vector<std::string> entries = staged();
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0], "100644 " + blob_id("changed\n") + " a.txt");
    EXPECT_EQ(entries[1], "100644 cc628ccd10742baea8241c5924df992b5c019f71 b.txt");     // still what was staged
}

TEST_F(AddStageTest, DryRunStagesNothing) {
    touch("a.txt", "hello\n");
    EXPECT_EQ(add({"-n", "a.txt"}), 0);
    EXPECT_EQ(out, "add 'a.txt'\n");
    EXPECT_FALSE(std::filesystem::exists(repo.getIndexPath()));
    EXPECT_FALSE(store.has_object("ce013625030ba8dba906f756967f9e9ca394464a"));
}

TEST_F(AddStageTest, FilesAreNamedFromTheRootWhateverTheCurrentDirectory) {
    touch("sub/a.txt", "hello\n");
    touch("top.txt", "world\n");
    // the user is in sub/ (we are at the root, the prefix says where they were)
    EXPECT_EQ(add({"a.txt", "../top.txt"}, "sub/"), 0);
    EXPECT_EQ(staged(), (std::vector<std::string>{
        "100644 ce013625030ba8dba906f756967f9e9ca394464a sub/a.txt",
        "100644 cc628ccd10742baea8241c5924df992b5c019f71 top.txt",
    }));
}

TEST_F(AddStageTest, AFileBecomesADirectoryAndTheOtherWayRound) {
    touch("x", "a file\n");
    EXPECT_EQ(add({"."}), 0);
    std::filesystem::remove("x");
    touch("x/inside.txt", "now a directory\n");
    EXPECT_EQ(add({"."}), 0);
    ASSERT_EQ(staged().size(), 1u);
    EXPECT_EQ(staged()[0].substr(48), "x/inside.txt");

    std::filesystem::remove_all("x");
    touch("x", "a file again\n");
    EXPECT_EQ(add({"."}), 0);
    ASSERT_EQ(staged().size(), 1u);
    EXPECT_EQ(staged()[0].substr(48), "x");
}

TEST_F(AddStageTest, ACorruptIndexStopsEverything) {
    touch("a.txt", "hello\n");
    touch(".git/index", "this is not an index");
    EXPECT_EQ(add({"a.txt"}), 128);
    EXPECT_NE(last_err.find("index file corrupt"), std::string::npos);
    EXPECT_FALSE(store.has_object("ce013625030ba8dba906f756967f9e9ca394464a"));
}

TEST_F(AddStageTest, AFileThatCannotBeReadStopsTheWholeAdd) {
    if (geteuid() == 0)
        return;     // root reads everything
    touch("a.txt", "hello\n");
    touch("secret.txt", "secret\n");
    touch("z.txt", "world\n");
    std::filesystem::permissions("secret.txt", std::filesystem::perms::none);

    EXPECT_EQ(add({"."}), 128);
    EXPECT_EQ(last_err,
              "error: open(\"secret.txt\"): Permission denied\n"
              "error: unable to index file 'secret.txt'\n"
              "fatal: adding files failed\n");
    // the files that could be read are not staged either
    EXPECT_FALSE(std::filesystem::exists(repo.getIndexPath()));

    std::filesystem::permissions("secret.txt", std::filesystem::perms::owner_all);
    EXPECT_EQ(add({"."}), 0);
    EXPECT_EQ(staged().size(), 3u);
}

TEST_F(AddStageTest, AddingTwiceChangesNothing) {
    touch("a.txt", "hello\n");
    touch("sub/b.txt", "world\n");
    EXPECT_EQ(add({"."}), 0);
    std::vector<std::string> first = staged();
    std::string index = file_text(repo.getIndexPath());
    EXPECT_EQ(add({"."}), 0);
    EXPECT_EQ(staged(), first);
    EXPECT_EQ(file_text(repo.getIndexPath()), index);
}

TEST_F(AddStageTest, DryRunListsWhatWouldBeStaged) {
    touch("old.txt", "1\n");
    touch("same.txt", "2\n");
    EXPECT_EQ(add({"."}), 0);
    touch("old.txt", "changed\n");
    touch("new.txt", "3\n");

    // the new file and the changed one, not the one that is as it was
    EXPECT_EQ(add({"-n", "."}), 0);
    EXPECT_EQ(out, "add 'new.txt'\nadd 'old.txt'\n");
}

TEST_F(AddStageTest, ADeletedFileLeavesTheIndex) {
    touch("a.txt", "hello\n");
    touch("b.txt", "world\n");
    EXPECT_EQ(add({"."}), 0);

    std::filesystem::remove("a.txt");
    EXPECT_EQ(add({"-n", "."}), 0);
    EXPECT_EQ(out, "remove 'a.txt'\n");
    EXPECT_EQ(staged().size(), 2u);                 // a dry run changes nothing

    EXPECT_EQ(add({"a.txt"}), 0);                   // the pathspec names a file that is only in the index
    EXPECT_EQ(staged(), (std::vector<std::string>{"100644 cc628ccd10742baea8241c5924df992b5c019f71 b.txt"}));
}

TEST_F(AddStageTest, DeletionsAreFoundBelowADirectoryAndByDot) {
    touch("sub/a.txt", "hello\n");
    touch("sub/deep/b.txt", "world\n");
    touch("top.txt", "x\n");
    EXPECT_EQ(add({"."}), 0);

    std::filesystem::remove_all("sub");
    EXPECT_EQ(add({"sub"}), 0);                     // a directory that is not there any more is fine
    EXPECT_EQ(staged().size(), 1u);

    touch("gone/a.txt");
    EXPECT_EQ(add({"gone"}), 0);
    std::filesystem::remove_all("gone");
    EXPECT_EQ(add({"."}), 0);
    EXPECT_EQ(staged().size(), 1u);
    EXPECT_EQ(staged()[0].substr(48), "top.txt");
}

TEST_F(AddStageTest, AGlobAlsoMatchesTheDeletedFiles) {
    touch("a.c", "1\n");
    touch("b.c", "2\n");
    touch("c.h", "3\n");
    EXPECT_EQ(add({"."}), 0);

    std::filesystem::remove("a.c");
    std::filesystem::remove("c.h");
    EXPECT_EQ(add({"*.c"}), 0);
    std::vector<std::string> entries = staged();
    ASSERT_EQ(entries.size(), 2u);                  // c.h was not named
    EXPECT_EQ(entries[0].substr(48), "b.c");
    EXPECT_EQ(entries[1].substr(48), "c.h");
}

TEST_F(AddStageTest, PathspecsThatMatchNothingAreStillErrors) {
    touch("a.txt", "hello\n");
    EXPECT_EQ(add({"."}), 0);

    EXPECT_EQ(add({"nope.txt"}), 128);
    EXPECT_EQ(last_err, "fatal: pathspec 'nope.txt' did not match any files\n");
    EXPECT_EQ(add({"*.zzz"}), 128);                 // a glob that matches nothing, there is no file to point at
    EXPECT_EQ(add({"a.txt", "sub/nope"}), 128);
    EXPECT_EQ(last_err, "fatal: pathspec 'sub/nope' did not match any files\n");
}

TEST_F(AddStageTest, NothingIsStagedWhenAPathspecIsWrong) {
    touch("a.txt", "hello\n");
    EXPECT_EQ(add({"a.txt", "nope.txt"}), 128);
    EXPECT_FALSE(std::filesystem::exists(repo.getIndexPath()));
    EXPECT_FALSE(store.has_object("ce013625030ba8dba906f756967f9e9ca394464a"));
}

TEST_F(AddStageTest, ADirectoryInPlaceOfAFile) {
    touch("x", "a file\n");
    EXPECT_EQ(add({"."}), 0);
    std::filesystem::remove("x");
    touch("x/inside.txt", "now a directory\n");

    EXPECT_EQ(add({"-n", "."}), 0);
    EXPECT_EQ(out, "remove 'x'\nadd 'x/inside.txt'\n");
}

TEST_F(AddStageTest, FromASubdirectoryTheDeletionIsFoundToo) {
    touch("sub/a.txt", "1\n");
    touch("top.txt", "2\n");
    EXPECT_EQ(add({"."}), 0);
    std::filesystem::remove("sub/a.txt");
    std::filesystem::remove("top.txt");

    EXPECT_EQ(add({"-n", "."}, "sub/"), 0);
    EXPECT_EQ(out, "remove 'sub/a.txt'\n");
    EXPECT_EQ(add({"-n", ".."}, "sub/"), 0);
    EXPECT_EQ(out, "remove 'sub/a.txt'\nremove 'top.txt'\n");
}

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

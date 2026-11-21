#include <gtest/gtest.h>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include "Rm.h"
#include "cache/CacheDir.h"
#include "compression/ZlibCompression.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"
#include "hash/Hex.h"
#include "hash/SHA1Hash.h"

/*
Every test runs in a throw-away repository. The index is built with CacheDir, and "committing"
writes the tree and commit objects by hand (rm reads HEAD's tree to see what was committed).
*/
class RmTest : public ::testing::Test {
protected:
    FS::FSManager manager;
    Repo::Repository& repo = Repo::Repository::getInstance();
    std::filesystem::path root, old_cwd;
    std::string out, err;           // what the last command printed

    void SetUp() override {
        old_cwd = std::filesystem::current_path();
        root = std::filesystem::temp_directory_path() / "RM_TEST";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / ".git" / "objects");
        std::filesystem::create_directories(root / ".git" / "refs" / "heads");
        write_text(root / ".git" / "HEAD", "ref: refs/heads/main\n");
        // like vcs: setup_git_dir moved us to the root of the work tree
        std::filesystem::current_path(root);
        repo.setRoot(root);
    }

    void TearDown() override {
        std::filesystem::current_path(old_cwd);
        std::filesystem::remove_all(root);
    }

    static void write_text(const std::filesystem::path& p, const std::string& content) {
        if (!p.parent_path().empty())
            std::filesystem::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << content;
    }

    static std::string read_text(const std::filesystem::path& p) {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    static std::span<const uint8_t> bytes_of(const std::string& s) {
        return std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(s.data()), s.size());
    }

    std::string blob_id(const std::string& content) {
        Hash::SHA1Hash hasher;
        return hasher.compute_hash("blob " + std::to_string(content.size()) + '\0', bytes_of(content)).value();
    }

    // put the file in the work tree and its entry in the index
    void stage(const std::string& name, const std::string& content) {
        write_text(root / name, content);
        stage_existing(name);
    }

    // make the index entry for a file (or symlink) that is already in the work tree
    void stage_existing(const std::string& name) {
        struct stat st;
        ASSERT_EQ(lstat(name.c_str(), &st), 0);
        std::string content = S_ISLNK(st.st_mode) ? std::filesystem::read_symlink(name).string() : read_text(name);
        CacheDir cache(manager, repo);
        ASSERT_TRUE(cache.read_index());
        ASSERT_TRUE(cache.add_entry(name, st, *Hash::hex_to_raw(blob_id(content))));
        ASSERT_TRUE(cache.write_index());
    }

    std::string write_object(const std::string& type, const std::string& content) {
        std::string payload = type + " " + std::to_string(content.size()) + '\0' + content;
        Hash::SHA1Hash hasher;
        std::string id = hasher.compute_hash(bytes_of(payload)).value();

        std::filesystem::path tmp = root / ".git" / "payload.tmp";
        write_text(tmp, payload);
        Compression::ZlibUtils zlib;
        std::vector<uint8_t> packed = zlib.compress(tmp).value();
        std::filesystem::remove(tmp);

        std::filesystem::path dir = root / ".git" / "objects" / id.substr(0, 2);
        std::filesystem::create_directories(dir);
        manager.writeFile(dir, id.substr(2), packed);
        return id;
    }

    struct Item { std::string path; uint32_t mode; Hash::Sha1Raw id; };

    // the tree object for the items below `prefix` ("" or "dir/")
    std::string write_tree(const std::vector<Item>& items, const std::string& prefix) {
        std::map<std::string, std::vector<Item>> dirs;
        std::map<std::string, std::string> entries;     // sort key -> the bytes of the entry
        for (const Item& item : items) {
            std::string rest = item.path.substr(prefix.size());
            size_t slash = rest.find('/');
            if (slash == std::string::npos) {
                std::ostringstream mode;
                mode << std::oct << item.mode;
                entries[rest] = mode.str() + " " + rest + '\0' + std::string(item.id.begin(), item.id.end());
            } else {
                dirs[rest.substr(0, slash)].push_back(item);
            }
        }
        for (auto& [name, sub] : dirs) {
            auto id = *Hash::hex_to_raw(write_tree(sub, prefix + name + "/"));
            // git sorts a directory as if its name ended in '/'
            entries[name + "/"] = "40000 " + name + '\0' + std::string(id.begin(), id.end());
        }
        std::string body;
        for (auto& [key, entry] : entries)
            body += entry;
        return write_object("tree", body);
    }

    // commit what the index holds right now: HEAD then names a commit with that tree
    void commit_index() {
        CacheDir cache(manager, repo);
        ASSERT_TRUE(cache.read_index());
        std::vector<Item> items;
        for (const auto& ce : cache.entries()) {
            Item item;
            item.path = ce->name;
            item.mode = cache_entry_mode(ce.get());
            std::copy(ce->sha1, ce->sha1 + 20, item.id.begin());
            items.push_back(item);
        }
        std::string tree = write_tree(items, "");
        std::string commit = write_object("commit", "tree " + tree + "\nauthor T <t@t> 1700000000 +0000\ncommitter T <t@t> 1700000000 +0000\n\nmsg\n");
        write_text(root / ".git" / "refs" / "heads" / "main", commit + "\n");
    }

    // run `vcs rm` and keep what it printed in `out` and `err`
    int rm(std::vector<std::string> args, const std::string& prefix = "") {
        Command::Rm cmd(manager, repo, prefix);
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

    std::vector<std::string> indexed() {
        CacheDir cache(manager, repo);
        EXPECT_TRUE(cache.read_index());
        std::vector<std::string> names;
        for (const auto& ce : cache.entries())
            names.push_back(ce->name);
        return names;
    }

    static bool exists(const std::string& path) {
        return std::filesystem::exists(std::filesystem::symlink_status(path));
    }

    bool said(const std::string& text) { return err.find(text) != std::string::npos; }
};

TEST_F(RmTest, RemovesACommittedFileFromTheIndexAndTheWorkTree) {
    stage("a.txt", "a\n");
    stage("b.txt", "b\n");
    commit_index();

    EXPECT_EQ(rm({"a.txt"}), 0);
    EXPECT_EQ(out, "rm 'a.txt'\n");
    EXPECT_FALSE(exists("a.txt"));
    EXPECT_TRUE(exists("b.txt"));
    EXPECT_TRUE((indexed() == std::vector<std::string>{"b.txt"}));
    EXPECT_FALSE(exists(".git/index.lock"));
}

TEST_F(RmTest, BeforeTheFirstCommitEverythingIsStaged) {
    stage("a.txt", "a\n");

    EXPECT_EQ(rm({"a.txt"}), 1);
    EXPECT_TRUE(said("the following file has changes staged in the index:\n    a.txt\n"));
    EXPECT_TRUE(said("(use --cached to keep the file, or -f to force removal)"));
    EXPECT_TRUE(exists("a.txt"));
    EXPECT_TRUE((indexed() == std::vector<std::string>{"a.txt"}));

    // --cached only touches the index: fine, nothing is lost
    EXPECT_EQ(rm({"--cached", "a.txt"}), 0);
    EXPECT_TRUE(exists("a.txt"));
    EXPECT_EQ(indexed().size(), 0u);

    // -f does not ask questions
    stage_existing("a.txt");
    EXPECT_EQ(rm({"-f", "a.txt"}), 0);
    EXPECT_FALSE(exists("a.txt"));
    EXPECT_EQ(indexed().size(), 0u);
}

TEST_F(RmTest, LocalModificationsAreRefused) {
    stage("a.txt", "one\n");
    commit_index();
    write_text(root / "a.txt", "two\n");

    EXPECT_EQ(rm({"a.txt"}), 1);
    EXPECT_TRUE(said("the following file has local modifications:\n    a.txt\n"));
    EXPECT_TRUE(exists("a.txt"));
    EXPECT_EQ(indexed().size(), 1u);
    EXPECT_EQ(out, "");

    // the index entry is what was committed, so letting go of it loses nothing
    EXPECT_EQ(rm({"--cached", "a.txt"}), 0);
    EXPECT_EQ(read_text("a.txt"), "two\n");
    EXPECT_EQ(indexed().size(), 0u);
}

TEST_F(RmTest, ForceRemovesAModifiedFile) {
    stage("a.txt", "one\n");
    commit_index();
    write_text(root / "a.txt", "two\n");

    EXPECT_EQ(rm({"-f", "a.txt"}), 0);
    EXPECT_FALSE(exists("a.txt"));
    EXPECT_EQ(indexed().size(), 0u);
}

TEST_F(RmTest, StagedChanges) {
    stage("a.txt", "one\n");
    commit_index();
    stage("a.txt", "two\n");        // changed and staged: the file matches the index, the index differs from HEAD

    EXPECT_EQ(rm({"a.txt"}), 1);
    EXPECT_TRUE(said("changes staged in the index"));
    EXPECT_TRUE(exists("a.txt"));

    // --cached only refuses when neither the file nor HEAD has the staged content: here the file does
    EXPECT_EQ(rm({"--cached", "a.txt"}), 0);
    EXPECT_TRUE(exists("a.txt"));
}

TEST_F(RmTest, StagedAndModifiedAgainIsRefusedEvenWithCached) {
    stage("a.txt", "one\n");
    commit_index();
    stage("a.txt", "two\n");
    write_text(root / "a.txt", "three\n");

    EXPECT_EQ(rm({"a.txt"}), 1);
    EXPECT_TRUE(said("the following file has staged content different from both the\nfile and the HEAD:\n    a.txt\n"));
    EXPECT_TRUE(said("(use -f to force removal)"));

    EXPECT_EQ(rm({"--cached", "a.txt"}), 1);
    EXPECT_TRUE(said("staged content different from both"));
    EXPECT_EQ(indexed().size(), 1u);

    EXPECT_EQ(rm({"-f", "a.txt"}), 0);
    EXPECT_FALSE(exists("a.txt"));
}

TEST_F(RmTest, SeveralFilesAreAllListedInTheError) {
    stage("a.txt", "a\n");
    stage("b.txt", "b\n");
    EXPECT_EQ(rm({"a.txt", "b.txt"}), 1);
    EXPECT_TRUE(said("the following files have changes staged in the index:\n    a.txt\n    b.txt\n"));
}

TEST_F(RmTest, AModeChangeCountsAsALocalModification) {
    stage("run.sh", "#!/bin/sh\n");
    commit_index();
    std::filesystem::permissions(root / "run.sh", std::filesystem::perms::owner_exec, std::filesystem::perm_options::add);
    // the index says 100644, the file is executable now
    EXPECT_EQ(rm({"run.sh"}), 1);
    EXPECT_TRUE(said("local modifications"));
}

TEST_F(RmTest, ADirectoryNeedsDashR) {
    stage("sub/a.txt", "a\n");
    stage("sub/deep/b.txt", "b\n");
    stage("top.txt", "t\n");
    commit_index();

    EXPECT_EQ(rm({"sub"}), 128);
    EXPECT_EQ(err, "fatal: not removing 'sub' recursively without -r\n");
    EXPECT_EQ(rm({"sub/"}), 128);
    EXPECT_EQ(err, "fatal: not removing 'sub/' recursively without -r\n");
    EXPECT_EQ(rm({"."}), 128);
    EXPECT_EQ(err, "fatal: not removing '.' recursively without -r\n");
    EXPECT_EQ(indexed().size(), 3u);
    EXPECT_TRUE(exists("sub/a.txt"));

    EXPECT_EQ(rm({"-r", "sub"}), 0);
    EXPECT_EQ(out, "rm 'sub/a.txt'\nrm 'sub/deep/b.txt'\n");
    EXPECT_FALSE(exists("sub"));                // the directories that became empty went too
    EXPECT_TRUE(exists("top.txt"));
    EXPECT_TRUE((indexed() == std::vector<std::string>{"top.txt"}));
}

TEST_F(RmTest, DirectoriesThatStillHoldSomethingStay) {
    stage("sub/a.txt", "a\n");
    stage("sub/b.txt", "b\n");
    stage("x/y/z.txt", "z\n");
    commit_index();
    write_text(root / "x" / "untracked.txt", "u\n");

    EXPECT_EQ(rm({"sub/a.txt", "x/y/z.txt"}), 0);
    EXPECT_TRUE(exists("sub/b.txt"));           // sub still has b.txt
    EXPECT_FALSE(exists("x/y"));                // y went with z.txt ...
    EXPECT_TRUE(exists("x/untracked.txt"));     // ... but x holds something else
}

TEST_F(RmTest, AGlobNeedsNoDashR) {
    stage("a.txt", "a\n");
    stage("b.txt", "b\n");
    stage("c.cc", "c\n");
    commit_index();

    EXPECT_EQ(rm({"*.txt"}), 0);
    EXPECT_EQ(out, "rm 'a.txt'\nrm 'b.txt'\n");
    EXPECT_TRUE((indexed() == std::vector<std::string>{"c.cc"}));
}

TEST_F(RmTest, APathspecThatMatchesNothing) {
    stage("a.txt", "a\n");
    commit_index();

    EXPECT_EQ(rm({"nope.txt"}), 128);
    EXPECT_EQ(err, "fatal: pathspec 'nope.txt' did not match any files\n");
    // one that does match does not save the one that does not
    EXPECT_EQ(rm({"a.txt", "nope.txt"}), 128);
    EXPECT_TRUE(exists("a.txt"));

    EXPECT_EQ(rm({"--ignore-unmatch", "nope.txt"}), 0);
    EXPECT_EQ(out, "");
    EXPECT_EQ(rm({"--ignore-unmatch", "a.txt", "nope.txt"}), 0);
    EXPECT_FALSE(exists("a.txt"));
}

TEST_F(RmTest, DryRunChangesNothing) {
    stage("a.txt", "a\n");
    commit_index();

    EXPECT_EQ(rm({"-n", "a.txt"}), 0);
    EXPECT_EQ(out, "rm 'a.txt'\n");
    EXPECT_TRUE(exists("a.txt"));
    EXPECT_EQ(indexed().size(), 1u);

    // and the checks still run
    write_text(root / "a.txt", "changed\n");
    EXPECT_EQ(rm({"--dry-run", "a.txt"}), 1);
}

TEST_F(RmTest, QuietPrintsNothing) {
    stage("a.txt", "a\n");
    commit_index();
    EXPECT_EQ(rm({"-q", "a.txt"}), 0);
    EXPECT_EQ(out, "");
    EXPECT_FALSE(exists("a.txt"));
}

TEST_F(RmTest, FlagsCanBeBundled) {
    stage("sub/a.txt", "a\n");
    commit_index();
    write_text(root / "sub" / "a.txt", "changed\n");
    EXPECT_EQ(rm({"-rf", "sub"}), 0);
    EXPECT_FALSE(exists("sub"));
}

TEST_F(RmTest, NoPathspecIsFatal) {
    EXPECT_EQ(rm({}), 128);
    EXPECT_EQ(err, "fatal: No pathspec was given. Which files should I remove?\n");
    EXPECT_EQ(rm({"-f"}), 128);
}

TEST_F(RmTest, TheDirectoryYouAreStandingInIsNotRemoved) {
    stage("sub/c.txt", "c\n");
    stage("sub/deep/d.txt", "d\n");
    commit_index();

    // typed inside sub/: everything below goes, sub/ itself stays (git leaves it too)
    EXPECT_EQ(rm({"-r", "."}, "sub/"), 0);
    EXPECT_FALSE(exists("sub/c.txt"));
    EXPECT_FALSE(exists("sub/deep"));
    EXPECT_TRUE(std::filesystem::is_directory("sub"));
}

TEST_F(RmTest, UnknownOptionIsRejected) {
    stage("a.txt", "a\n");
    EXPECT_EQ(rm({"--bogus", "a.txt"}), 129);
    EXPECT_TRUE(said("unknown option '--bogus'"));
    EXPECT_EQ(rm({"-x", "a.txt"}), 129);
    EXPECT_TRUE(exists("a.txt"));
}

TEST_F(RmTest, DashDashEndsTheOptions) {
    stage("-f", "named like a flag\n");
    commit_index();
    EXPECT_EQ(rm({"--", "-f"}), 0);
    EXPECT_FALSE(exists("-f"));
}

TEST_F(RmTest, AFileThatIsAlreadyGoneIsStillTakenOutOfTheIndex) {
    stage("a.txt", "a\n");
    commit_index();
    std::filesystem::remove(root / "a.txt");

    EXPECT_EQ(rm({"a.txt"}), 0);
    EXPECT_EQ(out, "rm 'a.txt'\n");
    EXPECT_EQ(indexed().size(), 0u);
}

TEST_F(RmTest, ASymlinkIsRemovedItselfNotWhatItPointsAt) {
    stage("target.txt", "t\n");
    std::filesystem::create_symlink("target.txt", root / "link");
    stage_existing("link");
    commit_index();

    EXPECT_EQ(rm({"link"}), 0);
    EXPECT_FALSE(exists("link"));
    EXPECT_TRUE(exists("target.txt"));
}

TEST_F(RmTest, ADanglingSymlinkCanBeRemoved) {
    std::filesystem::create_symlink("nowhere", root / "dangling");
    stage_existing("dangling");
    commit_index();

    EXPECT_EQ(rm({"dangling"}), 0);
    EXPECT_FALSE(exists("dangling"));
    EXPECT_EQ(indexed().size(), 0u);
}

TEST_F(RmTest, ARetargetedSymlinkIsALocalModification) {
    std::filesystem::create_symlink("one", root / "link");
    stage_existing("link");
    commit_index();
    std::filesystem::remove(root / "link");
    std::filesystem::create_symlink("two", root / "link");

    EXPECT_EQ(rm({"link"}), 1);
    EXPECT_TRUE(said("local modifications"));
}

TEST_F(RmTest, PathspecsAreRelativeToWhereTheUserIs) {
    stage("sub/c.txt", "c\n");
    stage("top.txt", "t\n");
    commit_index();

    // the process sits at the root, `prefix` says the user typed this inside sub/
    EXPECT_EQ(rm({"c.txt"}, "sub/"), 0);
    EXPECT_EQ(out, "rm 'sub/c.txt'\n");           // reported the way the index knows it, from the root
    EXPECT_FALSE(exists("sub/c.txt"));
    EXPECT_TRUE(exists("top.txt"));
}

TEST_F(RmTest, AParentPathspecFromASubdirectory) {
    stage("sub/c.txt", "c\n");
    stage("top.txt", "t\n");
    commit_index();
    EXPECT_EQ(rm({"../top.txt"}, "sub/"), 0);
    EXPECT_EQ(out, "rm 'top.txt'\n");
    EXPECT_FALSE(exists("top.txt"));
    EXPECT_TRUE(exists("sub/c.txt"));
}

TEST_F(RmTest, OutsideTheWorkTreeIsRefused) {
    stage("a.txt", "a\n");
    commit_index();
    EXPECT_EQ(rm({"../x"}), 128);
    EXPECT_TRUE(said("is outside repository"));
    EXPECT_EQ(rm({(root.parent_path() / "x").string()}), 128);
    EXPECT_TRUE(exists("a.txt"));
}

TEST_F(RmTest, AnAbsolutePathInsideTheWorkTreeWorks) {
    stage("a.txt", "a\n");
    commit_index();
    EXPECT_EQ(rm({(root / "a.txt").string()}), 0);
    EXPECT_EQ(out, "rm 'a.txt'\n");
}

TEST_F(RmTest, TheIndexIsStillValidAfterwards) {
    for (const char* name : {"d/1.txt", "d/2.txt", "a.txt", "b.txt", "e/x/y.txt"})
        stage(name, std::string(name) + "\n");
    commit_index();
    EXPECT_EQ(rm({"b.txt", "d/1.txt"}), 0);

    CacheDir cache(manager, repo);
    ASSERT_TRUE(cache.read_index());        // checksum, order and sizes all hold up
    EXPECT_TRUE((indexed() == std::vector<std::string>{"a.txt", "d/2.txt", "e/x/y.txt"}));
    EXPECT_FALSE(exists(".git/index.lock"));
}

TEST_F(RmTest, RemovingTheLastFileLeavesAnEmptyButValidIndex) {
    stage("a.txt", "a\n");
    commit_index();
    EXPECT_EQ(rm({"a.txt"}), 0);
    EXPECT_EQ(indexed().size(), 0u);
    EXPECT_TRUE(exists(".git/index"));
}

TEST_F(RmTest, WithoutAnyIndexNothingMatches) {
    EXPECT_EQ(rm({"a.txt"}), 128);
    EXPECT_TRUE(said("did not match any files"));
}

TEST_F(RmTest, ACorruptIndexIsReported) {
    write_text(root / ".git" / "index", "this is not an index file at all, no it is not, really not");
    EXPECT_EQ(rm({"a.txt"}), 128);
    EXPECT_TRUE(said("fatal: index file corrupt"));
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv) ;
    return RUN_ALL_TESTS();
}

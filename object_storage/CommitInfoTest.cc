#include <gtest/gtest.h>
#include <string>
#include "CommitInfo.h"
#include "ObjectStore.h"
#include "core/repo/Repository.h"
#include "fs/FSManager.h"

// The commits below were made by `git commit-tree`; the ids are the ones git gave them. If we write
// the same text, we get the same id, and that is what makes the commits readable for git.
static const std::string EMPTY_TREE = "4b825dc642cb6eb9a060e54bf8d69288fbee4904";
static const std::string TREE = "4d593e935186bcc35450336864a1aad148210a14";
static const std::string ROOT_ID = "d9549d29ab42f761dd90ac760e2b0b9204ae732b";
static const std::string CHILD_ID = "122400568cb7da81dab1ed51831e9b122dc3a207";
static const std::string MERGE_ID = "cc85c1c607f6e2023fda961d9de55bb061b61b85";
static const std::string EMPTY_MESSAGE_ID = "77036b3d21803cdec953b2c6b93c90a690b52987";

static const std::string ROOT_TEXT =
    "tree 4b825dc642cb6eb9a060e54bf8d69288fbee4904\n"
    "author Ada Lovelace <ada@example.com> 1700000000 +0530\n"
    "committer Ada Lovelace <ada@example.com> 1700000000 +0530\n"
    "\n"
    "root\n";

static const std::string CHILD_TEXT =
    "tree 4d593e935186bcc35450336864a1aad148210a14\n"
    "parent d9549d29ab42f761dd90ac760e2b0b9204ae732b\n"
    "author Ada Lovelace <ada@example.com> 1700000100 -0800\n"
    "committer Grace Hopper <grace@example.org> 1700000200 +0000\n"
    "\n"
    "child\n\nbody line\n\nsecond paragraph\n";

static const std::string MERGE_TEXT =
    "tree 4d593e935186bcc35450336864a1aad148210a14\n"
    "parent d9549d29ab42f761dd90ac760e2b0b9204ae732b\n"
    "parent 122400568cb7da81dab1ed51831e9b122dc3a207\n"
    "author Ada Lovelace <ada@example.com> 1700000100 -0800\n"
    "committer Grace Hopper <grace@example.org> 1700000200 +0000\n"
    "\n"
    "merge\n";

static std::optional<CommitInfo> parse(const std::string& text) {
    return CommitInfo::parse(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
}

class CommitInfoTest : public ::testing::Test {
protected:
    FS::FSManager manager;
    Repo::Repository& repo = Repo::Repository::getInstance();
    ObjectStore store{manager, repo};

    std::filesystem::path root;

    void SetUp() override {
        root = std::filesystem::temp_directory_path() / "COMMIT_INFO_TEST";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / ".git" / "objects");
        repo.setRoot(root);
    }

    void TearDown() override {
        std::filesystem::remove_all(root);
    }

    // the id the text gets as a commit
    std::string id_of(const std::string& text) {
        std::vector<uint8_t> bytes(text.begin(), text.end());
        return store.hash_object(Object::type::OBJECT_COMMIT, bytes).value();
    }
};

TEST_F(CommitInfoTest, TheRootCommitIsWhatGitMade) {
    CommitInfo commit;
    commit.tree = EMPTY_TREE;
    commit.author = Signature{"Ada Lovelace", "ada@example.com", 1700000000, "+0530"};
    commit.committer = commit.author;
    commit.message = "root\n";

    EXPECT_EQ(commit.serialize(), ROOT_TEXT);
    EXPECT_EQ(id_of(commit.serialize()), ROOT_ID);
}

TEST_F(CommitInfoTest, ACommitWithAParentAndABody) {
    CommitInfo commit;
    commit.tree = TREE;
    commit.parents = {ROOT_ID};
    commit.author = Signature{"Ada Lovelace", "ada@example.com", 1700000100, "-0800"};
    commit.committer = Signature{"Grace Hopper", "grace@example.org", 1700000200, "+0000"};
    commit.message = "child\n\nbody line\n\nsecond paragraph\n";

    EXPECT_EQ(commit.serialize(), CHILD_TEXT);
    EXPECT_EQ(id_of(commit.serialize()), CHILD_ID);
}

TEST_F(CommitInfoTest, AMergeHasTwoParents) {
    CommitInfo commit;
    commit.tree = TREE;
    commit.parents = {ROOT_ID, CHILD_ID};
    commit.author = Signature{"Ada Lovelace", "ada@example.com", 1700000100, "-0800"};
    commit.committer = Signature{"Grace Hopper", "grace@example.org", 1700000200, "+0000"};
    commit.message = "merge\n";

    EXPECT_EQ(commit.serialize(), MERGE_TEXT);
    EXPECT_EQ(id_of(commit.serialize()), MERGE_ID);
}

TEST_F(CommitInfoTest, AnEmptyMessageEndsAfterTheBlankLine) {
    CommitInfo commit;
    commit.tree = EMPTY_TREE;
    commit.author = Signature{"Ada Lovelace", "ada@example.com", 1700000100, "-0800"};
    commit.committer = Signature{"Grace Hopper", "grace@example.org", 1700000200, "+0000"};
    EXPECT_EQ(id_of(commit.serialize()), EMPTY_MESSAGE_ID);
}

TEST_F(CommitInfoTest, ReadsWhatGitWrote) {
    auto root = parse(ROOT_TEXT);
    ASSERT_TRUE(root.has_value());
    EXPECT_EQ(root->tree, EMPTY_TREE);
    EXPECT_TRUE(root->parents.empty());
    EXPECT_EQ(root->author.name, "Ada Lovelace");
    EXPECT_EQ(root->author.email, "ada@example.com");
    EXPECT_EQ(root->author.when, 1700000000);
    EXPECT_EQ(root->author.tz, "+0530");
    EXPECT_EQ(root->message, "root\n");

    auto child = parse(CHILD_TEXT);
    ASSERT_TRUE(child.has_value());
    EXPECT_EQ(child->parents, std::vector<std::string>{ROOT_ID});
    EXPECT_EQ(child->author.tz, "-0800");
    EXPECT_EQ(child->committer.name, "Grace Hopper");
    EXPECT_EQ(child->committer.email, "grace@example.org");
    EXPECT_EQ(child->message, "child\n\nbody line\n\nsecond paragraph\n");

    auto merge = parse(MERGE_TEXT);
    ASSERT_TRUE(merge.has_value());
    EXPECT_EQ(merge->parents, (std::vector<std::string>{ROOT_ID, CHILD_ID}));
}

TEST_F(CommitInfoTest, WhatIsReadCanBeWrittenAgain) {
    for (const std::string& text : std::vector<std::string>{ROOT_TEXT, CHILD_TEXT, MERGE_TEXT}) {
        auto commit = parse(text);
        ASSERT_TRUE(commit.has_value());
        EXPECT_EQ(commit->serialize(), text);
    }
}

TEST_F(CommitInfoTest, ACommitWithoutMessage) {
    auto commit = parse("tree " + EMPTY_TREE + "\nauthor A <a@b.c> 1 +0000\ncommitter A <a@b.c> 1 +0000\n\n");
    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(commit->message, "");

    // no blank line at all: still a commit, still no message
    commit = parse("tree " + EMPTY_TREE + "\nauthor A <a@b.c> 1 +0000\ncommitter A <a@b.c> 1 +0000\n");
    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(commit->message, "");
}

TEST_F(CommitInfoTest, TheMessageIsKeptAsItIs) {
    std::string head = "tree " + EMPTY_TREE + "\nauthor A <a@b.c> 1 +0000\ncommitter A <a@b.c> 1 +0000\n\n";
    for (const std::string& message : std::vector<std::string>{"no newline at the end", "two\n\nblank lines\n\n\n", "tree " + EMPTY_TREE + "\nlooks like a header\n", "  indented\n\ttab\n", "\n"}) {
        auto commit = parse(head + message);
        ASSERT_TRUE(commit.has_value());
        EXPECT_EQ(commit->message, message);
        EXPECT_EQ(commit->tree, EMPTY_TREE);
    }
}

TEST_F(CommitInfoTest, HeadersWeDoNotKnowAreSkipped) {
    auto commit = parse("tree " + EMPTY_TREE + "\nauthor A <a@b.c> 1 +0000\ncommitter A <a@b.c> 1 +0000\n"
                        "encoding ISO-8859-1\ngpgsig -----BEGIN PGP SIGNATURE-----\n \n abc\n -----END PGP SIGNATURE-----\n\nsigned\n");
    ASSERT_TRUE(commit.has_value());
    EXPECT_EQ(commit->message, "signed\n");
    EXPECT_EQ(commit->author.name, "A");
}

TEST_F(CommitInfoTest, NotACommit) {
    std::string tree = "tree " + EMPTY_TREE + "\n";
    std::string who = "author A <a@b.c> 1 +0000\ncommitter A <a@b.c> 1 +0000\n";
    for (const std::string& text : std::vector<std::string>{
             std::string(), "hello\n", who + "\nmsg\n", tree + "\nmsg\n", tree + "author A <a@b.c> 1 +0000\n\nmsg\n",
             tree + "committer A <a@b.c> 1 +0000\n\nmsg\n", "tree zzz\n" + who + "\nmsg\n", "tree " + EMPTY_TREE.substr(1) + "\n" + who,
             tree + "parent nothex\n" + who, tree + "author nobody 1 +0000\ncommitter A <a@b.c> 1 +0000\n",
             tree + "author A <a@b.c> x +0000\ncommitter A <a@b.c> 1 +0000\n", tree + "author A <a@b.c> 1 +00\ncommitter A <a@b.c> 1 +0000\n",
             tree + "author A <a@b.c> 1\ncommitter A <a@b.c> 1 +0000\n"}) {
        EXPECT_FALSE(parse(text).has_value()) << text;
    }
}

TEST_F(CommitInfoTest, ASignatureRoundTrip) {
    auto sig = Signature::parse("Ada Lovelace <ada@example.com> 1700000000 +0530");
    ASSERT_TRUE(sig.has_value());
    EXPECT_EQ(sig->to_string(), "Ada Lovelace <ada@example.com> 1700000000 +0530");

    // an empty name, an empty address and odd characters
    sig = Signature::parse("<a@b.c> 1 +0000");
    ASSERT_TRUE(sig.has_value());
    EXPECT_EQ(sig->name, "");
    sig = Signature::parse("A <> 1 -0000");
    ASSERT_TRUE(sig.has_value());
    EXPECT_EQ(sig->email, "");
    EXPECT_EQ(sig->tz, "-0000");
    sig = Signature::parse("Ren\xc3\xa9" "e (the \"great\") <r@b.c> 5 +0100");
    ASSERT_TRUE(sig.has_value());
    EXPECT_EQ(sig->name, "Ren\xc3\xa9" "e (the \"great\")");
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

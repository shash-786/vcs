#include <gtest/gtest.h>
#include "Pathspec.h"

using Pathspec::Match ;

TEST(PathspecMatch, EmptySpecIsTheWholeTree) {
    EXPECT_TRUE(Pathspec::match("", "src/main.cc") == Match::Recursive) ;
}

TEST(PathspecMatch, Exact) {
    EXPECT_TRUE(Pathspec::match("src/main.cc", "src/main.cc") == Match::Exact) ;
}

TEST(PathspecMatch, DirectoryPrefix) {
    EXPECT_TRUE(Pathspec::match("src", "src/main.cc") == Match::Recursive) ;
    EXPECT_TRUE(Pathspec::match("src/", "src/main.cc") == Match::Recursive) ;
}

TEST(PathspecMatch, PrefixThatIsNotADirectoryDoesNotMatch) {
    EXPECT_TRUE(Pathspec::match("src", "src_backup/a.cc") == Match::None) ;
    EXPECT_TRUE(Pathspec::match("src/main", "src/main.cc") == Match::None) ;
}

TEST(PathspecMatch, Glob) {
    EXPECT_TRUE(Pathspec::match("*.cc", "main.cc") == Match::Fnmatch) ;
    EXPECT_TRUE(Pathspec::match("*.cc", "src/main.cc") == Match::Fnmatch) ;    // like git: '*' also crosses '/'
    EXPECT_TRUE(Pathspec::match("*.h", "main.cc") == Match::None) ;
}

TEST(PathspecResolve, RelativeToThePrefix) {
    EXPECT_EQ(Pathspec::resolve("src/", "", "main.cc").value(), "src/main.cc") ;
    EXPECT_EQ(Pathspec::resolve("", "", "main.cc").value(), "main.cc") ;
}

TEST(PathspecResolve, ParentDirectories) {
    EXPECT_EQ(Pathspec::resolve("src/api/", "", "../main.cc").value(), "src/main.cc") ;
    EXPECT_EQ(Pathspec::resolve("a/b/", "", "../../x").value(), "x") ;
    EXPECT_EQ(Pathspec::resolve("src/api/", "", "..").value(), "src/") ;
}

TEST(PathspecResolve, DotNamesADirectory) {
    EXPECT_EQ(Pathspec::resolve("src/", "", ".").value(), "src/") ;
    EXPECT_EQ(Pathspec::resolve("", "", ".").value(), "") ;
    EXPECT_EQ(Pathspec::resolve("src/", "", "./").value(), "src/") ;
}

TEST(PathspecResolve, NamesThatStartWithADotAreJustNames) {
    EXPECT_EQ(Pathspec::resolve("", "", ".gitignore").value(), ".gitignore") ;
    EXPECT_EQ(Pathspec::resolve("src/", "", "./.env").value(), "src/.env") ;
    EXPECT_EQ(Pathspec::resolve("", "", "..foo").value(), "..foo") ;
    EXPECT_EQ(Pathspec::resolve("", "", ".hidden/file").value(), ".hidden/file") ;
}

TEST(PathspecResolve, DotsInTheMiddleAreFolded) {
    EXPECT_EQ(Pathspec::resolve("", "", "a/../b").value(), "b") ;
    EXPECT_EQ(Pathspec::resolve("", "", "a/./b").value(), "a/b") ;
    EXPECT_EQ(Pathspec::resolve("", "", "a//b").value(), "a/b") ;
}

TEST(PathspecResolve, TrailingSlashIsKept) {
    EXPECT_EQ(Pathspec::resolve("", "", "sub/").value(), "sub/") ;
    EXPECT_EQ(Pathspec::resolve("src/", "", "sub/").value(), "src/sub/") ;
}

TEST(PathspecResolve, EscapingTheWorkTreeIsRefused) {
    EXPECT_FALSE(Pathspec::resolve("", "", "../x").has_value()) ;
    EXPECT_FALSE(Pathspec::resolve("a/", "", "../../x").has_value()) ;
    EXPECT_FALSE(Pathspec::resolve("", "", "a/../../x").has_value()) ;
    EXPECT_FALSE(Pathspec::resolve("", "", "..").has_value()) ;
}

TEST(PathspecResolve, AbsolutePaths) {
    EXPECT_EQ(Pathspec::resolve("src/", "/repo", "/repo/a/b.txt").value(), "a/b.txt") ;
    EXPECT_EQ(Pathspec::resolve("", "/repo", "/repo").value(), "") ;
    EXPECT_EQ(Pathspec::resolve("", "/repo", "/repo/").value(), "") ;
    EXPECT_FALSE(Pathspec::resolve("", "/repo", "/other/x").has_value()) ;
    EXPECT_FALSE(Pathspec::resolve("", "/repo", "/repository/x").has_value()) ;     // a sibling that starts the same
    EXPECT_FALSE(Pathspec::resolve("", "/repo", "/repo/../x").has_value()) ;
    EXPECT_FALSE(Pathspec::resolve("", "", "/repo/x").has_value()) ;                 // root unknown
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv) ;
    return RUN_ALL_TESTS();
}

#include <gtest/gtest.h>
#include <cstdlib>
#include <fstream>
#include "Config.h"

// Every test has a home directory of its own
class ConfigTest : public ::testing::Test {
protected:
    std::filesystem::path root, home, git_dir;
    std::string old_home;
    bool had_home = false;

    void SetUp() override {
        if (const char* value = std::getenv("HOME")) {
            had_home = true;
            old_home = value;
            std::cout << old_home << std::endl ;
        }
        root = std::filesystem::temp_directory_path() / "CONFIG_TEST";
        std::filesystem::remove_all(root);
        home = root / "home";
        git_dir = root / "repo" / ".git";
        std::filesystem::create_directories(home);
        std::filesystem::create_directories(git_dir);
        setenv("HOME", home.c_str(), 1);
    }

    void TearDown() override {
        if (had_home)
            setenv("HOME", old_home.c_str(), 1);
        else
            unsetenv("HOME");
        std::filesystem::remove_all(root);
    }

    void write(const std::filesystem::path& file, const std::string& content) {
        std::ofstream(file, std::ios::binary) << content;
    }

    // the file in the home directory says `content`
    void load(const std::string& content) {
        write(home / ".gitconfig", content);
        ASSERT_TRUE(Configuration::LoadGlobalConfig());
    }
};

TEST_F(ConfigTest, NoFileIsNoName) {
    EXPECT_TRUE(Configuration::LoadGlobalConfig());
    EXPECT_EQ(Configuration::get_git_name(), "");
    EXPECT_EQ(Configuration::get_git_email(), "");
}

TEST_F(ConfigTest, NameAndEmail) {
    load("[user]\n\tname = Shashank Salian\n\temail = ssalian69@gmail.com\n");
    EXPECT_EQ(Configuration::get_git_name(), "Shashank Salian");
    EXPECT_EQ(Configuration::get_git_email(), "ssalian69@gmail.com");
}

TEST_F(ConfigTest, QuotesCommentsAndSpaces) {
    load("[user]\n\tname = \"Shashank Salian\"\n\temail = shashanksalian@google.com ; the work one\n");
    EXPECT_EQ(Configuration::get_git_name(), "Shashank Salian");
    EXPECT_EQ(Configuration::get_git_email(), "shashanksalian@google.com");

    load("[user]\n\tname =   Shashank    Salian   # not the whole line\n\temail=shashank.salian@swiggy.in\n");
    EXPECT_EQ(Configuration::get_git_name(), "Shashank    Salian");
    EXPECT_EQ(Configuration::get_git_email(), "shashank.salian@swiggy.in");

    // inside quotes a # is just a character
    load("[user]\n\tname = \"Shashank # Salian\"\n");
    EXPECT_EQ(Configuration::get_git_name(), "Shashank # Salian");
}

TEST_F(ConfigTest, SectionsAndKeysIgnoreCase) {
    load("[USER]\n\tNAME = Shashank\n\tEmail = a@b.c\n");
    EXPECT_EQ(Configuration::get_git_name(), "Shashank");
    EXPECT_EQ(Configuration::get_git_email(), "a@b.c");
}

TEST_F(ConfigTest, TheLastValueWins) {
    load("[user]\n\tname = First\n\temail = a@b.c\n[core]\n\tbare = false\n[user]\n\tname = Second\n");
    EXPECT_EQ(Configuration::get_git_name(), "Second");
    EXPECT_EQ(Configuration::get_git_email(), "a@b.c");
}

TEST_F(ConfigTest, OtherSectionsAreNotTheUser) {
    load("[core]\n\tname = Not Me\n[user \"work\"]\n\tname = Work\n\temail = w@b.c\n[user]\n\tname = Shashank\n\temail = shashanksalian@google.com\n");
    EXPECT_EQ(Configuration::get_git_name(), "Shashank");
    EXPECT_EQ(Configuration::get_git_email(), "shashanksalian@google.com");

    load("[user \"work\"]\n\tname = Work\n[alias]\n\tname = x\n");
    EXPECT_EQ(Configuration::get_git_name(), "");
}

TEST_F(ConfigTest, LinesThatMakeNoSenseAreSkipped) {
    load("# a comment\n; another\n\n[user]\n\tname = Shashank\n\tthis is not valid\n\tname_without_value\n\temail = a@b.c\n");
    EXPECT_EQ(Configuration::get_git_name(), "Shashank");
    EXPECT_EQ(Configuration::get_git_email(), "a@b.c");
}

TEST_F(ConfigTest, AFileWithWindowsLineEndings) {
    load("[user]\r\n\tname = Shashank\r\n\temail = a@b.c\r\n");
    EXPECT_EQ(Configuration::get_git_name(), "Shashank");
    EXPECT_EQ(Configuration::get_git_email(), "a@b.c");
}

TEST_F(ConfigTest, TheRepositoryOverridesTheUser) {
    load("[user]\n\tname = Global\n\temail = g@b.c\n");
    write(git_dir / "config", "[core]\n\tbare = false\n[user]\n\tname = Local\n");
    Configuration::LoadRepoConfig(git_dir);
    EXPECT_EQ(Configuration::get_git_name(), "Local");
    EXPECT_EQ(Configuration::get_git_email(), "g@b.c");             // not set there: still the user's
}

TEST_F(ConfigTest, ARepositoryWithoutConfigChangesNothing) {
    load("[user]\n\tname = Global\n\temail = g@b.c\n");
    Configuration::LoadRepoConfig(git_dir);
    EXPECT_EQ(Configuration::get_git_name(), "Global");
}

TEST_F(ConfigTest, LoadingAgainStartsOver) {
    load("[user]\n\tname = Shashank\n\temail = a@b.c\n");
    std::filesystem::remove(home / ".gitconfig");
    ASSERT_TRUE(Configuration::LoadGlobalConfig());
    EXPECT_EQ(Configuration::get_git_name(), "");
}

// TEST_F(ConfigTest, CheckActualGlobalConfig) {
//     unsetenv("HOME");
//     setenv("HOME", "/Users/redacted", 0) ;
//     EXPECT_TRUE(Configuration::LoadGlobalConfig());
//     EXPECT_EQ(Configuration::get_git_name(), "redacted-xxx");
// }

TEST_F(ConfigTest, NoHomeIsNoConfig) {
    unsetenv("HOME");
    EXPECT_TRUE(Configuration::LoadGlobalConfig());
    EXPECT_EQ(Configuration::get_git_name(), "");
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

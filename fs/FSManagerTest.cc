#include <gtest/gtest.h>
#include "FSManager.h"
#include <fstream>

const std::filesystem::path TEMP_PATH = std::filesystem::temp_directory_path() / "FS_TEST" ;
const std::string SAMPLE = "Hello Git! This sample string for FS Operations" ;

class FSManagerTestFixture : public ::testing::Test {
    protected:

    void SetUp() override {
        try {
            if (std::filesystem::create_directory(TEMP_PATH)) {
                std::cout << "Directory '" << TEMP_PATH << "' created successfully." << std::endl;
            } else {
                std::cout << "Directory '" << TEMP_PATH << "' already exists or could not be created." << std::endl;
            }
        } catch (const std::filesystem::filesystem_error& e) {
            throw std::runtime_error("Filesystem error") ;
        }

        std::filesystem::path filepath = TEMP_PATH / "sample.txt" ;
        std::ofstream fstream(filepath) ;
        if (fstream.is_open()) {
            fstream << SAMPLE ;
            fstream.close() ;
        } else {
            throw std::runtime_error("FileStream error") ;
        }
    }

    void TearDown() override {
        std::filesystem::remove_all(TEMP_PATH) ;
    }
};

TEST_F(FSManagerTestFixture, ReadTest) {
    FS::FSManager m ;
    auto result = m.readFile(TEMP_PATH/"sample.txt") ;
    ASSERT_TRUE(result.success()) ;
    std::vector<uint8_t> bytes = result.value() ;
    EXPECT_EQ(SAMPLE, std::string(bytes.begin(), bytes.end()) ) ;
}

TEST_F(FSManagerTestFixture, FileStatTest) {
    FS::FSManager m ;
    auto result = m.getFilesize(TEMP_PATH/"sample.txt") ;
    ASSERT_TRUE(result.success()) ;
    auto ans = m.lastModified(TEMP_PATH/"sample.txt") ;
    ASSERT_TRUE(ans.success()) ;
}

TEST_F(FSManagerTestFixture, WriteRemoveTest) {
    FS::FSManager m ;
    const std::string FILENAME = "test.txt" ;
    std::vector<uint8_t> bytes(SAMPLE.begin(), SAMPLE.end()) ;

    int result = m.writeFile(TEMP_PATH, FILENAME, bytes) ;
    EXPECT_EQ(result, 1) << "Write File has failed";
    
    result = m.removeFile(TEMP_PATH/FILENAME) ;
    EXPECT_EQ(result, 1) << "Remove File Failure";
}

TEST_F(FSManagerTestFixture, DirectoryTest) {
    FS::FSManager m ;
    std::string DIR = "SAMPLE_DIR" ;
    bool result = m.createDirectory(TEMP_PATH, DIR) ;
    ASSERT_TRUE(result) ;
    result = m.isPresent(TEMP_PATH/DIR) ;
    EXPECT_TRUE(result) ;
    result = m.removeDirectory(TEMP_PATH/DIR) ;
    ASSERT_TRUE(result) ;
}


TEST_F(FSManagerTestFixture, RenameTest) {
    FS::FSManager m ;
    std::vector<uint8_t> bytes(SAMPLE.begin(), SAMPLE.end()) ;
    ASSERT_TRUE(m.writeFile(TEMP_PATH, "before.txt", bytes)) ;

    EXPECT_TRUE(m.renameFile(TEMP_PATH/"before.txt", TEMP_PATH/"after.txt")) ;
    EXPECT_FALSE(m.isPresent(TEMP_PATH/"before.txt")) ;
    EXPECT_TRUE(m.isPresent(TEMP_PATH/"after.txt")) ;

    // renaming over a file that is there replaces it: this is how the index gets written
    ASSERT_TRUE(m.writeFile(TEMP_PATH, "other.txt", std::vector<uint8_t>{'x'})) ;
    EXPECT_TRUE(m.renameFile(TEMP_PATH/"other.txt", TEMP_PATH/"after.txt")) ;
    auto result = m.readFile(TEMP_PATH/"after.txt") ;
    ASSERT_TRUE(result.success()) ;
    EXPECT_EQ(result.value().size(), 1u) ;

    // a file that is not there cannot be renamed
    EXPECT_FALSE(m.renameFile(TEMP_PATH/"missing.txt", TEMP_PATH/"nowhere.txt")) ;
}

TEST_F(FSManagerTestFixture, RemoveSymlinkTest) {
    FS::FSManager m ;
    // a symlink goes itself, whatever it points at
    std::filesystem::create_symlink("sample.txt", TEMP_PATH/"link_to_file") ;
    std::filesystem::create_symlink("does_not_exist", TEMP_PATH/"dangling") ;
    std::filesystem::create_directory(TEMP_PATH/"adir") ;
    std::filesystem::create_directory_symlink("adir", TEMP_PATH/"link_to_dir") ;

    EXPECT_TRUE(m.removeFile(TEMP_PATH/"link_to_file")) ;
    EXPECT_TRUE(std::filesystem::exists(TEMP_PATH/"sample.txt")) ;      // the target is still there
    EXPECT_TRUE(m.removeFile(TEMP_PATH/"dangling")) ;
    EXPECT_TRUE(m.removeFile(TEMP_PATH/"link_to_dir")) ;
    EXPECT_TRUE(std::filesystem::is_directory(TEMP_PATH/"adir")) ;      // and so is this one

    // a real directory is not a file
    EXPECT_FALSE(m.removeFile(TEMP_PATH/"adir")) ;
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv) ;
    return RUN_ALL_TESTS() ;
}
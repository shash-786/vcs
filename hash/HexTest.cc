#include <gtest/gtest.h>
#include "Hex.h"

const std::string KNOWN_ID = "ce013625030ba8dba906f756967f9e9ca394464a" ;   // git hash-object of "hello\n"

TEST(HexTestSuite, HexToRawAndBack) {
    auto raw = Hash::hex_to_raw(KNOWN_ID) ;
    ASSERT_TRUE(raw.has_value()) ;
    EXPECT_EQ(raw->size(), 20u) ;
    EXPECT_EQ((*raw)[0], 0xce) ;
    EXPECT_EQ((*raw)[19], 0x4a) ;
    EXPECT_EQ(Hash::raw_to_hex(*raw), KNOWN_ID) ;
}

TEST(HexTestSuite, UppercaseIsAccepted) {
    auto upper = Hash::hex_to_raw("CE013625030BA8DBA906F756967F9E9CA394464A") ;
    auto lower = Hash::hex_to_raw(KNOWN_ID) ;
    ASSERT_TRUE(upper.has_value()) ;
    ASSERT_TRUE(lower.has_value()) ;
    EXPECT_TRUE(*upper == *lower) ;
}

TEST(HexTestSuite, RejectsBadInput) {
    EXPECT_FALSE(Hash::hex_to_raw("").has_value()) ;
    EXPECT_FALSE(Hash::hex_to_raw("ce01").has_value()) ;                                          // too short
    EXPECT_FALSE(Hash::hex_to_raw(KNOWN_ID + "0").has_value()) ;                                  // too long
    EXPECT_FALSE(Hash::hex_to_raw("ge013625030ba8dba906f756967f9e9ca394464a").has_value()) ;      // 'g' is not hex
    EXPECT_FALSE(Hash::hex_to_raw("ce013625030ba8dba906f756967f9e9ca394464\n").has_value()) ;     // newline
}

TEST(HexTestSuite, RawToHexIsLowercaseAndZeroPadded) {
    std::vector<uint8_t> bytes = {0x00, 0x0a, 0xff, 0x10} ;
    EXPECT_EQ(Hash::raw_to_hex(bytes), "000aff10") ;
}

int main(int argc, char *argv[]) {
    ::testing::InitGoogleTest(&argc, argv) ;
    return RUN_ALL_TESTS();
}

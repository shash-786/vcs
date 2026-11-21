#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Hash
{
    // A SHA-1 id as the 20 raw bytes. SHA1Hash::compute_hash hands out 40 hex characters, but the
    // index entries, the index checksum and the tree objects all store the raw bytes.
    using Sha1Raw = std::array<uint8_t, 20> ;

    // 40 hex digits (either case) -> the 20 raw bytes. nullopt for anything else.
    inline std::optional<Sha1Raw> hex_to_raw (std::string_view hex)
    {
        if (hex.size() != 40)
            return std::nullopt ;

        auto nibble = [] (char c) -> int {
            if (c >= '0' && c <= '9') return c - '0' ;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10 ;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10 ;
            return -1 ;
        } ;

        Sha1Raw raw ;
        for (size_t i = 0; i < raw.size(); i++) {
            int hi = nibble (hex[2 * i]), lo = nibble (hex[2 * i + 1]) ;
            if (hi < 0 || lo < 0)
                return std::nullopt ;
            raw[i] = static_cast<uint8_t> ((hi << 4) | lo) ;
        }
        return raw ;
    }

    // raw bytes -> lowercase hex digits (40 of them for a SHA-1)
    inline std::string raw_to_hex (std::span<const uint8_t> raw)
    {
        static const char digits[] = "0123456789abcdef" ;
        std::string hex ;
        hex.reserve (raw.size() * 2) ;
        for (uint8_t b : raw) {
            hex.push_back (digits[b >> 4]) ;
            hex.push_back (digits[b & 0x0f]) ;
        }
        return hex ;
    }
}

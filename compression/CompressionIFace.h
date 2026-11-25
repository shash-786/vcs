#pragma once
#include "common/errors.h"
#include "common/result.h"
#include <vector>
#include <filesystem>
#include <span>

namespace Compression 
{
    class CompressionIFace 
    {
        public:
            virtual Result<std::vector<uint8_t>, errorcode> compress(const std::filesystem::path &inputFile) = 0;
            virtual Result<std::vector<uint8_t>, errorcode> compress(std::span<const uint8_t> data) = 0;
            virtual Result<std::vector<uint8_t>, errorcode> decompress(const std::filesystem::path &inputFile) = 0;
            virtual ~CompressionIFace() = default ;
    };
}
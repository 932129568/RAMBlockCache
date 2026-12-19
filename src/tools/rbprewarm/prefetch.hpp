#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace rbprewarm {

using ByteCount = std::uint64_t;

struct Range {
    ByteCount offset;
    ByteCount length;
};

struct RangePlan {
    ByteCount size;
    std::vector<Range> ranges;
};

struct FileResult {
    std::filesystem::path file;
    ByteCount bytes = 0;
    ByteCount views = 0;
    ByteCount bufferedBytes = 0;
};

struct IoError : std::runtime_error {
    using std::runtime_error::runtime_error;
    IoError(std::string_view operation, std::uint32_t win32Error);
};

struct PrefetchError : IoError {
    PrefetchError(const IoError& error, std::vector<FileResult> completed);
    std::vector<FileResult> files;
};

// Check the declared size against the first file and normalize its disjoint ranges.
// Invalid input raises std::invalid_argument; an OS failure raises IoError.
void ValidateRangePlan(RangePlan& plan, const std::filesystem::path& firstFile);

// The optional first-file plan must have passed ValidateRangePlan.
// An OS failure can return partial results in PrefetchError.
std::vector<FileResult> PrefetchFiles(std::span<const std::filesystem::path> paths, ByteCount budget,
                                      const RangePlan* firstFilePlan = nullptr);

// The pipe worker accepts a drive-qualified local file and does not follow reparse points.
FileResult PrefetchLocalFile(const std::filesystem::path& path, ByteCount budget, RangePlan* plan);

} // namespace rbprewarm

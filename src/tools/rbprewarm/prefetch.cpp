#include "prefetch.hpp"

#include <windows.h>
#include <winioctl.h>
#include <winternl.h>
#include <winrt/base.h>

#include <algorithm>
#include <array>
#include <bit>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace rbprewarm {
namespace {

namespace fs = std::filesystem;
constexpr ByteCount kMaxView = 64u << 20;
constexpr auto kMaxFileOffset = static_cast<ByteCount>(std::numeric_limits<LONGLONG>::max());

std::string Win32Message(std::string operation, DWORD code) {
    wchar_t buffer[512]{};
    const DWORD size = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                      code, 0, buffer, static_cast<DWORD>(std::size(buffer)), nullptr);
    std::wstring_view detail(buffer, size);
    if (const auto last = detail.find_last_not_of(L"\r\n "); last != std::wstring_view::npos) {
        operation += ": " + winrt::to_string(detail.substr(0, last + 1));
    }
    return operation + " (Win32 " + std::to_string(code) + ")";
}

struct Unmap {
    void operator()(void* view) const noexcept { UnmapViewOfFile(view); }
};
using View = std::unique_ptr<void, Unmap>;

struct PrefetchBatch {
    std::vector<View> views;
    std::vector<WIN32_MEMORY_RANGE_ENTRY> entries;

    void Map(HANDLE mapping, ByteCount base, const std::vector<Range>& spans) {
        const auto& last = spans.back();
        const auto size = static_cast<SIZE_T>(last.offset + last.length - base);
        View view(MapViewOfFile(mapping, FILE_MAP_READ, static_cast<DWORD>(base >> 32),
                                static_cast<DWORD>(base), size));
        if (!view) throw IoError("MapViewOfFile", GetLastError());
        auto* address = static_cast<char*>(view.get());
        views.push_back(std::move(view));
        for (const Range range : spans) {
            entries.push_back({address + static_cast<SIZE_T>(range.offset - base),
                               static_cast<SIZE_T>(range.length)});
        }
    }
};

using ReadBuffer = std::array<char, 64u << 10>;

bool ReadCached(HANDLE file, ByteCount start, ByteCount length, ReadBuffer& buffer, ByteCount& total) {
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(start);
    if (!SetFilePointerEx(file, position, nullptr, FILE_BEGIN))
        throw IoError("SetFilePointerEx", GetLastError());
    while (length != 0) {
        const auto wanted = static_cast<DWORD>(std::min<ByteCount>(length, buffer.size()));
        DWORD read = 0;
        if (!ReadFile(file, buffer.data(), wanted, &read, nullptr)) {
            const DWORD error = GetLastError();
            if (error == ERROR_HANDLE_EOF) return false;
            throw IoError("ReadFile", error);
        }
        if (read == 0) return false;
        total += read;
        length -= read;
    }
    return true;
}

void ReadSparse(HANDLE file, std::span<const Range> selections, ByteCount budget, ReadBuffer& buffer,
                ByteCount& total) {
    constexpr auto kEntryBytes = sizeof(FILE_ALLOCATED_RANGE_BUFFER);
    std::array<FILE_ALLOCATED_RANGE_BUFFER, 64> allocated{};
    ByteCount eof = kMaxFileOffset;
    for (const Range selection : selections) {
        const ByteCount selectionEnd = selection.offset + selection.length;
        ByteCount cursor = selection.offset;
        while (cursor < selectionEnd && cursor < eof && total < budget) {
            // The output array bounds each call. Query across holes in one operation
            // even when a sparse file has a very large logical length.
            const ByteCount end = std::min(selectionEnd, eof);
            FILE_ALLOCATED_RANGE_BUFFER query{};
            query.FileOffset.QuadPart = static_cast<LONGLONG>(cursor);
            query.Length.QuadPart = static_cast<LONGLONG>(end - cursor);
            DWORD returned = 0;
            const BOOL ok = DeviceIoControl(file, FSCTL_QUERY_ALLOCATED_RANGES, &query, sizeof(query),
                allocated.data(), static_cast<DWORD>(sizeof(allocated)), &returned, nullptr);
            const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
            if (error == ERROR_HANDLE_EOF) return;
            if (error == ERROR_INVALID_PARAMETER) {
                LARGE_INTEGER currentSize{};
                if (GetFileSizeEx(file, &currentSize) && currentSize.QuadPart >= 0 &&
                    static_cast<ByteCount>(currentSize.QuadPart) < end) {
                    eof = static_cast<ByteCount>(currentSize.QuadPart);
                    continue;
                }
            }
            if (error != ERROR_SUCCESS && error != ERROR_MORE_DATA)
                throw IoError("FSCTL_QUERY_ALLOCATED_RANGES", error);
            if (returned > sizeof(allocated) || returned % kEntryBytes != 0)
                throw IoError("FSCTL_QUERY_ALLOCATED_RANGES returned incomplete metadata");
            auto entries = std::span(allocated).first(returned / kEntryBytes);
            std::ranges::sort(entries, {}, [](const auto& range) { return range.FileOffset.QuadPart; });
            ByteCount processed = cursor;
            for (const auto& extent : entries) {
                if (extent.FileOffset.QuadPart < 0 || extent.Length.QuadPart <= 0)
                    throw IoError("FSCTL_QUERY_ALLOCATED_RANGES returned an invalid extent");
                const auto offset = static_cast<ByteCount>(extent.FileOffset.QuadPart);
                const auto length = static_cast<ByteCount>(extent.Length.QuadPart);
                // NTFS can return rounded extents. Only consume this window and skip duplicates.
                const ByteCount start = std::max(processed, offset);
                const ByteCount stop = std::min(end, offset + length);
                if (start >= stop) continue;
                const ByteCount bytes = std::min(budget - total, stop - start);
                if (!ReadCached(file, start, bytes, buffer, total) || total == budget) return;
                processed = stop;
            }
            if (error == ERROR_MORE_DATA && processed == cursor)
                throw IoError("FSCTL_QUERY_ALLOCATED_RANGES returned no progress");
            cursor = error == ERROR_MORE_DATA ? processed : end;
        }
    }
}

winrt::handle OpenFile(const fs::path& path, DWORD access) {
    const HANDLE opened = CreateFileW(path.c_str(), access,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (opened == INVALID_HANDLE_VALUE) throw IoError("CreateFileW", GetLastError());
    return winrt::handle(opened);
}

winrt::handle OpenLocalFile(fs::path path) {
    path.make_preferred();
    const auto root = path.root_path().native();
    const auto relative = path.relative_path();
    const auto& name = relative.native();
    if (root.size() != 3 || root[1] != L':' || root[2] != L'\\' ||
        !((root[0] >= L'A' && root[0] <= L'Z') || (root[0] >= L'a' && root[0] <= L'z')) ||
        name.empty() || name.size() > std::numeric_limits<USHORT>::max() / sizeof(wchar_t) ||
        name.find(L'\0') != std::wstring::npos || name.find(L':') != std::wstring::npos)
        throw std::invalid_argument("expected an absolute local file path");
    for (const auto& part : relative) {
        const auto& component = part.native();
        if (component.empty() || component.back() == L'.' || component.back() == L' ')
            throw std::invalid_argument("expected a path with explicit file and directory names");
    }
    const auto kind = GetDriveTypeW(root.c_str());
    if (kind != DRIVE_FIXED && kind != DRIVE_REMOVABLE && kind != DRIVE_RAMDISK && kind != DRIVE_CDROM)
        throw std::invalid_argument("expected a local drive");

    const auto directory = CreateFileW(root.c_str(), FILE_READ_ATTRIBUTES | FILE_TRAVERSE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (directory == INVALID_HANDLE_VALUE) throw IoError("open local root", GetLastError());
    const winrt::handle rootHandle(directory);
    // Resolve the file relative to the open root. Refuse junctions and symlinks before opening their targets.
    const auto ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto open = std::bit_cast<decltype(&NtOpenFile)>(GetProcAddress(ntdll, "NtOpenFile"));
    if (!open) throw IoError("NtOpenFile is unavailable");
    const auto bytes = static_cast<USHORT>(name.size() * sizeof(wchar_t));
    UNICODE_STRING objectName{bytes, bytes, const_cast<wchar_t*>(name.data())};
    OBJECT_ATTRIBUTES attributes{};
    InitializeObjectAttributes(&attributes, &objectName, OBJ_CASE_INSENSITIVE | OBJ_DONT_REPARSE,
                               rootHandle.get(), nullptr);
    IO_STATUS_BLOCK io{};
    HANDLE opened = nullptr;
    const auto status = open(&opened, GENERIC_READ | SYNCHRONIZE, &attributes, &io,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
    if (status < 0) winrt::throw_hresult(HRESULT_FROM_NT(status));
    return winrt::handle(opened);
}

BY_HANDLE_FILE_INFORMATION FileInformation(HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file, &info))
        throw IoError("GetFileInformationByHandle", GetLastError());
    return info;
}

ByteCount FileSize(const BY_HANDLE_FILE_INFORMATION& info) {
    return (static_cast<ByteCount>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
}

void AddFile(PrefetchBatch& batch, HANDLE file, FileResult& result, const RangePlan* plan, ByteCount budget,
             ByteCount granularity) {
    const auto info = FileInformation(file);
    const ByteCount size = FileSize(info);
    if (size > kMaxFileOffset) throw IoError("file size exceeds the Windows offset range");
    if (plan && size != plan->size)
        throw IoError("file size changed between range plan validation and prefetch");
    if (!size) return;
    const std::vector<Range> full{{0, size}};
    const auto& selections = plan ? plan->ranges : full;
    if (info.dwFileAttributes & (FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_COMPRESSED)) {
        ReadBuffer buffer;
        if (info.dwFileAttributes & FILE_ATTRIBUTE_SPARSE_FILE) {
            ReadSparse(file, selections, budget, buffer, result.bufferedBytes);
        } else {
            for (const Range range : selections) {
                const ByteCount bytes = std::min(range.length, budget - result.bufferedBytes);
                if (bytes == 0 || !ReadCached(file, range.offset, bytes, buffer, result.bufferedBytes)) break;
            }
        }
        return;
    }
    winrt::handle mapping(CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr));
    if (!mapping) throw IoError("CreateFileMappingW", GetLastError());
    std::vector<Range> group;
    ByteCount base = 0;
    auto flush = [&] {
        batch.Map(mapping.get(), base, group);
        group.clear();
        ++result.views;
    };
    for (auto [offset, bytes] : selections) {
        bytes = std::min(bytes, budget - result.bytes);
        if (bytes == 0) break;
        while (bytes != 0) {
            if (!group.empty() && offset + bytes - base > kMaxView) flush();
            if (group.empty()) base = offset - offset % granularity;
            const ByteCount span = std::min(bytes, kMaxView - (offset - base));
            group.push_back({offset, span});
            offset += span;
            bytes -= span;
            result.bytes += span;
        }
    }
    if (!group.empty()) flush();
}

void NormalizeRanges(RangePlan& plan) {
    if (plan.size == 0 || plan.ranges.empty())
        throw std::invalid_argument("a range plan requires a first file, its size and nonempty byte ranges");
    std::ranges::sort(plan.ranges, {}, &Range::offset);
    ByteCount previousEnd = 0;
    for (const Range range : plan.ranges) {
        if (range.offset < previousEnd || range.length == 0 || range.offset > plan.size ||
            range.length > plan.size - range.offset)
            throw std::invalid_argument("file ranges must be positive, disjoint and within the file");
        previousEnd = range.offset + range.length;
    }
}

ByteCount MappingGranularity() {
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const ByteCount granularity = system.dwAllocationGranularity;
    if (granularity == 0 || granularity > kMaxView) throw IoError("unsupported system allocation granularity");
    return granularity;
}

void SubmitBatch(PrefetchBatch& batch) {
    if (!batch.entries.empty() &&
        !PrefetchVirtualMemory(GetCurrentProcess(), batch.entries.size(), batch.entries.data(), 0))
        throw IoError("PrefetchVirtualMemory", GetLastError());
}

} // namespace

IoError::IoError(std::string_view operation, std::uint32_t win32Error)
    : std::runtime_error(Win32Message(std::string(operation), win32Error)) {}

PrefetchError::PrefetchError(const IoError& error, std::vector<FileResult> completed)
    : IoError(error), files(std::move(completed)) {}

void ValidateRangePlan(RangePlan& plan, const fs::path& firstFile) {
    NormalizeRanges(plan);
    const auto file = OpenFile(firstFile, FILE_READ_ATTRIBUTES);
    if (FileSize(FileInformation(file.get())) != plan.size)
        throw std::invalid_argument(winrt::to_string(firstFile.native()) + ": range plan requires a file of " +
                                    std::to_string(plan.size) + " bytes");
}

std::vector<FileResult> PrefetchFiles(std::span<const fs::path> paths, ByteCount budget,
                                      const RangePlan* firstFilePlan) {
    if (budget == 0) throw std::invalid_argument("prefetch budget must be positive");
    const auto granularity = MappingGranularity();
    PrefetchBatch batch;
    std::vector<FileResult> files;
    ByteCount remaining = budget;
    for (const auto& path : paths) {
        if (remaining == 0) break;
        files.push_back(FileResult{path});
        try {
            auto& file = files.back();
            const auto source = OpenFile(path, GENERIC_READ);
            AddFile(batch, source.get(), file, files.size() == 1 ? firstFilePlan : nullptr, remaining, granularity);
            remaining -= file.bytes + file.bufferedBytes;
        } catch (const IoError& error) {
            for (auto& file : files) file.bytes = 0;
            throw PrefetchError(IoError(winrt::to_string(path.native()) + ": " + error.what()), std::move(files));
        }
    }
    try {
        SubmitBatch(batch);
    } catch (const IoError& error) {
        throw PrefetchError(error, std::move(files));
    }
    return files;
}

static std::array<ByteCount, 5> Identity(const BY_HANDLE_FILE_INFORMATION& info) {
    const auto ticks = [](FILETIME time) {
        return (static_cast<ByteCount>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    };
    return {info.dwVolumeSerialNumber,
            (static_cast<ByteCount>(info.nFileIndexHigh) << 32) | info.nFileIndexLow,
            ticks(info.ftCreationTime), ticks(info.ftLastWriteTime), FileSize(info)};
}

WorkerResult PrefetchLocalFile(const fs::path& path, ByteCount budget, RangePlan* plan,
                               RecentRequest& recent, ByteCount window) {
    if (budget == 0) throw std::invalid_argument("prefetch budget must be positive");
    if (plan) NormalizeRanges(*plan);
    const auto source = OpenLocalFile(path);
    RecentRequest next;
    if (window) {
        // Validate the current open handle even when the caller repeats a hint.
        // Only a completed, unchanged, ordinary file can seed the next decision.
        const auto info = FileInformation(source.get());
        if (plan && plan->size != FileSize(info)) throw IoError("range plan size mismatch");
        MEMORYSTATUSEX memory{};
        memory.dwLength = sizeof(memory);
        if (!GlobalMemoryStatusEx(&memory) || memory.ullAvailPhys < (256ull << 20) + budget) {
            recent = {};
            return {FileResult{path}, L"memory_guard"};
        }
        if (!(info.dwFileAttributes & (FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_SPARSE_FILE))) {
            next.path = path;
            next.identity = Identity(info);
            next.budget = budget;
            next.window = window;
            if (plan) next.ranges = plan->ranges;
            if (recent.window && recent.path.native() == path.native() && recent.identity == next.identity &&
                recent.budget == budget && recent.ranges == next.ranges &&
                GetTickCount64() - recent.completed < std::min(recent.window, window))
                return {FileResult{path}, L"recent_request"};
        }
    }
    recent = {};
    PrefetchBatch batch;
    FileResult result{path};
    AddFile(batch, source.get(), result, plan, budget, MappingGranularity());
    SubmitBatch(batch);
    if (next.window && result.bytes && next.identity == Identity(FileInformation(source.get()))) {
        next.completed = GetTickCount64();
        recent = std::move(next);
    }
    return {std::move(result)};
}

} // namespace rbprewarm

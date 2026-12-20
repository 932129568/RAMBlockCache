#include "prefetch.hpp"

#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;
using Clock = std::chrono::steady_clock;
using rbprewarm::ByteCount;
using rbprewarm::FileResult;
using rbprewarm::IoError;
using rbprewarm::RangePlan;
constexpr ByteCount kMiB = 1u << 20;
constexpr ByteCount kMaxExactJsonInt = (ByteCount{1} << 53) - 1;

struct UsageError : std::runtime_error { using std::runtime_error::runtime_error; };

struct Options {
    std::vector<fs::path> files;
    ByteCount budget = 16 * kMiB;
    fs::path plan;
    fs::path report;
    std::vector<std::wstring> command;
    bool noPrefetch = false;
    bool overlap = false;
};

void PrintHelp() {
    std::puts("Usage: rbprewarm FILE... [--budget-mib N] [--range-plan FILE] "
              "[--report-json NEWFILE] [--no-prefetch | --overlap] [--run [--] PROGRAM [ARGS...]]");
    std::puts("       rbprewarm --worker [--budget-mib 1..64]");
    std::puts("Worker requires private inherited stdin and stdout pipes. It accepts UTF-8 JSON lines "
              "with a local file path and optional size and ranges. Optional coalesce_ms (100..10000) "
              "skips recent duplicate hints and backs off under low memory.");
}

[[noreturn]] void FailWin32(std::string_view operation, DWORD code = GetLastError()) {
    throw IoError(operation, code);
}

bool SamePath(const fs::path& a, const fs::path& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

ByteCount ParseBudget(std::wstring_view argument) {
    if (argument.starts_with(L'+')) argument.remove_prefix(1);
    constexpr ByteCount limit = kMaxExactJsonInt / kMiB;
    ByteCount amount = 0;
    for (const wchar_t ch : argument) {
        if (ch < L'0' || ch > L'9' || amount > limit / 10)
            throw UsageError("--budget-mib must be a positive integer within the supported range");
        amount = amount * 10 + static_cast<ByteCount>(ch - L'0');
    }
    if (amount == 0 || amount > limit)
        throw UsageError("--budget-mib must be a positive integer within the supported range");
    return amount * kMiB;
}

Options ParseOptions(int argc, wchar_t* argv[]) {
    Options options;
    bool positional = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring_view argument = argv[i];
        if (!positional && argument == L"--") {
            positional = true;
            continue;
        }
        if (!positional && argument == L"--run") {
            ++i;
            if (i < argc && std::wstring_view(argv[i]) == L"--") ++i;
            if (i == argc || !*argv[i]) throw UsageError("--run requires a command");
            for (; i < argc; ++i) options.command.emplace_back(argv[i]);
            break;
        }
        if (!positional && argument == L"--no-prefetch") {
            options.noPrefetch = true;
            continue;
        }
        if (!positional && argument == L"--overlap") {
            options.overlap = true;
            continue;
        }
        if (!positional && argument.starts_with(L"-")) {
            const auto equals = argument.find(L'=');
            const auto option = argument.substr(0, equals);
            if (option != L"--budget-mib" && option != L"--range-plan" && option != L"--report-json")
                throw UsageError("unknown option: " + winrt::to_string(argument));
            if (equals == std::wstring_view::npos && ++i == argc)
                throw UsageError("missing value for " + winrt::to_string(option));
            const std::wstring_view value = equals == std::wstring_view::npos
                ? std::wstring_view(argv[i]) : argument.substr(equals + 1);
            if (value.empty()) throw UsageError("missing value for " + winrt::to_string(option));
            if (option == L"--budget-mib") options.budget = ParseBudget(value);
            if (option == L"--range-plan") options.plan = value;
            if (option == L"--report-json") options.report = value;
            continue;
        }
        auto file = fs::weakly_canonical(fs::path(argument));
        if (!fs::is_regular_file(file))
            throw UsageError("expected a regular file: " + winrt::to_string(file.native()));
        if (std::ranges::none_of(options.files, [&](const auto& present) { return SamePath(file, present); }))
            options.files.push_back(std::move(file));
    }
    if (options.files.empty()) throw UsageError("at least one input file is required");
    if (options.noPrefetch && options.command.empty()) throw UsageError("--no-prefetch requires --run");
    if (options.overlap && (options.command.empty() || options.noPrefetch))
        throw UsageError("--overlap requires --run and cannot be used with --no-prefetch");
    if (!options.report.empty()) {
        options.report = fs::weakly_canonical(options.report);
        if (std::ranges::any_of(options.files, [&](const auto& file) { return SamePath(file, options.report); }) ||
            (!options.plan.empty() && SamePath(fs::weakly_canonical(options.plan), options.report)))
            throw UsageError("--report-json must differ from all input files and the range plan");
        if (fs::exists(options.report) || !fs::is_directory(options.report.parent_path()))
            throw UsageError("--report-json requires a new file in an existing directory");
    }
    return options;
}

struct Plan {
    std::optional<std::wstring> pack;
    RangePlan selection;
};

ByteCount PlanInteger(const IJsonValue& value) {
    if (value.ValueType() != JsonValueType::Number) throw std::invalid_argument("expected an integer in range plan");
    const double number = value.GetNumber();
    if (!std::isfinite(number) || number < 0 || number > static_cast<double>(kMaxExactJsonInt) ||
        std::trunc(number) != number)
        throw std::invalid_argument("range plan integer is negative, fractional or out of range");
    return static_cast<ByteCount>(number);
}

RangePlan ParseRanges(const IJsonValue& size, const IJsonValue& ranges) {
    RangePlan plan{PlanInteger(size), {}};
    if (plan.size == 0 || ranges.ValueType() != JsonValueType::Array || ranges.GetArray().Size() == 0)
        throw std::invalid_argument("a range plan requires the pack size and nonempty byte ranges");
    for (const auto& item : ranges.GetArray()) {
        if (item.ValueType() != JsonValueType::Array || item.GetArray().Size() != 2)
            throw std::invalid_argument("each candidate range must contain an integer offset and length");
        const auto pair = item.GetArray();
        plan.ranges.push_back({PlanInteger(pair.GetAt(0)), PlanInteger(pair.GetAt(1))});
    }
    return plan;
}

Plan LoadPlan(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw IoError("could not open range plan: " + winrt::to_string(path.native()));
    const std::string bytes(std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{});
    if (file.bad()) throw IoError("could not read range plan: " + winrt::to_string(path.native()));
    std::string_view text = bytes;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    JsonObject object{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(text), object))
        throw std::invalid_argument("a range plan must be a JSON object");
    const auto sizeKey = object.HasKey(L"pack_length") ? L"pack_length" : L"source_pack_bytes";
    const auto rangesKey = object.HasKey(L"ranges") ? L"ranges" : L"candidate_ranges";
    if (!object.HasKey(sizeKey) || !object.HasKey(rangesKey))
        throw std::invalid_argument("a range plan requires the pack size and nonempty byte ranges");
    Plan plan{};
    plan.selection = ParseRanges(object.GetNamedValue(sizeKey), object.GetNamedValue(rangesKey));
    if (object.HasKey(L"pack")) {
        const auto value = object.GetNamedValue(L"pack");
        if (value.ValueType() == JsonValueType::String) {
            plan.pack = std::wstring(value.GetString());
        } else if (value.ValueType() != JsonValueType::Null) {
            throw std::invalid_argument("a range plan pack name must be a string");
        }
    }
    return plan;
}

std::wstring Quote(std::wstring_view arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring_view::npos) return std::wstring(arg);
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (const wchar_t character : arg) {
        if (character == L'\\') {
            ++slashes;
            continue;
        }
        result.append(character == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        result += character;
    }
    result.append(slashes * 2, L'\\');
    result += L'"';
    return result;
}

struct DeleteAttributes {
    void operator()(LPPROC_THREAD_ATTRIBUTE_LIST list) const noexcept { DeleteProcThreadAttributeList(list); }
};

DWORD RunCommand(const std::vector<std::wstring>& arguments) {
    std::wstring command;
    for (const auto& argument : arguments) {
        if (!command.empty()) command += L' ';
        command += Quote(argument);
    }
    constexpr std::array ids{STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    std::array<winrt::handle, ids.size()> duplicates;
    std::array<HANDLE, ids.size()> handles{};
    for (size_t i = 0; i < ids.size(); ++i) {
        const HANDLE source = GetStdHandle(ids[i]);
        if (!source || source == INVALID_HANDLE_VALUE) continue;
        HANDLE duplicate = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(), &duplicate, 0, TRUE,
                             DUPLICATE_SAME_ACCESS))
            FailWin32("DuplicateHandle");
        duplicates[i].attach(duplicate);
        handles[i] = duplicate;
    }
    std::array<HANDLE, ids.size()> inherited{};
    const auto last = std::ranges::copy_if(handles, inherited.begin(), [](HANDLE handle) { return handle != nullptr; }).out;
    const size_t count = static_cast<size_t>(last - inherited.begin());
    SIZE_T bytes = 0;
    std::vector<std::byte> storage;
    std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>, DeleteAttributes> attributes;
    STARTUPINFOEXW info{};
    info.StartupInfo.cb = sizeof(STARTUPINFOW);
    DWORD creationFlags = 0;
    if (count != 0) {
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        if (!bytes) FailWin32("InitializeProcThreadAttributeList");
        storage.resize(bytes);
        auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(list, 1, 0, &bytes)) FailWin32("InitializeProcThreadAttributeList");
        attributes.reset(list);
        if (!UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited.data(),
                                       count * sizeof(HANDLE), nullptr, nullptr))
            FailWin32("UpdateProcThreadAttribute");
        info.StartupInfo.cb = sizeof(info);
        info.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        info.StartupInfo.hStdInput = handles[0];
        info.StartupInfo.hStdOutput = handles[1];
        info.StartupInfo.hStdError = handles[2];
        info.lpAttributeList = list;
        creationFlags = EXTENDED_STARTUPINFO_PRESENT;
    }
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, count != 0, creationFlags, nullptr,
                        nullptr, &info.StartupInfo, &process))
        FailWin32("CreateProcessW for " + winrt::to_string(arguments.front()));
    winrt::handle child(process.hProcess);
    CloseHandle(process.hThread);
    for (auto& duplicate : duplicates) duplicate.close();
    if (WaitForSingleObject(child.get(), INFINITE) != WAIT_OBJECT_0) FailWin32("WaitForSingleObject");
    DWORD exitCode = 0;
    if (!GetExitCodeProcess(child.get(), &exitCode)) FailWin32("GetExitCodeProcess");
    return exitCode;
}

double Milliseconds(Clock::time_point start, Clock::time_point finish) {
    return std::chrono::duration<double, std::milli>(finish - start).count();
}

struct Apartment {
    Apartment() { winrt::init_apartment(); }
    ~Apartment() { winrt::uninit_apartment(); }
};

ByteCount WorkerBudget(int argc, wchar_t* argv[]) {
    if (argc == 2) return Options{}.budget;
    constexpr std::wstring_view option = L"--budget-mib=";
    std::wstring_view value;
    if (argc == 4 && std::wstring_view(argv[2]) == L"--budget-mib")
        value = argv[3];
    else if (argc == 3 && std::wstring_view(argv[2]).starts_with(option))
        value = std::wstring_view(argv[2]).substr(option.size());
    else
        throw UsageError("--worker accepts only --budget-mib");
    const auto budget = ParseBudget(value);
    if (budget > 64 * kMiB) throw UsageError("--worker requires a budget of at most 64 MiB");
    return budget;
}

bool SendWorkerReply(const JsonObject& reply) {
    const auto line = winrt::to_string(reply.Stringify());
    return std::fwrite(line.data(), 1, line.size(), stdout) == line.size() &&
           std::fputc('\n', stdout) != EOF && std::fflush(stdout) == 0;
}

JsonObject WorkerError(const winrt::hstring& error) {
    JsonObject reply;
    reply.SetNamedValue(L"ok", JsonValue::CreateBooleanValue(false));
    reply.SetNamedValue(L"error", JsonValue::CreateStringValue(error));
    return reply;
}

JsonObject WorkerRequest(std::string_view line, ByteCount budget, rbprewarm::RecentRequest& recent) {
    JsonObject request{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(line), request)) throw UsageError("expected a JSON object");
    const bool hasPlan = request.HasKey(L"size");
    const bool coalesce = request.HasKey(L"coalesce_ms");
    if (!request.HasKey(L"path") || request.HasKey(L"ranges") != hasPlan ||
        request.Size() != (hasPlan ? 3u : 1u) + (coalesce ? 1u : 0u))
        throw UsageError("expected path, optional coalesce_ms and optionally both size and ranges");
    const auto window = coalesce ? PlanInteger(request.GetNamedValue(L"coalesce_ms")) : 0;
    if (coalesce && (window < 100 || window > 10000))
        throw UsageError("coalesce_ms must be an integer from 100 to 10000");
    if (request.GetNamedValue(L"path").ValueType() != JsonValueType::String)
        throw UsageError("path must be a string");
    const fs::path path{std::wstring_view(request.GetNamedString(L"path"))};
    std::optional<RangePlan> plan;
    if (hasPlan) plan = ParseRanges(request.GetNamedValue(L"size"), request.GetNamedValue(L"ranges"));
    const auto outcome = rbprewarm::PrefetchLocalFile(path, budget, plan ? &*plan : nullptr, recent, window);
    const auto& result = outcome.file;
    JsonObject reply;
    if (outcome.skipped)
        reply.SetNamedValue(L"skipped", JsonValue::CreateStringValue(outcome.skipped));
    reply.SetNamedValue(L"ok", JsonValue::CreateBooleanValue(true));
    reply.SetNamedValue(L"requested_bytes", JsonValue::CreateNumberValue(static_cast<double>(result.bytes)));
    reply.SetNamedValue(L"buffered_bytes", JsonValue::CreateNumberValue(static_cast<double>(result.bufferedBytes)));
    reply.SetNamedValue(L"mapped_views", JsonValue::CreateNumberValue(static_cast<double>(result.views)));
    return reply;
}

int RunWorker(ByteCount budget) {
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    ULONG writer = 0;
    ULONG reader = 0;
    if (GetFileType(input) != FILE_TYPE_PIPE || GetFileType(output) != FILE_TYPE_PIPE ||
        !GetNamedPipeClientProcessId(input, &writer) || !GetNamedPipeServerProcessId(output, &reader) ||
        writer == 0 || writer != reader || writer == GetCurrentProcessId())
        throw UsageError("--worker requires inherited stdin and stdout pipes from one caller");
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 || _setmode(_fileno(stdout), _O_BINARY) == -1)
        throw IoError("could not set binary mode on the worker pipes");
    Apartment apartment;
    JsonObject ready;
    ready.SetNamedValue(L"ready", JsonValue::CreateBooleanValue(true));
    if (!SendWorkerReply(ready)) return 0;
    rbprewarm::RecentRequest recent;
    constexpr size_t maxRequest = 16 * 1024;
    for (;;) {
        std::string line;
        bool tooLong = false;
        int byte;
        while ((byte = std::fgetc(stdin)) != EOF && byte != '\n') {
            if (line.size() < maxRequest) line.push_back(static_cast<char>(byte));
            else tooLong = true;
        }
        if (byte == EOF) {
            if (std::ferror(stdin)) throw IoError("worker input pipe read failed");
            // A caller closing stdin can terminate the final JSON record without LF.
            if (line.empty()) return 0;
        }
        JsonObject reply{nullptr};
        try {
            reply = tooLong ? WorkerError(L"worker request exceeds 16 KiB") : WorkerRequest(line, budget, recent);
        } catch (const winrt::hresult_error& error) {
            reply = WorkerError(error.message());
        } catch (const std::exception& error) {
            reply = WorkerError(winrt::to_hstring(error.what()));
        }
        if (!SendWorkerReply(reply) || byte == EOF) return 0;
    }
}

bool WriteReport(const Options& options, const JsonObject& report) {
    const std::string content = winrt::to_string(report.Stringify()) + '\n';
    if (options.report.empty()) {
        std::fputs(content.c_str(), options.command.empty() ? stdout : stderr);
        return true;
    }
    try {
        const HANDLE created = CreateFileW(options.report.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                          FILE_ATTRIBUTE_NORMAL, nullptr);
        if (created == INVALID_HANDLE_VALUE) FailWin32("CreateFileW");
        winrt::handle file(created);
        size_t offset = 0;
        while (offset < content.size()) {
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(content.size() - offset, 1u << 20));
            DWORD written = 0;
            if (!WriteFile(file.get(), content.data() + offset, chunk, &written, nullptr)) FailWin32("WriteFile");
            if (!written) throw IoError("WriteFile made no progress");
            offset += written;
        }
    } catch (const IoError& error) {
        std::fprintf(stderr, "could not write JSON report to %s: %s\n",
                     winrt::to_string(options.report.native()).c_str(), error.what());
        return false;
    }
    return true;
}

struct PrefetchResult {
    std::vector<FileResult> files;
    std::string error;
    std::optional<Clock::time_point> started;
    double elapsedMs = 0;
};

PrefetchResult Prefetch(const Options& options, const RangePlan* plan) {
    PrefetchResult result;
    result.started = Clock::now();
    try {
        result.files = rbprewarm::PrefetchFiles(options.files, options.budget, plan);
    } catch (rbprewarm::PrefetchError& error) {
        if (options.command.empty()) throw;
        result.error = error.what();
        result.files = std::move(error.files);
    } catch (const IoError& error) {
        if (options.command.empty()) throw;
        result.error = error.what();
    }
    result.elapsedMs = Milliseconds(*result.started, Clock::now());
    return result;
}

int Run(const Options& options) {
    Apartment apartment;
    const auto start = Clock::now();
    PrefetchResult prefetch;
    std::optional<Plan> plan;
    if (!options.noPrefetch && !options.plan.empty()) {
        try {
            plan = LoadPlan(options.plan);
            if (plan->pack && options.files.front().filename().native() != *plan->pack)
                throw UsageError("--range-plan requires " + winrt::to_string(*plan->pack) + " as the first input file");
            rbprewarm::ValidateRangePlan(plan->selection, options.files.front());
        } catch (const IoError& error) {
            if (options.command.empty()) throw;
            prefetch.error = error.what();
        }
    }
    const auto* selection = plan ? &plan->selection : nullptr;
    std::future<PrefetchResult> pending;
    if (!options.noPrefetch && prefetch.error.empty()) {
        if (options.overlap) {
            try {
                pending = std::async(std::launch::async, [&options, selection] { return Prefetch(options, selection); });
            } catch (const std::system_error& error) {
                prefetch.error = std::string("could not start prefetch worker: ") + error.what();
            }
        } else {
            prefetch = Prefetch(options, selection);
        }
    }
    const auto applicationStart = Clock::now();
    DWORD exitCode = 0;
    if (!options.command.empty()) exitCode = RunCommand(options.command);
    const auto applicationFinish = Clock::now();
    if (pending.valid()) prefetch = pending.get();
    const auto finish = options.overlap ? Clock::now() : applicationFinish;

    try {
        JsonObject report;
        JsonArray listed;
        ByteCount requested = 0;
        ByteCount buffered = 0;
        for (const auto& file : prefetch.files) {
            JsonObject item;
            item.SetNamedValue(L"path", JsonValue::CreateStringValue(file.file.native()));
            item.SetNamedValue(L"requested_bytes", JsonValue::CreateNumberValue(static_cast<double>(file.bytes)));
            item.SetNamedValue(L"buffered_bytes", JsonValue::CreateNumberValue(static_cast<double>(file.bufferedBytes)));
            item.SetNamedValue(L"mapped_views", JsonValue::CreateNumberValue(static_cast<double>(file.views)));
            listed.Append(item);
            requested += file.bytes;
            buffered += file.bufferedBytes;
        }
        report.SetNamedValue(L"files", listed);
        report.SetNamedValue(L"requested_bytes", JsonValue::CreateNumberValue(static_cast<double>(requested)));
        report.SetNamedValue(L"buffered_bytes", JsonValue::CreateNumberValue(static_cast<double>(buffered)));
        report.SetNamedValue(L"budget_bytes", JsonValue::CreateNumberValue(static_cast<double>(options.budget)));
        const auto prefetchMs = options.overlap ? prefetch.elapsedMs : Milliseconds(start, applicationStart);
        report.SetNamedValue(L"elapsed_ms", JsonValue::CreateNumberValue(prefetchMs));
        if (!options.command.empty()) {
            if (!prefetch.error.empty())
                report.SetNamedValue(L"prefetch_error", JsonValue::CreateStringValue(winrt::to_hstring(prefetch.error)));
            report.SetNamedValue(L"prefetch_enabled", JsonValue::CreateBooleanValue(!options.noPrefetch));
            JsonObject application;
            application.SetNamedValue(L"exit_code", JsonValue::CreateNumberValue(exitCode));
            application.SetNamedValue(L"elapsed_ms", JsonValue::CreateNumberValue(Milliseconds(applicationStart, applicationFinish)));
            application.SetNamedValue(L"total_ms", JsonValue::CreateNumberValue(Milliseconds(start, finish)));
            if (options.overlap) {
                report.SetNamedValue(L"prefetch_mode", JsonValue::CreateStringValue(L"overlap"));
                if (prefetch.started)
                    report.SetNamedValue(L"prefetch_start_ms", JsonValue::CreateNumberValue(Milliseconds(start, *prefetch.started)));
                application.SetNamedValue(L"start_ms", JsonValue::CreateNumberValue(Milliseconds(start, applicationStart)));
            }
            report.SetNamedValue(L"application", application);
        }
        if (!WriteReport(options, report) && options.command.empty()) return 1;
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "could not create JSON report: %s\n", winrt::to_string(error.message()).c_str());
        if (options.command.empty()) return 1;
    }
    return std::bit_cast<int>(exitCode);
}

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    try {
        for (int i = 1; i < argc; ++i) {
            const std::wstring_view arg = argv[i];
            if (arg == L"--run" || arg == L"--") break;
            if (arg == L"--help" || arg == L"-h") {
                PrintHelp();
                return 0;
            }
        }
        if (argc > 1 && std::wstring_view(argv[1]) == L"--worker") return RunWorker(WorkerBudget(argc, argv));
        return Run(ParseOptions(argc, argv));
    } catch (const UsageError& error) {
        std::fprintf(stderr, "rbprewarm: %s\n", error.what());
        return 2;
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "rbprewarm: %s\n", winrt::to_string(error.message()).c_str());
    } catch (const std::exception& error) {
        std::fprintf(stderr, "rbprewarm: %s\n", error.what());
    }
    return 1;
}

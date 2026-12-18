#include "../source/EmoteLog.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

namespace ew::logging {
struct LoggerTestAccess {
    static void Lock(Logger& log) { AcquireSRWLockExclusive(&log.lock_); }
    static void Unlock(Logger& log) { ReleaseSRWLockExclusive(&log.lock_); }
};
}
namespace l = ew::logging;
namespace fs = std::filesystem;
static unsigned checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static std::string Read(const fs::path& path) { std::ifstream f(path, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void Write(const fs::path& path, const char* value) { std::ofstream f(path, std::ios::binary); f << value; }
static void Trace(l::Logger& log, const char* stage, const char* format, ...) {
    va_list args; va_start(args, format); log.TraceV(stage, format, args); va_end(args);
}
struct Producer {
    l::Logger* log = nullptr;
    std::atomic<unsigned>* accepted = nullptr;
    unsigned count = 0;
};
static DWORD WINAPI Produce(void* raw) {
    const auto& p = *static_cast<Producer*>(raw);
    constexpr char line[] = "CONCURRENT|record=complete\r\n";
    for (unsigned i = 0; i < p.count; ++i)
        if (p.log->Enqueue(line, sizeof(line) - 1) && p.accepted) p.accepted->fetch_add(1);
    return 0;
}
int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    const fs::path root = argv[1]; fs::create_directories(root);
    const auto path = root / L"EmoteSync.log", previous = root / L"EmoteSync.log.previous";
    Write(path, "old-session\r\n"); Write(previous, "stale-previous\r\n");
    {
        auto log = std::make_unique<l::Logger>();
        CHECK(log->Start(path.c_str())); CHECK(Read(previous) == "old-session\r\n"); CHECK(fs::file_size(path) == 0);
        Trace(*log, "START", "pid=%u", 123U);
        CHECK(fs::file_size(path) == 0); // producers never open/write the file
        log->Drain(1000); const auto first = Read(path);
        CHECK(first.find("|START|pid=123\r\n") != std::string::npos);
        Trace(*log, "CHAT_IME", "open=1|context=1|associated=1");
        log->Drain(1249); CHECK(Read(path) == first);
        log->Drain(1250); CHECK(Read(path).find("|CHAT_IME|") != std::string::npos);
        log->Close();
    }
    const auto lastSession = Read(path);
    {
        auto log = std::make_unique<l::Logger>();
        CHECK(log->Start(path.c_str())); CHECK(Read(previous) == lastSession); CHECK(fs::file_size(path) == 0); log->Close();
    }
    std::printf("PASS rotation overwrite_previous=1 new_file_empty=1 batch_interval_ms=250\n");
    {
        auto log = std::make_unique<l::Logger>(); CHECK(log->Start((root / L"nonblocking.log").c_str()));
        constexpr char line[] = "queued\r\n";
        for (std::size_t i = 0; i < l::QueueCapacity; ++i) CHECK(log->Enqueue(line, sizeof(line) - 1));
        Producer producer{log.get(), nullptr, 100000};
        HANDLE thread = CreateThread(nullptr, 0, Produce, &producer, 0, nullptr); CHECK(thread != nullptr);
        const auto fullResult = WaitForSingleObject(thread, 2000);
        CHECK(fullResult == WAIT_OBJECT_0); CHECK(log->Dropped() == 100000); CloseHandle(thread);
        log->Drain(0, true); CHECK(Read(root / L"nonblocking.log").find("|LOG_DROPPED|count=100000|total=100000|") != std::string::npos);
        l::LoggerTestAccess::Lock(*log);
        thread = CreateThread(nullptr, 0, Produce, &producer, 0, nullptr); CHECK(thread != nullptr);
        const auto busyResult = WaitForSingleObject(thread, 2000); // must finish BEFORE releasing the writer's queue lock
        l::LoggerTestAccess::Unlock(*log);
        CHECK(busyResult == WAIT_OBJECT_0); CHECK(WaitForSingleObject(thread, 2000) == WAIT_OBJECT_0); CloseHandle(thread);
        CHECK(log->Dropped() == 200000); log->Drain(1, true); log->Close();
        std::printf("PASS nonblocking full_queue_calls=100000 held_queue_lock_calls=100000 dropped=%llu\n", log->Dropped());
    }
    {
        auto log = std::make_unique<l::Logger>(); const auto capPath = root / L"cap.log"; CHECK(log->Start(capPath.c_str()));
        char line[l::LineBytes]{}; const std::string body(1500, 'x'); const auto size = l::FormatLine(line, "CAP_TEST", body.c_str());
        bool stopped = false;
        for (unsigned batch = 0; batch < 1000 && !stopped; ++batch) {
            for (unsigned i = 0; i < 32; ++i) if (!log->Enqueue(line, size)) { stopped = true; break; }
            log->Drain(batch, true);
        }
        CHECK(stopped); const auto raw = Read(capPath); const auto length = raw.size();
        CHECK(length <= l::MaximumFileBytes && length > l::MaximumFileBytes - 2 * l::LineBytes);
        const auto marker = raw.find("|LOG_LIMIT_REACHED|"); CHECK(marker != std::string::npos);
        CHECK(raw.find("|LOG_LIMIT_REACHED|", marker + 1) == std::string::npos);
        CHECK(raw.ends_with("limit_bytes=4194304|logging_stopped=1\r\n"));
        CHECK(!log->Enqueue(line, size)); log->Drain(99999, true); log->Close(); CHECK(fs::file_size(capPath) == length);
        std::printf("PASS cap bytes=%zu limit=4194304 marker_count=1 stopped=1\n", length);
    }
    {
        auto log = std::make_unique<l::Logger>(); const auto concurrentPath = root / L"concurrent.log";
        CHECK(log->Start(concurrentPath.c_str())); std::atomic<unsigned> accepted{0};
        Producer producer{log.get(), &accepted, 10000}; std::array<HANDLE, 4> threads{};
        for (auto& thread : threads) { thread = CreateThread(nullptr, 0, Produce, &producer, 0, nullptr); CHECK(thread != nullptr); }
        while (WaitForMultipleObjects(static_cast<DWORD>(threads.size()), threads.data(), TRUE, 0) == WAIT_TIMEOUT) { log->Drain(GetTickCount64(), true); Sleep(1); }
        for (auto thread : threads) CloseHandle(thread);
        log->Drain(0, true); log->Close(); CHECK(accepted.load() + log->Dropped() == 40000);
        std::ifstream input(concurrentPath, std::ios::binary); std::string line; unsigned records = 0;
        while (std::getline(input, line)) {
            if (line.starts_with("CONCURRENT")) { CHECK(line == "CONCURRENT|record=complete\r"); ++records; }
            else CHECK(line.find("|LOG_DROPPED|") != std::string::npos && line.ends_with('\r'));
        }
        CHECK(records == accepted.load());
        std::printf("PASS concurrent producers=4 calls=40000 accepted=%u dropped=%llu complete_records=%u\n", accepted.load(), log->Dropped(), records);
    }
    l::RepeatState repeat;
    CHECK(repeat.ShouldLog(0, 0)); CHECK(!repeat.ShouldLog(0, 59999)); CHECK(repeat.ShouldLog(1, 59999));
    CHECK(!repeat.ShouldLog(1, 60000)); CHECK(repeat.ShouldLog(1, 119999));
    l::FirstReasons reasons; CHECK(reasons.First("malformed")); CHECK(!reasons.First("malformed"));
    CHECK(reasons.First("not_confirmed")); CHECK(!reasons.First("malformed"));
    std::printf("Log checks: %u, failures: %u\n", checks, failures);
    return failures ? 1 : 0;
}

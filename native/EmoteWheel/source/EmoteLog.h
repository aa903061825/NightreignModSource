#pragma once
#include <Windows.h>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <share.h>

namespace ew::logging {
inline constexpr std::size_t LineBytes = 1900, QueueCapacity = 256;
inline constexpr std::size_t MaximumFileBytes = 4 * 1024 * 1024;
inline constexpr ULONGLONG FlushIntervalMs = 250;

inline std::size_t FormatLine(char (&line)[LineBytes], const char* stage, const char* body) noexcept {
    SYSTEMTIME t{}; GetLocalTime(&t);
    _snprintf_s(line, sizeof(line), _TRUNCATE, "%04u-%02u-%02u %02u:%02u:%02u.%03u|%s|%s\r\n",
        t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, stage, body);
    return std::strlen(line);
}

// Fixed storage; no allocation, retries, blocking lock, or file access on producers.
// Only the Worker calls Start/Drain/Close. Its file I/O happens after releasing lock_.
class Logger {
public:
    Logger() noexcept = default;
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    bool Start(const wchar_t* path) noexcept {
        wchar_t previous[32768]{};
        if (_snwprintf_s(previous, _TRUNCATE, L"%s.previous", path) < 0) return false;
        if (!MoveFileExW(path, previous, MOVEFILE_REPLACE_EXISTING) && GetLastError() != ERROR_FILE_NOT_FOUND) return false;
        file_ = _wfsopen(path, L"wb", _SH_DENYWR); // allow reading/tailing while the Worker owns the writer
        if (!file_) return false;
        accepting_.store(true, std::memory_order_release);
        return true;
    }
    void TraceV(const char* stage, const char* format, va_list args) noexcept {
        if (!accepting_.load(std::memory_order_acquire)) return;
        char body[1536]{}, line[LineBytes]{};
        _vsnprintf_s(body, sizeof(body), _TRUNCATE, format, args);
        const auto size = FormatLine(line, stage, body);
        (void)Enqueue(line, size);
    }
    bool Enqueue(const char* line, std::size_t size) noexcept {
        if (!accepting_.load(std::memory_order_acquire)) return false;
        if (size > LineBytes || !TryAcquireSRWLockExclusive(&lock_)) { Drop(); return false; }
        if (count_ == QueueCapacity) { ReleaseSRWLockExclusive(&lock_); Drop(); return false; }
        auto& entry = queue_[(head_ + count_) % QueueCapacity];
        std::memcpy(entry.line.data(), line, size); entry.size = size; ++count_;
        ReleaseSRWLockExclusive(&lock_);
        return true;
    }
    void Drain(ULONGLONG now, bool force = false) noexcept {
        if (!file_ || (!force && now < nextFlush_)) return;
        nextFlush_ = now + FlushIntervalMs;
        if (!TryAcquireSRWLockExclusive(&lock_)) return;
        std::size_t batchSize = 0;
        char marker[LineBytes]{};
        const auto markerSize = FormatLine(marker, "LOG_LIMIT_REACHED", "limit_bytes=4194304|logging_stopped=1");
        bool capped = false;
        while (count_) {
            const auto& entry = queue_[head_];
            if (written_ + batchSize + entry.size + markerSize > MaximumFileBytes) { capped = true; break; }
            std::memcpy(batch_.data() + batchSize, entry.line.data(), entry.size); batchSize += entry.size;
            head_ = (head_ + 1) % QueueCapacity; --count_;
        }
        if (capped) { accepting_.store(false, std::memory_order_release); count_ = 0; }
        ReleaseSRWLockExclusive(&lock_);
        // One bounded batch per drain, even if producers keep filling the queue.
        const auto dropped = pendingDropped_.exchange(0, std::memory_order_relaxed);
        if (dropped && !capped) {
            char body[160]{}, line[LineBytes]{};
            _snprintf_s(body, _TRUNCATE, "count=%llu|total=%llu|reason=queue_full_or_busy", dropped, Dropped());
            const auto size = FormatLine(line, "LOG_DROPPED", body);
            if (written_ + batchSize + size + markerSize <= MaximumFileBytes) {
                std::memcpy(batch_.data() + batchSize, line, size); batchSize += size;
            } else capped = true;
        }
        if (capped) {
            accepting_.store(false, std::memory_order_release);
            std::memcpy(batch_.data() + batchSize, marker, markerSize); batchSize += markerSize;
        }
        if (batchSize) {
            const auto bytes = std::fwrite(batch_.data(), 1, batchSize, file_); written_ += bytes;
            if (bytes != batchSize || std::fflush(file_) != 0) { Close(); return; }
        }
        if (capped) Close();
    }
    void Close() noexcept {
        accepting_.store(false, std::memory_order_release);
        if (file_) { std::fclose(file_); file_ = nullptr; }
    }
    unsigned long long Dropped() const noexcept { return totalDropped_.load(std::memory_order_relaxed); }
private:
    friend struct LoggerTestAccess;
    void Drop() noexcept { pendingDropped_.fetch_add(1, std::memory_order_relaxed); totalDropped_.fetch_add(1, std::memory_order_relaxed); }
    struct Entry { std::array<char, LineBytes> line{}; std::size_t size = 0; };
    SRWLOCK lock_ = SRWLOCK_INIT;
    std::array<Entry, QueueCapacity> queue_{};
    std::size_t head_ = 0, count_ = 0;
    std::atomic<bool> accepting_{false};
    std::atomic<unsigned long long> pendingDropped_{0}, totalDropped_{0};
    // Extra room for a drop summary and the final cap marker.
    std::array<char, (QueueCapacity + 2) * LineBytes> batch_{};
    FILE* file_ = nullptr;
    std::size_t written_ = 0;
    ULONGLONG nextFlush_ = 0;
};

// Worker-owned or protected by the call site's existing lock; never changes feature state.
struct RepeatState {
    bool seen = false;
    unsigned value = 0;
    ULONGLONG next = 0;
    bool ShouldLog(unsigned current, ULONGLONG now) noexcept {
        if (seen && value == current && now < next) return false;
        seen = true; value = current; next = now + 60000;
        return true;
    }
};

struct FirstReasons {
    std::array<const char*, 16> seen{};
    bool First(const char* reason) noexcept {
        for (auto& item : seen) {
            if (item && std::strcmp(item, reason) == 0) return false;
            if (!item) { item = reason; return true; }
        }
        return false;
    }
};
} // namespace ew::logging

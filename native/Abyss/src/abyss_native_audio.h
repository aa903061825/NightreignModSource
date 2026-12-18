// Native menu audio bridge. The UI can enqueue semantic cues on the render thread;
// only the game's native update callback may pump them. No backend is installed here
// until a callable game sound entry and its IDs are proven for the pinned image.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <Windows.h>
#include "deep_night.h"

namespace abyss_native_audio {
inline constexpr char kGameSha256[] =
    "9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a";

enum class Cue : std::uint8_t {
    Navigate, LayerChange, LayerLimit, PageSwitch, Open, Close,
    Confirm, CancelBack, SecondConfirmYes, SecondConfirmNo,
    TrueDeparture, PointsGain, RankUp, Count
};

inline constexpr const char* Name(Cue cue) noexcept {
    switch (cue) {
    case Cue::Navigate: return "navigate";
    case Cue::LayerChange: return "layer_change";
    case Cue::LayerLimit: return "layer_limit";
    case Cue::PageSwitch: return "page_switch";
    case Cue::Open: return "open";
    case Cue::Close: return "close";
    case Cue::Confirm: return "confirm";
    case Cue::CancelBack: return "cancel_back";
    case Cue::SecondConfirmYes: return "second_confirm_yes";
    case Cue::SecondConfirmNo: return "second_confirm_no";
    case Cue::TrueDeparture: return "true_departure";
    case Cue::PointsGain: return "points_gain";
    case Cue::RankUp: return "rank_up";
    default: return "invalid";
    }
}

// A sink must be an already verified native, local, sound-effects-bus adapter.
// A null sink intentionally mutes all cues. Pump never creates sound on its own.
using NativeSink = bool (*)(Cue, void*) noexcept;

class Runtime {
public:
    static constexpr std::size_t kCapacity = 32;
    static constexpr std::uint64_t kNavigateIntervalMs = 90;
    static constexpr std::uint64_t kLayerIntervalMs = 120;
    static constexpr std::uint64_t kMaxCueAgeMs = 500;

    // The adapter and exact entry bytes must be supplied from a separate,
    // reviewed game-audio trace. This method does not infer a sound event ID.
    bool Arm(NativeSink sink, void* context, std::uint32_t nativeEntryRva,
             const std::uint8_t* entryBytes, std::size_t entrySize) noexcept {
        if (!sink || !nativeEntryRva || nativeEntryRva == 0x5E79F0 ||
            !entryBytes || entrySize < 8 || entrySize > 32) return false;
        const auto image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        if (!image) return false;
        wchar_t path[32768]{};
        const DWORD pathLength = GetModuleFileNameW(nullptr, path, 32768);
        if (!pathLength || pathLength >= 32768) return false;
        std::string hash;
        if (!abyss_deepnight::FileSha256(path, hash) || hash != kGameSha256) return false;
        std::uint8_t actual[32]{};
        SIZE_T read = 0;
        if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(image + nativeEntryRva),
                               actual, entrySize, &read) || read != entrySize ||
            std::memcmp(actual, entryBytes, entrySize) != 0) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        sink_ = sink;
        context_ = context;
        return true;
    }
#ifdef ABYSS_NATIVE_AUDIO_TEST
    void ArmForTest(NativeSink sink, void* context) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        sink_ = sink;
        context_ = context;
    }
#endif

    bool Enqueue(Cue cue, std::uint64_t monotonicMs) noexcept {
        const auto index = static_cast<std::size_t>(cue);
        if (index >= static_cast<std::size_t>(Cue::Count)) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        ExpireLocked(monotonicMs);
        const std::uint64_t interval = cue == Cue::Navigate ? kNavigateIntervalMs :
                                       cue == Cue::LayerChange ? kLayerIntervalMs : 0;
        if (interval && lastSeen_[index] && monotonicMs >= lastSeen_[index] &&
            monotonicMs - lastSeen_[index] < interval) return false;
        if (size_ == kCapacity) return false;
        lastSeen_[index] = monotonicMs ? monotonicMs : 1;
        queue_[(head_ + size_) % kCapacity] = {cue, monotonicMs};
        ++size_;
        return true;
    }

    // Safe on any thread, including the render thread. This only discards old
    // cues; it never calls a game function or binds the native update thread.
    std::size_t Expire(std::uint64_t monotonicMs) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return ExpireLocked(monotonicMs);
    }

    // Call exclusively from a pinned native update callback on the game's
    // update thread. A results/rank callback needs an update that still ticks
    // after the menu closes; expiry prevents playback at the next menu.
    std::size_t Pump(std::uint32_t currentThreadId, std::uint64_t monotonicMs) noexcept {
        if (!currentThreadId) return 0;
        std::array<Cue, kCapacity> batch{};
        std::size_t count = 0;
        NativeSink sink = nullptr;
        void* context = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!updateThreadId_) updateThreadId_ = currentThreadId;
            if (updateThreadId_ != currentThreadId) return 0;
            ExpireLocked(monotonicMs);
            count = size_;
            for (std::size_t i = 0; i < count; ++i) batch[i] = queue_[(head_ + i) % kCapacity].cue;
            head_ = (head_ + count) % kCapacity;
            size_ = 0;
            sink = sink_;
            context = context_;
        }
        if (!sink) return 0;
        std::size_t played = 0;
        for (std::size_t i = 0; i < count; ++i) if (sink(batch[i], context)) ++played;
        return played;
    }

    std::size_t Pump(std::uint32_t currentThreadId) noexcept {
        return Pump(currentThreadId, GetTickCount64());
    }

    void Reset() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        head_ = size_ = 0;
        updateThreadId_ = 0;
        lastSeen_.fill(0);
        sink_ = nullptr;
        context_ = nullptr;
    }
    std::size_t Pending() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return size_;
    }
    std::uint32_t UpdateThreadId() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return updateThreadId_;
    }
private:
    struct PendingCue { Cue cue{}; std::uint64_t enqueuedMs{}; };
    std::size_t ExpireLocked(std::uint64_t monotonicMs) noexcept {
        std::size_t expired = 0;
        while (size_) {
            const auto stamped = queue_[head_].enqueuedMs;
            if (monotonicMs >= stamped && monotonicMs - stamped <= kMaxCueAgeMs) break;
            head_ = (head_ + 1) % kCapacity;
            --size_;
            ++expired;
        }
        return expired;
    }
    mutable std::mutex mutex_;
    std::array<PendingCue, kCapacity> queue_{};
    std::array<std::uint64_t, static_cast<std::size_t>(Cue::Count)> lastSeen_{};
    std::size_t head_ = 0, size_ = 0;
    std::uint32_t updateThreadId_ = 0;
    NativeSink sink_ = nullptr;
    void* context_ = nullptr;
};
inline Runtime runtime;
} // namespace abyss_native_audio

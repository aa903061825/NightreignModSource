#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <windows.h>

namespace peer_session {
// Match the host's Win32 synchronization: no new MSVCP runtime dependency.
class ExclusiveGuard {
    SRWLOCK* lock_;
public:
    explicit ExclusiveGuard(SRWLOCK* lock) noexcept : lock_(lock) { AcquireSRWLockExclusive(lock_); }
    ~ExclusiveGuard() noexcept { ReleaseSRWLockExclusive(lock_); }
    ExclusiveGuard(const ExclusiveGuard&) = delete;
    ExclusiveGuard& operator=(const ExclusiveGuard&) = delete;
};
// ABI: SteamNetworkingMessages002; Steamworks SDK types, not a game packet.
#pragma pack(push, 1)
struct Identity {
    int32_t type = 16;
    int32_t size = 8;
    uint64_t steam_id = 0;
    uint8_t reserved[120]{};
};
#pragma pack(pop)
static_assert(sizeof(Identity) == 136);
static_assert(offsetof(Identity, steam_id) == 8);
constexpr int kOK = 1, kNoConnection = 3;
constexpr int kProblemDetectedLocally = 5;
// SDK steamnetworkingtypes.h, NOT 128 (that is a different flag).
constexpr int kAutoRestartBrokenSession = 32;
constexpr uint64_t kCooldownMs = 5000;
constexpr uint32_t kMaxAttempts = 12;

inline bool ValidIdentity(const Identity& id) noexcept {
    return id.type == 16 && id.size == 8 &&
           (id.steam_id >> 56) == 1 && ((id.steam_id >> 52) & 15) == 1 &&
           static_cast<uint32_t>(id.steam_id) != 0;
}
struct Entry {
    uint64_t steam_id = 0;
    uint64_t last_attempt = 0;
    uint32_t attempts = 0;
};
class Policy {
    SRWLOCK mutex_ = SRWLOCK_INIT;
    std::array<Entry, 32> entries_{};
public:
    // Reserve only after the original call rejected the exact payload. Never
    // replay an accepted packet, clear a player slot, or acknowledge remote close.
    bool Reserve(const Identity& id, int original_result, int state,
                 int flags, int channel, uint64_t now) {
        if (!ValidIdentity(id) || original_result != kNoConnection ||
            state != kProblemDetectedLocally || flags < 0 || channel < 0 ||
            (flags & kAutoRestartBrokenSession) != 0) return false;
        ExclusiveGuard guard(&mutex_);
        Entry* empty = nullptr;
        for (auto& e : entries_) {
            if (e.steam_id == id.steam_id) {
                if (e.attempts >= kMaxAttempts || now < e.last_attempt ||
                    now - e.last_attempt < kCooldownMs) return false;
                e.last_attempt = now;
                ++e.attempts;
                return true;
            }
            if (!e.steam_id && !empty) empty = &e;
        }
        // Do not evict a recent peer and thereby bypass its rate limit.
        if (!empty) return false;
        *empty = Entry{id.steam_id, now, 1};
        return true;
    }
    void Connected(const Identity& id) {
        if (!ValidIdentity(id)) return;
        ExclusiveGuard guard(&mutex_);
        for (auto& e : entries_) if (e.steam_id == id.steam_id) e = {};
    }
};
using Send = int (*)(void*, const Identity*, const void*, uint32_t, int, int);
using State = int (*)(void*, const Identity*, void*, void*);
struct Outcome {
    int first = 0;
    int final_result = 0;
    int state = -1;
    bool retried = false;
};
// Shared by the actual hook and offline fixtures. Same arguments and real
// provider result are returned. No queue ownership or packet format changes.
inline Outcome Forward(Policy& policy, Send send, State state, void* self,
                       const Identity* id, const void* data, uint32_t bytes,
                       int flags, int channel, uint64_t now, bool enabled) {
    Outcome out{};
    out.first = out.final_result = send(self, id, data, bytes, flags, channel);
    if (!enabled || out.first != kNoConnection || !id || !state ||
        !ValidIdentity(*id)) return out;
    out.state = state(self, id, nullptr, nullptr);
    if (!policy.Reserve(*id, out.first, out.state, flags, channel, now)) return out;
    // Recheck immediately. In particular never restart an explicitly closed
    // or already re-established session observed during the first state read.
    out.state = state(self, id, nullptr, nullptr);
    if (out.state != kProblemDetectedLocally) return out;
    out.retried = true;
    out.final_result = send(self, id, data, bytes,
                            flags | kAutoRestartBrokenSession, channel);
    return out;
}
} // namespace peer_session

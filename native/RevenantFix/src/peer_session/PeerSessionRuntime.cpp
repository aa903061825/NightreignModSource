#include "PeerSessionRuntime.hpp"
#include "LaneRepair.hpp"
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <intrin.h>
#include <string>

namespace peer_session {
namespace {
using Receive = int (*)(void*, int, void**, int);
using SessionCall = bool (*)(void*, const Identity*);
Policy policy;
std::atomic<Send> original_send{nullptr};
std::atomic<State> original_state{nullptr};
std::atomic<Receive> original_receive{nullptr};
std::atomic<SessionCall> original_accept{nullptr};
std::atomic<SessionCall> original_close{nullptr};
std::atomic<bool> lane_capable{false};  // receive/accept/close resolved in the provider
std::atomic<void*> target{nullptr};
std::atomic<bool> enabled{false};
std::atomic<uint64_t> sends{0}, failures{0}, retries{0};
std::atomic<LogSink> log_sink{nullptr};
SRWLOCK install_mutex = SRWLOCK_INIT;
std::atomic<bool> recovery_eligible{false};
std::atomic<bool> duplicate_noted{false};
std::atomic<bool> interface_change_noted{false};
std::atomic<bool> rejected{false};
std::atomic<uint64_t> next_summary{0};
void Log(const char* fmt, ...) {
    auto sink = log_sink.load(std::memory_order_acquire);
    if (!sink) return;
    char body[1400]{};
    va_list ap; va_start(ap, fmt);
    vsnprintf_s(body, sizeof(body), _TRUNCATE, fmt, ap); va_end(ap);
    sink(body); // Uses the existing RevenantFix logging switch and rotation.
}
bool ProviderFunction(void* address, bool fixture) {
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(address,&m,sizeof(m)) || m.State!=MEM_COMMIT ||
        m.Type != MEM_IMAGE || (m.Protect & (PAGE_GUARD|PAGE_NOACCESS))) return false;
    if (!(m.Protect & (PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY))) return false;
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(static_cast<HMODULE>(m.AllocationBase),path,MAX_PATH)) return false;
    if (fixture) return m.AllocationBase == GetModuleHandleW(nullptr);
    const wchar_t* name = wcsrchr(path,L'\\'); name = name ? name+1 : path;
    return _wcsicmp(name,L"steamclient64.dll")==0 ||
        _wcsicmp(name,L"steamnetworkingsockets.dll")==0 ||
        _wcsicmp(name,L"steam_api64.dll")==0;
}
bool ReadInterface(void* obj, void*** table, void** send, void** state) {
    __try {
        *table=*static_cast<void***>(obj);
        if (!*table || (reinterpret_cast<uintptr_t>(*table)&7)) return false;
        *send=(*table)[0]; *state=(*table)[5];
        return *send && *state;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Sends toward a peer under lane repair are queued here and flushed in order.
struct HeldSend { void* data; uint32_t bytes; int flags; int channel; };
constexpr uint32_t kHeldPerPeer = 256;
constexpr int kLimitExceeded = 25;
struct LaneSlot {
    std::atomic<uint64_t> id{0};
    std::atomic<uint64_t> last_send{0};
    std::atomic<bool> held{false};
    std::atomic<int> inflight{0};
    SRWLOCK lock = SRWLOCK_INIT;
    HeldSend queue[kHeldPerPeer]{};
    uint32_t head = 0, count = 0;
};
LaneSlot lane_slots[lane::kMaxPeers];
std::atomic<uint64_t> held_total{0}, held_overflow{0};
lane::Engine engine;  // RevenantFix control thread only
bool lane_active = false;
bool lane_repair = false;
#ifdef PEER_SESSION_FIXTURE
int lane_repair_override = -1;
#endif

LaneSlot* FindSlot(uint64_t id) {
    for (auto& s : lane_slots) if (s.id.load(std::memory_order_acquire) == id) return &s;
    return nullptr;
}
LaneSlot* ClaimSlot(uint64_t id) {
    if (LaneSlot* s = FindSlot(id)) return s;
    for (auto& s : lane_slots) {
        uint64_t empty = 0;
        if (s.id.compare_exchange_strong(empty, id, std::memory_order_acq_rel)) return &s;
        if (empty == id) return &s;
    }
    return nullptr;  // more peers than slots: not covered, sends pass through
}
// Returns true when the send was taken (queued or refused) instead of forwarded.
bool Enqueue(LaneSlot& s, const void* data, uint32_t bytes, int flags, int channel, int* result) {
    ExclusiveGuard guard(&s.lock);
    if (!s.held.load(std::memory_order_acquire)) return false;
    void* copy = std::malloc(bytes ? bytes : 1);
    if (s.count == kHeldPerPeer || !copy || (bytes && !data)) {
        std::free(copy);
        held_overflow.fetch_add(1, std::memory_order_relaxed);
        *result = kLimitExceeded;  // what Steam reports for a full send buffer
        return true;
    }
    if (bytes) std::memcpy(copy, data, bytes);
    s.queue[(s.head + s.count) % kHeldPerPeer] = HeldSend{copy, bytes, flags, channel};
    ++s.count;
    held_total.fetch_add(1, std::memory_order_relaxed);
    *result = kOK;
    return true;
}
Identity PeerIdentity(uint64_t id) { Identity i{}; i.steam_id = id; return i; }

struct RuntimeIo final : lane::Io {
    const LegacyApi* legacy = nullptr;
    void* self = nullptr;
    bool SendLegacy(uint64_t peer, const lane::Packet& p) override {
        // k_EP2PSendReliable
        return legacy->send(legacy->net, peer, &p, sizeof p, 2, lane::kChannel);
    }
    int SendSnm(uint64_t peer, const lane::Packet& p) override {
        const Identity id = PeerIdentity(peer);
        return original_send.load(std::memory_order_acquire)(self, &id, &p, sizeof p, 8, lane::kChannel);
    }
    bool HasSession(uint64_t peer) override {
        const Identity id = PeerIdentity(peer);
        const int s = original_state.load(std::memory_order_acquire)(self, &id, nullptr, nullptr);
        return s >= 1 && s <= 3;  // connecting, finding route, connected
    }
    void Close(uint64_t peer) override {
        const Identity id = PeerIdentity(peer);
        original_close.load(std::memory_order_acquire)(self, &id);
    }
    bool Accept(uint64_t peer) override {
        const Identity id = PeerIdentity(peer);
        return original_accept.load(std::memory_order_acquire)(self, &id);
    }
    void Hold(uint64_t peer) override {
        LaneSlot* s = ClaimSlot(peer);
        if (!s) return;
        s->held.store(true, std::memory_order_seq_cst);
        // A send that already passed the hold check must reach the provider
        // before the session is closed under it.
        for (int i = 0; i < 100 && s->inflight.load(std::memory_order_seq_cst) > 0; ++i) Sleep(1);
    }
    uint32_t Release(uint64_t peer) override {
        LaneSlot* s = FindSlot(peer);
        if (!s) return 0;
        uint32_t flushed = 0;
        for (;;) {
            HeldSend h{};
            {
                ExclusiveGuard guard(&s->lock);
                if (!s->count) { s->held.store(false, std::memory_order_release); break; }
                h = s->queue[s->head];
                s->head = (s->head + 1) % kHeldPerPeer;
                --s->count;
            }
            // Only this thread flushes, and new sends keep queueing until the
            // queue is empty, so the original order is kept.
            const Identity id = PeerIdentity(peer);
            original_send.load(std::memory_order_acquire)(self, &id, h.data, h.bytes, h.flags, h.channel);
            std::free(h.data);
            ++flushed;
        }
        return flushed;
    }
    void Log(const char* line) override;
};
} // namespace
void SetLogSink(LogSink sink) { log_sink.store(sink, std::memory_order_release); }
void SetEnabled(bool value) { enabled.store(value,std::memory_order_release); }

int HookSend(void* self, const Identity* id, const void* data, uint32_t bytes,
             int flags, int channel) {
    Send send=original_send.load(std::memory_order_acquire);
    if (!send) return kNoConnection; // Cannot be reached by a successfully installed hook.
    if (self!=target.load(std::memory_order_acquire)) return send(self,id,data,bytes,flags,channel);
    LaneSlot* slot=nullptr;
    if (id && ValidIdentity(*id) && lane_capable.load(std::memory_order_acquire)) {
        slot=ClaimSlot(id->steam_id);
        if (slot) {
            slot->last_send.store(GetTickCount64(),std::memory_order_relaxed);
            slot->inflight.fetch_add(1,std::memory_order_seq_cst);
            int held_result=0;
            if (slot->held.load(std::memory_order_seq_cst) &&
                Enqueue(*slot,data,bytes,flags,channel,&held_result)) {
                slot->inflight.fetch_sub(1,std::memory_order_release);
                return held_result;
            }
        }
    }
    struct InflightGuard {
        LaneSlot* s;
        ~InflightGuard() { if (s) s->inflight.fetch_sub(1,std::memory_order_release); }
    } inflight_guard{slot};
    const auto count=sends.fetch_add(1,std::memory_order_relaxed)+1;
    const Outcome out=Forward(policy,send,original_state.load(std::memory_order_acquire),
        self,id,data,bytes,flags,channel,GetTickCount64(),enabled.load(std::memory_order_acquire));
    if(count==1) Log("first_send_observed channel=%d bytes=%u flags=%d result=%d",channel,bytes,flags,out.first);
    if(out.first==kNoConnection) {
        const auto failed=failures.fetch_add(1,std::memory_order_relaxed)+1;
        if(out.retried || failed==1 || failed%1000==0) {
            HMODULE caller=nullptr; void* ret=_ReturnAddress();
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(ret),&caller);
            wchar_t path[MAX_PATH]{}; GetModuleFileNameW(caller,path,MAX_PATH);
            const wchar_t* name=wcsrchr(path,L'\\'); name=name?name+1:path;
            Log("peer=%016llx channel=%d bytes=%u flags=%d first_result=%d state=%d retry=%d final_result=%d caller=%ls+0x%llx result_meaning=%s",
                id?static_cast<unsigned long long>(id->steam_id):0,channel,bytes,flags,
                out.first,out.state,out.retried?1:0,out.final_result,name,
                static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(ret)-reinterpret_cast<uintptr_t>(caller)),
                out.retried && out.final_result==kOK ? "queued_NOT_world_rejoined":"provider_result_only");
        }
    }
    if(out.retried) retries.fetch_add(1,std::memory_order_relaxed);
    return out.final_result;
}
bool Install(void* obj, bool fixture) {
    ExclusiveGuard installation(&install_mutex);
#ifndef PEER_SESSION_FIXTURE
    if(fixture) return false; // No synthetic-provider installation path in shipped DLL.
#endif
    if(target.load(std::memory_order_acquire)) return obj==target.load();
    void** table=nullptr; void* send=nullptr; void* state=nullptr;
    if(!ReadInterface(obj,&table,&send,&state) ||
       !ProviderFunction(send,fixture) || !ProviderFunction(state,fixture)) {
        Log("install_refused reason=unknown_interface_or_provider"); return false;
    }
    MEMORY_BASIC_INFORMATION m{};
    if(!VirtualQuery(table,&m,sizeof(m)) || m.State!=MEM_COMMIT ||
       (m.Protect&(PAGE_GUARD|PAGE_NOACCESS)) ||
       (m.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY))) {
        Log("install_refused reason=unsafe_vtable_page"); return false;
    }
#ifndef PEER_SESSION_FIXTURE
    // An installed callback may outlive launcher teardown; never leave a dangling
    // pointer in the Steam interface when a loader releases its DLL reference.
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&HookSend), &pinned)) {
        Log("install_refused reason=host_pin_failed"); return false;
    }
#endif
    original_send.store(reinterpret_cast<Send>(send),std::memory_order_release);
    original_state.store(reinterpret_cast<State>(state),std::memory_order_release);
    // Lane repair calls receive(1), accept(2) and close(3) directly; those
    // slots stay untouched. Without them the hook keeps its old behavior.
    void* receive=table[1]; void* accept=table[2]; void* close=table[3];
    const bool lanes=receive && accept && close && ProviderFunction(receive,fixture) &&
        ProviderFunction(accept,fixture) && ProviderFunction(close,fixture);
    if(lanes) {
        original_receive.store(reinterpret_cast<Receive>(receive),std::memory_order_release);
        original_accept.store(reinterpret_cast<SessionCall>(accept),std::memory_order_release);
        original_close.store(reinterpret_cast<SessionCall>(close),std::memory_order_release);
    }
    target.store(obj,std::memory_order_release);
    DWORD old=0;
    if(!VirtualProtect(table,sizeof(void*),PAGE_READWRITE,&old)) {
        target.store(nullptr); Log("install_refused reason=protect_failed"); return false;
    }
    void* previous=InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(table),
        reinterpret_cast<void*>(&HookSend),send);
    DWORD ignored=0; const bool restored=VirtualProtect(table,sizeof(void*),old,&ignored)!=FALSE;
    if(previous!=send) {
        target.store(nullptr); Log("install_refused reason=concurrent_hook preserved_other_owner=1"); return false;
    }
    if(!restored) {
        // Keep pass-through hook pinned; do not activate recovery on uncertain protection.
        Log("install_degraded reason=page_protection_restore_failed recovery_disabled=1");
        return true;
    }
    recovery_eligible.store(true,std::memory_order_release);
    enabled.store(true,std::memory_order_release);
    lane_capable.store(lanes,std::memory_order_release);
    Log("installed interface=SteamNetworkingMessages002 object=%p send_slot_only=1 original=%p state=%p page_restored=1 policy=local_problem_only retry_flag=32 cooldown_ms=5000 max_attempts_per_peer=12 lane_repair_slots=%d",
        obj,send,state,lanes?1:0);
    return true;
}

namespace {
void RuntimeIo::Log(const char* line) { peer_session::Log("%s", line); }

bool EslMode() {
#ifdef PEER_SESSION_FIXTURE
    if (lane_repair_override >= 0) return lane_repair_override != 0;
#endif
    wchar_t mode[16]{};
    const DWORD n = GetEnvironmentVariableW(L"ELDENNR_LAN_MODE", mode, 16);
    return n > 0 && n < 16 && _wcsicmp(mode, L"esl") == 0;
}
uint64_t EnvSteamId() {
    wchar_t text[32]{};
    const DWORD n = GetEnvironmentVariableW(L"ELDENNR_LAN_STEAMID", text, 32);
    return n == 17 ? _wcstoui64(text, nullptr, 10) : 0;
}
uint32_t NewEpoch() {
    LARGE_INTEGER c{}; QueryPerformanceCounter(&c);
    uint32_t e = static_cast<uint32_t>(c.QuadPart ^ (c.QuadPart >> 32)) ^ (GetCurrentProcessId() * 2654435761u);
    return e ? e : 1;
}
void DrainLanes(RuntimeIo& io, uint64_t now) {
    const LegacyApi& legacy = *io.legacy;
    for (int i = 0; i < 64; ++i) {
        uint32_t size = 0;
        if (!legacy.available(legacy.net, &size, lane::kChannel) || !size) break;
        lane::Packet packet{};
        uint8_t scratch[1200];
        void* buffer = size == sizeof packet ? static_cast<void*>(&packet)
                     : size <= sizeof scratch ? static_cast<void*>(scratch) : std::malloc(size);
        if (!buffer) break;
        uint32_t got = 0; uint64_t from = 0;
        const bool read = legacy.read(legacy.net, buffer, size, &got, &from, lane::kChannel);
        if (buffer != &packet && buffer != scratch) std::free(buffer);
        if (!read) break;
        if (buffer == &packet && got == sizeof packet) engine.OnLegacy(from, packet, now, io);
    }
    Receive receive = original_receive.load(std::memory_order_acquire);
    for (int batch = 0; batch < 4; ++batch) {
        void* messages[16]{};
        const int count = receive(io.self, lane::kChannel, messages, 16);
        for (int i = 0; i < count && i < 16; ++i) {
            // SteamNetworkingMessage_t: data, size, connection, identity peer, ..., release at +184
            auto* m = static_cast<uint8_t*>(messages[i]);
            if (!m) continue;
            const void* data = *reinterpret_cast<void**>(m);
            const int size = *reinterpret_cast<int*>(m + 8);
            const auto* peer = reinterpret_cast<const Identity*>(m + 16);
            if (data && size == sizeof(lane::Packet) && ValidIdentity(*peer)) {
                lane::Packet packet{};
                std::memcpy(&packet, data, sizeof packet);
                engine.OnSnm(peer->steam_id, packet, now, io);
            }
            auto release = *reinterpret_cast<void (**)(void*)>(m + 184);
            if (release) release(m);
        }
        if (count < 16) break;
    }
}
void FastTickBody(uint64_t self_id, const LegacyApi* legacy) {
    void* obj = target.load(std::memory_order_acquire);
    if (!obj || !lane_capable.load(std::memory_order_acquire)) return;
    const uint64_t now = GetTickCount64();
    RuntimeIo io;
    io.legacy = legacy;
    io.self = obj;
    if (!self_id) self_id = EnvSteamId();
    const bool usable = enabled.load(std::memory_order_acquire) && self_id && legacy && legacy->net &&
                        legacy->send && legacy->available && legacy->read;
    if (!usable) {
        if (lane_active) {
            engine.ReleaseAll(now, io);
            lane_active = false;
            Log("lane_repair_paused reason=%s", enabled.load() ? "no_identity_or_legacy_api" : "hook_disabled");
        }
        return;
    }
    if (!lane_active) {
        static uint32_t epoch = NewEpoch();
        lane_repair = EslMode();
        engine.Configure(self_id, epoch, lane_repair);
        lane_active = true;
        Log("lane_repair_ready self=%016llx epoch=%08x mode=%s channel=%d", (unsigned long long)self_id, epoch,
            lane_repair ? "repair_lan" : "observe_only", lane::kChannel);
    }
    for (auto& s : lane_slots) {
        const uint64_t id = s.id.load(std::memory_order_acquire);
        if (id) engine.NoteLocalSend(id, s.last_send.load(std::memory_order_relaxed));
    }
    DrainLanes(io, now);
    engine.Advance(now, io);
}
} // namespace

void FastTick(uint64_t local_steam_id, const LegacyApi* legacy) {
    __try {
        FastTickBody(local_steam_id, legacy);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Provider fault: stop lane repair for this process and release every
        // held peer without touching the provider again.
        lane_capable.store(false, std::memory_order_release);
        for (auto& s : lane_slots) s.held.store(false, std::memory_order_release);
        Log("lane_repair_disabled reason=exception code=%08lx held_sends_dropped=1", GetExceptionCode());
    }
}
namespace {
void TickImpl(void* obj, bool ready, LogSink sink, bool duplicate, bool fixture) {
    SetLogSink(sink);
    if (!ready || !obj) { SetEnabled(false); return; }
    if (duplicate) {
        SetEnabled(false);
        if (!duplicate_noted.exchange(true))
            Log("embedded_disabled reason=legacy_standalone_loaded no_second_hook=1");
        return;
    }
    void* current = target.load(std::memory_order_acquire);
    if (current && current != obj) {
        SetEnabled(false);
        if (!interface_change_noted.exchange(true))
            Log("embedded_disabled reason=interface_changed restart_required=1");
        return;
    }
    if (!current) {
        if (rejected.load(std::memory_order_acquire)) return;
        if (!Install(obj, fixture)) { rejected.store(true); return; }
    }
    SetEnabled(recovery_eligible.load(std::memory_order_acquire));
    const auto now = GetTickCount64();
    if (now >= next_summary.load(std::memory_order_relaxed)) {
        next_summary.store(now + 60000, std::memory_order_relaxed);
        const auto& lanes = engine.Stats();
        Log("embedded_summary enabled=%d original_sends=%llu no_connection=%llu retry_attempts=%llu extra_dll=0 extra_thread=0 no_connected_claim=1 lane_peers=%d lane_stale=%u lane_repairs=%u lane_completed=%u lane_recovered=%u lane_timeouts=%u lane_answered=%u held=%llu held_refused=%llu",
            enabled.load()?1:0, (unsigned long long)sends.load(),
            (unsigned long long)failures.load(), (unsigned long long)retries.load(),
            engine.PeerCount(), lanes.stale, lanes.repairs, lanes.completed, lanes.recovered,
            lanes.timeouts, lanes.answered, (unsigned long long)held_total.load(),
            (unsigned long long)held_overflow.load());
    }
}
}
uint32_t KnownPeers(uint64_t* out, uint32_t capacity) {
    static_assert(kPeerSlots >= lane::kMaxPeers);
    uint32_t n = 0;
    for (auto& s : lane_slots)
        if (const uint64_t id = s.id.load(std::memory_order_acquire); id && n < capacity) out[n++] = id;
    return n;
}
void Tick(void* obj, bool bridge_ready, LogSink sink) {
    TickImpl(obj, bridge_ready, sink,
        GetModuleHandleW(L"NightreignPeerSessionRepair.dll") != nullptr, false);
}
#ifdef PEER_SESSION_FIXTURE
void TickForTesting(void* obj, bool ready, LogSink sink, bool duplicate) {
    TickImpl(obj, ready, sink, duplicate, true);
}
void SetLaneRepairForTesting(bool repair) { lane_repair_override = repair ? 1 : 0; }
uint32_t HeldCountForTesting(uint64_t peer) {
    LaneSlot* s = FindSlot(peer);
    if (!s) return 0;
    ExclusiveGuard guard(&s->lock);
    return s->count;
}
#endif
} // namespace peer_session

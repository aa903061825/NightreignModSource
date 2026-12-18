#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <bcrypt.h>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>
#include "Policy.h"

namespace icons {
using GaugeFn = void(__fastcall*)(void*, float, const GaugeState*);
static HMODULE moduleHandle = nullptr;
static uintptr_t imageBase = 0;
static GaugeFn originalGauge = nullptr;
static HANDLE logFile = INVALID_HANDLE_VALUE;
static SRWLOCK policyLock = SRWLOCK_INIT;
static SRWLOCK logLock = SRWLOCK_INIT;
static Policy policy;
static void* relayPage = nullptr;

static void Log(const char* message) noexcept {
    if (logFile == INVALID_HANDLE_VALUE) return;
    AcquireSRWLockExclusive(&logLock);
    DWORD written = 0;
    WriteFile(logFile, message, static_cast<DWORD>(strlen(message)), &written, nullptr);
    WriteFile(logFile, "\r\n", 2, &written, nullptr);
    ReleaseSRWLockExclusive(&logLock);
}
[[maybe_unused]] static void OpenLog() noexcept {
    wchar_t path[32768]{};
    const DWORD length = GetModuleFileNameW(moduleHandle, path, _countof(path));
    if (!length || length >= _countof(path)) return;
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash) return;
    if (wcscpy_s(slash + 1, _countof(path) - static_cast<size_t>(slash + 1 - path),
                 L"NightreignCharacterSkillIcons.log")) return;
    logFile = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}
static bool CopyRead(void* output, const void* source, size_t size) noexcept {
    if (!source) return false;
    __try { memcpy(output, source, size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
template<typename T> static bool Read(uintptr_t address, T& output) noexcept {
    if (address < 0x10000 || address > 0x00007fffffffffffULL - sizeof(T)) return false;
    return CopyRead(&output, reinterpret_cast<const void*>(address), sizeof(T));
}
static Snapshot ReadSnapshot() noexcept {
    Snapshot result;
    uintptr_t world = 0;
    uintptr_t node = 0;
    if (!Read(imageBase + WorldManager, world) || !world ||
        !Read(world + 0x174e8, result.player) || !result.player ||
        !Read(result.player + 0x190, result.effects) || !result.effects ||
        !Read(result.effects + 8, node)) return result;
    // The list layout is independently verified against the native HasSpEffect.
    // Reject an unreadable or cyclic list rather than using partial evidence.
    unsigned count = 0;
    for (; node && count < 1024; ++count) {
        int id = 0;
        uintptr_t next = 0;
        if (!Read(node + 8, id) || !Read(node + 0x38, next) || next == node) return Snapshot{};
        result.beast |= id == BeastEffect;
        result.counterReady |= id == ReadyEffect;
        result.maleniaSkill |= id == MaleniaSkillEffect;
        result.maleniaUltimate |= id == MaleniaUltimateEffect;
        result.crimsonForm |= id == CrimsonFormEffect;
        result.glassForm |= id == GlassFormEffect;
        result.recluseReady |= id == RecluseReadyEffect;
        node = next;
    }
    if (node) return Snapshot{};
    result.valid = true;
    return result;
}
using SnapshotFn = Snapshot(*)() noexcept;
static SnapshotFn snapshotProvider = ReadSnapshot;
struct LastChoice {
    uintptr_t player = 0;
    int input = -1;
    int output = -1;
    int mode = -2;
    uint8_t category = 255;
    bool beast = false;
    bool valid = false;
};
static LastChoice lastChoices[2];
static void Update(Slot slot, void* gauge, float seconds, const GaugeState* input) noexcept {
    GaugeState temporary{};
    if (!input || !CopyRead(&temporary, input, sizeof(temporary))) {
        originalGauge(gauge, seconds, input);
        return;
    }
    const Snapshot snapshot = snapshotProvider();
    AcquireSRWLockExclusive(&policyLock);
    const Selection selected = policy.Select(slot, temporary, snapshot);
    const size_t index = slot == Slot::Skill ? 0 : 1;
    LastChoice& last = lastChoices[index];
    const bool changed = last.player != snapshot.player || last.input != temporary.iconId ||
        last.output != selected.iconId || last.category != selected.category ||
        last.mode != selected.mode || last.beast != snapshot.beast || last.valid != snapshot.valid;
    const int inputId = temporary.iconId;
    const unsigned inputCategory = temporary.category;
    last = {snapshot.player, temporary.iconId, selected.iconId, selected.mode,
            selected.category, snapshot.beast, snapshot.valid};
    ReleaseSRWLockExclusive(&policyLock);
    temporary.category = selected.category;
    temporary.iconId = selected.iconId;
    if (selected.enhanced) temporary.preserved[EnhancedFlag] = 1;
    if (changed) {
        char message[256]{};
        sprintf_s(message, "slot=%s valid=%d player=%llx input=%u:%d output=%u:%d mode=%d beast=%d enhanced=%d",
            slot == Slot::Skill ? "skill" : "ultimate", snapshot.valid ? 1 : 0,
            static_cast<unsigned long long>(snapshot.player), inputCategory, inputId,
            static_cast<unsigned>(selected.category), selected.iconId, selected.mode, snapshot.beast ? 1 : 0,
            selected.enhanced ? 1 : 0);
        Log(message);
    }
    // The game updates its existing icon cache, cooldown, stock and visibility.
    // Input state belongs to the caller and is never edited.
    originalGauge(gauge, seconds, &temporary);
}
static void __fastcall SkillHook(void* gauge, float seconds, const GaugeState* state) noexcept {
    Update(Slot::Skill, gauge, seconds, state);
}
static void __fastcall UltimateHook(void* gauge, float seconds, const GaugeState* state) noexcept {
    Update(Slot::Ultimate, gauge, seconds, state);
}

static bool VerifyCode(uintptr_t base) noexcept {
    return !memcmp(reinterpret_cast<const void*>(base + SkillCall), SkillBytes.data(), SkillBytes.size()) &&
           !memcmp(reinterpret_cast<const void*>(base + UltimateCall), UltimateBytes.data(), UltimateBytes.size()) &&
           !memcmp(reinterpret_cast<const void*>(base + GaugeUpdate), GaugePrefix.data(), GaugePrefix.size());
}
static bool EncodeCall(uintptr_t site, uintptr_t target, std::array<uint8_t, 5>& bytes) noexcept {
    const int64_t distance = static_cast<int64_t>(target) - static_cast<int64_t>(site + 5);
    if (distance < INT32_MIN || distance > INT32_MAX) return false;
    bytes[0] = 0xe8;
    const int32_t relative = static_cast<int32_t>(distance);
    memcpy(bytes.data() + 1, &relative, sizeof(relative));
    return true;
}
static void* AllocateRelay(uintptr_t site) noexcept {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const uintptr_t granularity = info.dwAllocationGranularity;
    const uintptr_t center = site & ~(granularity - 1);
    for (uintptr_t distance = granularity; distance < 0x70000000; distance += granularity) {
        for (const uintptr_t address : {center + distance, center > distance ? center - distance : 0}) {
            if (address < 0x10000 || address > 0x00007fffffff0000ULL) continue;
            void* result = VirtualAlloc(reinterpret_cast<void*>(address), 4096,
                MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (result) return result;
        }
    }
    return nullptr;
}
static void WriteRelay(uint8_t* relay, GaugeFn hook) noexcept {
    // JMP [RIP+0] transfers the CALL's existing return address unchanged.
    static constexpr uint8_t prefix[]{0xff, 0x25, 0, 0, 0, 0};
    memcpy(relay, prefix, sizeof(prefix));
    const uintptr_t address = reinterpret_cast<uintptr_t>(hook);
    memcpy(relay + sizeof(prefix), &address, sizeof(address));
}
// Reuse the maintained Core's confirmed-exit handling rather than treating a
// startup-thread snapshot as a lifetime guarantee.
#include "ThreadEnrollment.h"
struct InstallDetail {
    const char* stage = "none";
    DWORD error = 0;
    DWORD thread = 0;
    uintptr_t rip = 0;
    unsigned exited = 0;
    bool retry = false;
};
class ThreadPause {
    struct Thread { HANDLE handle; DWORD id; };
    std::vector<Thread> threads_;
    std::vector<HANDLE> suspended_;
    InstallDetail detail_;
    bool Fail(const char* stage, DWORD error, DWORD thread = 0, uintptr_t rip = 0) noexcept {
        detail_.stage = stage;
        detail_.error = error;
        detail_.thread = thread;
        detail_.rip = rip;
        detail_.retry = true;
        return false;
    }
public:
    const InstallDetail& Detail() const noexcept { return detail_; }
    bool Prepare() {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return Fail("thread_snapshot", GetLastError());
        THREADENTRY32 entry{};
        entry.dwSize = sizeof(entry);
        bool ok = true;
        if (!Thread32First(snapshot, &entry)) ok = Fail("thread_enumeration", GetLastError());
        else do {
            if (entry.th32OwnerProcessID != GetCurrentProcessId() || entry.th32ThreadID == GetCurrentThreadId()) continue;
            HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION,
                FALSE, entry.th32ThreadID);
            if (!thread) {
                const DWORD error = GetLastError();
                if (IsConfirmedExitedThread(entry.th32ThreadID)) { ++detail_.exited; continue; }
                ok = Fail("open_live_thread", error, entry.th32ThreadID);
                break;
            }
            if (GetProcessIdOfThread(thread) != GetCurrentProcessId() || ThreadHandleHasExited(thread)) {
                CloseHandle(thread); ++detail_.exited; continue;
            }
            threads_.push_back({thread, entry.th32ThreadID});
        } while (Thread32Next(snapshot, &entry));
        CloseHandle(snapshot);
        suspended_.reserve(threads_.size());
        return ok;
    }
    bool Pause(uintptr_t base) noexcept {
        for (const Thread& thread : threads_) {
            if (ThreadHandleHasExited(thread.handle)) { ++detail_.exited; continue; }
            if (SuspendThread(thread.handle) == static_cast<DWORD>(-1)) {
                const DWORD error = GetLastError();
                if (ThreadHandleHasExited(thread.handle)) { ++detail_.exited; continue; }
                return Fail("suspend_live_thread", error, thread.id);
            }
            suspended_.push_back(thread.handle);
            CONTEXT context{};
            context.ContextFlags = CONTEXT_CONTROL;
            if (!GetThreadContext(thread.handle, &context)) {
                const DWORD error = GetLastError();
                if (ThreadHandleHasExited(thread.handle)) { ++detail_.exited; continue; }
                return Fail("context_live_thread", error, thread.id);
            }
            if ((context.Rip >= base + SkillCall && context.Rip < base + SkillCall + 5) ||
                (context.Rip >= base + UltimateCall && context.Rip < base + UltimateCall + 5))
                return Fail("instruction_pointer_in_call", 0, thread.id, context.Rip);
        }
        return true;
    }
    void Resume() noexcept {
        for (auto i = suspended_.rbegin(); i != suspended_.rend(); ++i) ResumeThread(*i);
        suspended_.clear();
    }
    ~ThreadPause() { Resume(); for (const Thread& thread : threads_) CloseHandle(thread.handle); }
};
static bool TryInstall(uintptr_t base, InstallDetail& detail) {
    if (!VerifyCode(base)) { detail.stage = "call_or_target_contract"; return false; }
    auto* page = static_cast<uint8_t*>(AllocateRelay(base + SkillCall));
    if (!page) { detail.stage = "near_relay_allocation"; detail.error = GetLastError(); return false; }
    WriteRelay(page, SkillHook);
    WriteRelay(page + 16, UltimateHook);
    std::array<uint8_t, 5> skill{}, ultimate{};
    DWORD oldRelay = 0;
    if (!EncodeCall(base + SkillCall, reinterpret_cast<uintptr_t>(page), skill) ||
        !EncodeCall(base + UltimateCall, reinterpret_cast<uintptr_t>(page + 16), ultimate) ||
        !VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &oldRelay)) {
        detail.stage = "relay_range_or_protection"; detail.error = GetLastError();
        VirtualFree(page, 0, MEM_RELEASE); return false;
    }
    FlushInstructionCache(GetCurrentProcess(), page, 4096);
    ThreadPause paused;
    DWORD protection = 0;
    auto* begin = reinterpret_cast<uint8_t*>(base + SkillCall);
    constexpr size_t span = UltimateCall + 5 - SkillCall;
    if (!paused.Prepare()) {
        detail = paused.Detail();
        VirtualFree(page, 0, MEM_RELEASE); return false;
    }
    if (!VirtualProtect(begin, span, PAGE_EXECUTE_READWRITE, &protection)) {
        detail.stage = "call_page_protection"; detail.error = GetLastError();
        VirtualFree(page, 0, MEM_RELEASE); return false;
    }
    bool installed = false;
    // All allocations and preparations precede suspension. No logger or CRT
    // allocator is called until every thread has resumed.
    if (paused.Pause(base)) {
      if (VerifyCode(base)) {
        imageBase = base;
        originalGauge = reinterpret_cast<GaugeFn>(base + GaugeUpdate);
        memcpy(begin, skill.data(), skill.size());
        memcpy(reinterpret_cast<void*>(base + UltimateCall), ultimate.data(), ultimate.size());
        FlushInstructionCache(GetCurrentProcess(), begin, span);
        installed = true;
      } else { detail.stage = "concurrent_code_change"; }
    } else {
        detail = paused.Detail();
    }
    paused.Resume();
    DWORD ignored = 0;
    VirtualProtect(begin, span, protection, &ignored);
    if (!installed) { VirtualFree(page, 0, MEM_RELEASE); return false; }
    relayPage = page;
    detail = paused.Detail();
    return true;
}
static bool Install(uintptr_t base, unsigned attempts = 48) {
    for (unsigned attempt = 1; attempt <= attempts; ++attempt) {
        InstallDetail detail;
        if (TryInstall(base, detail)) {
            char message[256]{};
            sprintf_s(message, "HOOKS_INSTALLED attempt=%u exited_threads_skipped=%u skill=0x9a45c7 ultimate=0x9a45dd gauge=0x99a020 state=0x60 ref=0x58/0x5c", attempt, detail.exited);
            Log(message);
            return true;
        }
        if (!detail.retry || attempt == 1 || attempt % 12 == 0 || attempt == attempts) {
            char message[256]{};
            sprintf_s(message, "INSTALL_DETAIL attempt=%u stage=%s thread=%lu error=%lu rip=%llx exited_threads_skipped=%u retry=%d",
                attempt, detail.stage, detail.thread, detail.error,
                static_cast<unsigned long long>(detail.rip), detail.exited, detail.retry ? 1 : 0);
            Log(message);
        }
        if (!detail.retry || attempt == attempts) { Log("DISABLED: installation incomplete; see INSTALL_DETAIL"); return false; }
        // Threads have all resumed and the failed relay has been freed.
        Sleep(25);
    }
    return false;
}
static bool VerifyExeHash() noexcept {
    wchar_t path[32768]{};
    if (!GetModuleFileNameW(nullptr, path, _countof(path))) return false;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0;
    if (ok) ok = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0;
    uint8_t buffer[65536]{};
    DWORD read = 0;
    while (ok) {
        if (!ReadFile(file, buffer, sizeof(buffer), &read, nullptr)) { ok = false; break; }
        if (!read) break;
        ok = BCryptHashData(hash, buffer, read, 0) >= 0;
    }
    uint8_t digest[32]{};
    if (ok) ok = BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0;
    char hex[65]{};
    if (ok) for (size_t i = 0; i < sizeof(digest); ++i) sprintf_s(hex + i * 2, 3, "%02x", digest[i]);
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
    return ok && strcmp(hex, ExeSha256) == 0;
}
#ifndef NATIVE_SELFTEST
static DWORD WINAPI Initialize(void*) noexcept {
    OpenLog();
    Log("START CharacterSkillIcons Malenia images 47916/47917, Executor ultimate 41207, NightCurse Undertaker forms 41160/41161; ready = ultimate image + Enhanced; Recluse phantom ready 1263690 = Enhanced; guarded installation");
    if (!VerifyExeHash()) { Log("DISABLED: game SHA256 differs from the supported executable"); return 0; }
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
        reinterpret_cast<LPCWSTR>(&Initialize), &pinned)) { Log("DISABLED: module pin failed"); return 0; }
    try { Install(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))); }
    catch (...) { Log("DISABLED: initialization exception"); }
    return 0;
}
#endif
}
#ifndef NATIVE_SELFTEST
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        icons::moduleHandle = instance;
        DisableThreadLibraryCalls(instance);
        HANDLE thread = CreateThread(nullptr, 0, icons::Initialize, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
    }
    return TRUE;
}
#else
#include "SelfTest.h"
#endif

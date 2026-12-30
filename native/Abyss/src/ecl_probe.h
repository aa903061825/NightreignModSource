#pragma once
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <atomic>
#include <initializer_list>
#include <cwchar>
#include <cstdio>
#include <cstring>
#include <cstdint>

// Identical in all four overlays. This TU owns its forwarders for process life.
// The export returns a BORROWED reference, held forever by the pinned publisher.
// No pointer is read from another process or a named shared-memory object.
namespace ecl_probe {
using Queue = ID3D12CommandQueue;
using Execute = void (STDMETHODCALLTYPE*)(Queue*, UINT, ID3D12CommandList* const*);
static std::atomic<Queue*> published{nullptr};
extern "C" __declspec(dllexport) Queue* WINAPI EldenNR_GetProbeQueueV1() noexcept {
    return published.load(std::memory_order_acquire);
}
static Queue* Shared() noexcept {
    if (auto* q = EldenNR_GetProbeQueueV1()) return q;
    for (auto name : {L"EldenNR-Abyss.dll", L"NightreignDamageMeter.dll",
                      L"NightreignEmoteWheel.dll", L"WardrobePanel.dll"}) {
        HMODULE mod = nullptr;
        if (!GetModuleHandleExW(0, name, &mod)) continue;
        auto address = GetProcAddress(mod, "EldenNR_GetProbeQueueV1");
        decltype(&EldenNR_GetProbeQueueV1) get = nullptr;
        std::memcpy(&get, &address, sizeof get);
        auto* q = get ? get() : nullptr;
        FreeLibrary(mod);
        if (q) return q;
    }
    return nullptr;
}
static void** Vtable(void* object) noexcept { return *static_cast<void***>(object); }
struct Location {
    char text[320]{};
    explicit Location(void* p) noexcept {
        MEMORY_BASIC_INFORMATION m{};
        char path[MAX_PATH]{};
        if (p && VirtualQuery(p, &m, sizeof m) && m.Type == MEM_IMAGE &&
            GetModuleFileNameA(static_cast<HMODULE>(m.AllocationBase), path, MAX_PATH) < MAX_PATH && path[0]) {
            const char* base = strrchr(path, '\\');
            sprintf_s(text, "%s+0x%llX", base ? base + 1 : path,
                      reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(m.AllocationBase));
        } else sprintf_s(text, "%p", p);
    }
};
using LogLine = void (*)(const char*);
template<class... Args> static void Report(LogLine log, const char* fmt, Args... args) noexcept {
    char line[1536]{};
    _snprintf_s(line, sizeof line, _TRUNCATE, fmt, args...);
    log(line);
}

// Observe submissions only inside the capture window. Do not query devices from ECL.
// Keep candidate references until after the slot is restored. A gap >250 ms resets
// the 1 s qualification even if the worker itself was descheduled during the gap.
struct Candidate { Queue* queue; ULONGLONG first, last; };
static Candidate seen[16]{};
static SRWLOCK lock = SRWLOCK_INIT;
static std::atomic<bool> recording{false};
static std::atomic<UINT64> calls{0};
static void Observe(Queue* q) noexcept {
    if (!q || !recording.load(std::memory_order_acquire) ||
        q->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
    Queue* drop = nullptr;
    AcquireSRWLockExclusive(&lock);
    if (recording.load(std::memory_order_relaxed)) {
        calls.fetch_add(1, std::memory_order_relaxed);
        const auto now = GetTickCount64();
        Candidate* c = seen;
        for (auto& it : seen) {
            if (it.queue == q) { c = &it; break; }
            if (!it.queue || it.last < c->last) c = &it;
        }
        if (c->queue != q) { q->AddRef(); drop = c->queue; *c = {q, now, now}; }
        if (now - c->last > 250) c->first = now;
        c->last = now;
    }
    ReleaseSRWLockExclusive(&lock);
    if (drop) drop->Release();
}
static Queue* Qualified() noexcept {
    Queue* result = nullptr;
    AcquireSRWLockShared(&lock);
    const auto now = GetTickCount64();
    for (auto& c : seen) {
        if (c.queue && now - c.last <= 250 && c.last - c.first >= 1000) {
            result = c.queue;
            result->AddRef();
            break;
        }
    }
    ReleaseSRWLockShared(&lock);
    return result;
}
static void Drain() noexcept {
    Queue* drop[16]{};
    AcquireSRWLockExclusive(&lock);
    recording.store(false, std::memory_order_release);
    unsigned n = 0;
    for (auto& c : seen) { if (c.queue) drop[n++] = c.queue; c = {}; }
    ReleaseSRWLockExclusive(&lock);
    for (auto* q : drop) if (q) q->Release();
}

// Immutable once published, even across Abyss retries. A thread may have fetched
// this entry before restoration and not actually entered it until much later.
static std::atomic<Execute> original[4]{};
template<unsigned I>
static void STDMETHODCALLTYPE Forward(Queue* q, UINT n, ID3D12CommandList* const* lists) noexcept {
    Observe(q);
    original[I].load(std::memory_order_acquire)(q, n, lists);
}
static constexpr Execute forwarders[]{Forward<0>, Forward<1>, Forward<2>, Forward<3>};
struct Slot {
    void** vt = nullptr;
    void* before = nullptr;
    void* ours = nullptr;
    Queue* extra = nullptr;
    bool installed = false;
    unsigned char code[8]{};  // our forwarder's first bytes when armed
    bool Swap(void* expected, void* desired) const noexcept {
        DWORD protection = 0, ignored = 0;
        if (!VirtualProtect(vt + 10, sizeof(void*), PAGE_READWRITE, &protection)) return false;
        void* prior = InterlockedCompareExchangePointer(vt + 10, desired, expected);
        VirtualProtect(vt + 10, sizeof(void*), protection, &ignored);
        return prior == expected;
    }
};
static void Arm(Slot& s, unsigned index, void** vt, LogLine log) noexcept {
    s.vt = vt;
    s.before = vt[10];
    s.ours = reinterpret_cast<void*>(forwarders[index]);
    std::memcpy(s.code, s.ours, sizeof s.code);
    auto target = reinterpret_cast<Execute>(s.before);
    Execute empty = nullptr;
    if (target && (original[index].compare_exchange_strong(empty, target) || empty == target))
        s.installed = s.Swap(s.before, s.ours);
    Report(log, "mode=vtable10 vt=%s address=%p original=%s slot=%p installed=%d",
           Location(vt).text, vt, Location(s.before).text, vt + 10, int(s.installed));
}

// One nonrecursive, process-wide lease from before the first CAS to after the
// last restore. Independent of the short Present/input MinHook install lock.
// Keep the handle for process life: even an aborted owner cannot admit a second
// writer on top of a stranded forwarder. Waiting overlays share the 20 s budget.
static Queue* WaitForGameQueue(Queue* probe, ID3D12Device* device, IDXGIFactory4* factory,
                               DWORD waitMs, LogLine log) noexcept {
    // Every D3D12 queue, on any adapter, uses D3D12Core's one queue vtable;
    // never create devices on other adapters here (virtual display adapters,
    // proxies such as ERSS/Streamline). The parameters stay for call-site parity.
    (void)device;
    (void)factory;
    const auto start = GetTickCount64();
    const auto end = start + waitMs;
    static HANDLE gate = [] {
        wchar_t name[96];
        swprintf_s(name, L"Local\\EldenNR-ECL-Capture-v1-%lu", GetCurrentProcessId());
        return CreateSemaphoreW(nullptr, 1, 1, name);
    }();
    const bool held = waitMs && gate && WaitForSingleObject(gate, waitMs) == WAIT_OBJECT_0;
    Queue* game = Shared();
    const char* mode = game ? "shared" : "unavailable";
    HMODULE pinned = nullptr;
    bool safe = true;
    unsigned n = 0;
    Slot slots[4]{};
    if (!game && held && GetTickCount64() < end &&
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&Forward<0>), &pinned)) {
        mode = "vtable10";
        recording.store(true, std::memory_order_release);
        Arm(slots[0], 0, Vtable(probe), log);
        n = 1;
        while (GetTickCount64() < end) {
            game = Qualified();
            if (game) break;
            Sleep(10);
        }
        // Restore first, before logging, releasing objects or publishing a result.
        bool restored[4]{};
        for (unsigned i = 0; i < n; ++i) {
            auto& s = slots[i];
            if (!s.installed) continue;
            restored[i] = s.Swap(s.ours, s.before);
            if (!restored[i]) safe = false; // foreign owner: never overwrite, never stack
        }
        Drain();
        if (game) published.store(game, std::memory_order_release);
        for (unsigned i = 0; i < n; ++i) {
            auto& s = slots[i];
            // patched=1: another hooker resolved ECL through the table during
            // the window and wrote into our forwarder (field evidence only).
            Report(log, "vt=%s installed=%d restored=%d patched=%d current=%s wait_ms=%llu calls=%llu",
                   Location(s.vt).text, int(s.installed), int(restored[i]),
                   int(std::memcmp(s.code, s.ours, sizeof s.code) != 0), Location(s.vt[10]).text,
                   GetTickCount64() - start, calls.load());
            if (s.extra) s.extra->Release();
        }
    }
    if (held && safe) ReleaseSemaphore(gate, 1, nullptr);
    Report(log, "mode=%s probe_vt=%s game_vt=%s same_vt=%d queue=%p wait_ms=%llu restore=%s",
           mode, Location(Vtable(probe)).text, Location(game ? Vtable(game) : nullptr).text,
           int(game && Vtable(game) == Vtable(probe)), game, GetTickCount64() - start,
           n ? (safe ? "done" : "ownership_lost") : "not_installed");
    return game;
}

// DXGI on Windows 26100 returns E_NOINTERFACE for GetDevice(IID_ID3D12CommandQueue).
// Learn a queue field from OUR live swapchain, never from guesses about the game.
// Only reuse that layout for the identical IDXGISwapChain3 vtable. The field, not
// the bootstrap queue, supplies the current queue after resize or device replacement.
struct Layout { void** swapVt; void** queueVt; size_t offset; };
static Layout layout{};
static bool ReadPointer(const void* at, void*& out) noexcept {
    return ReadProcessMemory(GetCurrentProcess(), at, &out, sizeof out, nullptr) != FALSE;
}
static void Learn(IDXGISwapChain1* sc, Queue* q, LogLine log) noexcept {
    IDXGISwapChain3* swap = nullptr;
    if (!sc || FAILED(sc->QueryInterface(IID_PPV_ARGS(&swap)))) return;
    for (size_t off = sizeof(void*); off < 512 * sizeof(void*); off += sizeof(void*)) {
        void* p = nullptr;
        if (!ReadPointer(reinterpret_cast<const BYTE*>(swap) + off, p)) break;
        if (p == q) { layout = {Vtable(swap), Vtable(q), off}; break; }
    }
    Report(log, "layout=%s queue_field=0x%zX queue_vt=%s", Location(Vtable(swap)).text,
           layout.offset, Location(Vtable(q)).text);
    swap->Release();
}
static bool SameDevice(Queue* q, ID3D12Device* device) noexcept {
    IUnknown* a = nullptr;
    IUnknown* b = nullptr;
    const bool ok = SUCCEEDED(q->GetDevice(IID_PPV_ARGS(&a))) &&
        SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&b))) && a == b;
    if (a) a->Release();
    if (b) b->Release();
    return ok;
}
static Queue* RenderQueue(IDXGISwapChain3* swap, ID3D12Device* device, LogLine log) noexcept {
    if (!swap || !device) return nullptr;
    Queue* q = nullptr;
    const HRESULT hr = swap->GetDevice(IID_PPV_ARGS(&q));
    const char* source = "swapchain.GetDevice";
    if (FAILED(hr)) {
        q = nullptr;
        source = "swapchain.field";
        void* address = nullptr;
        void* vt = nullptr;
        if (layout.offset && Vtable(swap) == layout.swapVt &&
            ReadPointer(reinterpret_cast<const BYTE*>(swap) + layout.offset, address) && address &&
            ReadPointer(address, vt) && vt == layout.queueVt) {
            // The caller holds the live swapchain and serializes with ResizeBuffers.
            static_cast<Queue*>(address)->QueryInterface(IID_PPV_ARGS(&q));
        }
    }
    if (q && (q->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT || !SameDevice(q, device))) {
        q->Release();
        q = nullptr;
    }
    Report(log, "render_source=%s getdevice_hr=0x%08lX swap=%p queue=%p vt=%s same_device=%d",
           source, static_cast<unsigned long>(hr), swap, q, Location(q ? Vtable(q) : nullptr).text, int(q != nullptr));
    return q;  // one renderer-owned reference, separate from permanent probe ownership
}
} // namespace ecl_probe


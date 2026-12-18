#pragma once
#include <Windows.h>
#include <imm.h>
#include <atomic>
#include <iterator>

// /949. The window can already be minimized by the next Present.
namespace ew::focus_trace {
struct ImeTiming {
    bool composing = false;
    ULONGLONG start = 0, list = 0;

    void Begin() noexcept { composing = true; start = GetTickCount64(); }
    void End() noexcept { composing = false; } // retain the time if the IME ends just before deactivation
    void Candidates() noexcept { list = GetTickCount64(); }
    void ObserveImm(UINT message, WPARAM w) noexcept {
        if (message == WM_IME_STARTCOMPOSITION) Begin();
        if (message == WM_IME_ENDCOMPOSITION) End();
        if (message == WM_IME_NOTIFY && (w == IMN_OPENCANDIDATE || w == IMN_CHANGECANDIDATE)) Candidates();
    }
};
inline thread_local ImeTiming timing; // IMM and the TSF sinks run on the window thread

inline bool IsLoss(UINT message, WPARAM w) noexcept {
    return (message == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) ||
           (message == WM_ACTIVATEAPP && !w) || message == WM_KILLFOCUS;
}
inline long long Age(ULONGLONG now, ULONGLONG at) noexcept {
    return at && now >= at ? static_cast<long long>(now - at) : -1;
}

struct Window {
    DWORD pid = 0, tid = 0;
    wchar_t cls[96]{};
    bool topmost = false;

    bool Read(HWND window, DWORD expectedThread = 0) noexcept {
        if (!window) return false;
        DWORD process = 0;
        const DWORD thread = GetWindowThreadProcessId(window, &process);
        if (!thread || (expectedThread && thread != expectedThread)) return false;
        tid = thread; pid = process;
        (void)GetClassNameW(window, cls, static_cast<int>(std::size(cls)));
        return true;
    }
};

struct Sample {
    SYSTEMTIME at{};
    const char* message = nullptr;
    const char* source = "none";
    Window peer, foreground, above[3];
    unsigned count = 0;
    bool chat = false, ime = false, composing = false, iconic = false, scanLimit = false;
    int exclusive = -1;
    long long compositionMs = -1, listMs = -1, exclusiveMs = -1;

    void Peer(UINT msg, WPARAM w, LPARAM l) noexcept {
        if (msg == WM_ACTIVATEAPP) {
            message = "WM_ACTIVATEAPP";
            const DWORD tid = static_cast<DWORD>(l); // thread ID, never an HWND
            if (!tid) return;
            peer.tid = tid;
            source = "thread";
            GUITHREADINFO gui{};
            gui.cbSize = sizeof(gui);
            if (GetGUIThreadInfo(tid, &gui)) {
                if (peer.Read(gui.hwndActive, tid)) { source = "active"; return; }
                if (peer.Read(gui.hwndFocus, tid)) { source = "focus"; return; }
            }
            if (foreground.tid == tid) { peer = foreground; source = "foreground"; }
        } else {
            message = msg == WM_ACTIVATE ? "WM_ACTIVATE" : "WM_KILLFOCUS";
            const HWND other = msg == WM_ACTIVATE ? reinterpret_cast<HWND>(l) : reinterpret_cast<HWND>(w);
            if (peer.Read(other)) source = "message";
        }
    }
    void Overlap(HWND game) noexcept {
        RECT bounds{};
        if (!game || !GetWindowRect(game, &bounds)) return;
        const DWORD self = GetCurrentProcessId();
        HWND prev = GetAncestor(game, GA_ROOT);
        // GW_HWNDPREV walks upwards, nearest first. Bound work even if Z order changes mid-walk.
        for (unsigned n = 0; prev && n < 256; ++n) {
            const HWND h = GetWindow(prev, GW_HWNDPREV);
            if (!h || h == prev || h == game) return;
            prev = h;
            if (!IsWindowVisible(h) || IsIconic(h)) continue;
            RECT rect{}, intersection{};
            if (!GetWindowRect(h, &rect) || !IntersectRect(&intersection, &bounds, &rect)) continue;
            Window candidate{};
            if (!candidate.Read(h) || candidate.pid == self || !candidate.pid) continue;
            candidate.topmost = (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
            above[count++] = candidate;
            if (count == std::size(above)) return;
        }
        scanLimit = prev != nullptr;
    }
};

// Each accepted message owns one slot for the process lifetime. Even a reentrant
// WndProc cannot wait on the worker, overwrite a pending sample or reset the caps.
class Recorder {
    static constexpr unsigned Max = 30, IdleMax = 10;
    struct Slot { Sample sample; std::atomic_bool ready{false}; };
    Slot slots_[Max]{};
    std::atomic<unsigned> total_{0}, idle_{0};
    std::atomic<ULONGLONG> fullscreen_{0};
    unsigned next_ = 0; // worker only
public:
    bool Full() const noexcept { return total_.load(std::memory_order_relaxed) >= Max; }
    void Fullscreen(ULONGLONG now, bool exclusive) noexcept {
        // Publish time and value together. Keep the last successful sample across ResizeBuffers.
        fullscreen_.store((now << 1) | (exclusive ? 1ULL : 0ULL), std::memory_order_relaxed);
    }
    void Capture(HWND game, UINT msg, WPARAM w, LPARAM l, bool chat, bool ime) noexcept {
        if (Full()) return;
        if (!chat && !ime && (idle_.load(std::memory_order_relaxed) >= IdleMax ||
                             idle_.fetch_add(1, std::memory_order_relaxed) >= IdleMax)) return;
        const unsigned index = total_.fetch_add(1, std::memory_order_relaxed);
        if (index >= Max) return;
        auto& s = slots_[index].sample;
        const DWORD error = GetLastError();
        const auto fs = fullscreen_.load(std::memory_order_relaxed);
        const auto now = GetTickCount64();
        GetLocalTime(&s.at);
        s.chat = chat; s.ime = ime;
        if (ime) {
            s.composing = timing.composing;
            s.compositionMs = Age(now, timing.start);
            s.listMs = Age(now, timing.list);
        }
        if (fs) { s.exclusive = static_cast<int>(fs & 1); s.exclusiveMs = Age(now, fs >> 1); }
        s.foreground.Read(GetForegroundWindow());
        s.Peer(msg, w, l);
        s.iconic = game && IsIconic(game);
        s.Overlap(game);
        SetLastError(error);
        slots_[index].ready.store(true, std::memory_order_release);
    }
    const Sample* Take() noexcept {
        if (next_ == Max || !slots_[next_].ready.load(std::memory_order_acquire)) return nullptr;
        return &slots_[next_++].sample;
    }
};
} // namespace ew::focus_trace

// while ParamPatcher::Locate scans memory on its worker, a Present-thread caller (the co-op client
// poll's SetCurse, Report) must not wait for the scan. The PARAM blobs sit inside one large committed,
// touched region like the game's heap; with --no-speffect SpEffectParam is left out, so every scan fails
// and the worker rescans back to back for 2 s like a player whose regulation never matches.
// A single stall says little on a busy machine, so the gate is the share of the scan time the Present
// loop spent waiting (old code: nearly all of it). The idle loop before the scan shows the machine's noise.
// --untouched N commits N MB above the tables and never touches it, like the unused part of the game's
// heaps; the scan must leave it out of the working set (old code read it all). --trim-one drops the page holding
// ChaosMatchingCorrectParam's header from the working set first; the first scan finds 5/6, the second sees the same
// window again and reads it whole, which finds it (scans == 2).
// usage: AbyssLocateLockTests <regulation-bin dir> [region MB] [--no-speffect] [--untouched MB] [--trim-one]
#include "param_patch.h"
#include <windows.h>
#include <timeapi.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#pragma comment(lib, "winmm.lib")

namespace {
using Clock = std::chrono::steady_clock;
double Ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

struct Frames { unsigned calls = 0; double worst = 0, waited = 0, wall = 0, ctlWorst = 0, ctlWaited = 0; };

// One SetCurse + Report a "frame" until `done` or `maxMs`, and the same work on a lock of its own
// (the control: what the machine and the scan's memory traffic cost without the patcher's lock).
Frames Present(ParamPatcher& patcher, const std::atomic<bool>& done, double maxMs) {
    Frames f;
    abyss_curse::Spec spec{}, ctlSpec{};
    std::recursive_mutex ctlMutex;
    const std::string ctlReport(120, 'x');
    const auto start = Clock::now();
    while (!done && Ms(Clock::now() - start) < maxMs) {
        auto t0 = Clock::now();
        { std::lock_guard<std::recursive_mutex> l(ctlMutex); ctlSpec = spec; }
        { std::lock_guard<std::recursive_mutex> l(ctlMutex); std::string copy = ctlReport; (void)copy; }
        double w = Ms(Clock::now() - t0);
        f.ctlWaited += w;
        if (w > f.ctlWorst) f.ctlWorst = w;
        t0 = Clock::now();
        patcher.SetCurse(spec);
        (void)patcher.Report();
        w = Ms(Clock::now() - t0);
        f.waited += w;
        if (w > f.worst) f.worst = w;
        ++f.calls;
        Sleep(1);
    }
    f.wall = Ms(Clock::now() - start);
    return f;
}

// Resident pages of [base, base + size) (K32QueryWorkingSetEx, 4096 pages per query).
size_t ResidentBytes(unsigned char* base, size_t size) {
    struct Block { void* va; ULONG_PTR attributes; };
    using Fn = BOOL(WINAPI*)(HANDLE, PVOID, DWORD);
    static const Fn query = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32QueryWorkingSetEx"));
    if (!query) return size_t(-1);
    static Block blocks[4096];
    size_t resident = 0;
    for (size_t off = 0; off < size; off += sizeof blocks / sizeof *blocks * 4096) {
        const size_t n = (std::min)(sizeof blocks / sizeof *blocks, (size - off) / 4096);
        for (size_t i = 0; i < n; ++i) blocks[i] = {base + off + i * 4096, 0};
        if (!query(GetCurrentProcess(), blocks, DWORD(n * sizeof(Block)))) return size_t(-1);
        for (size_t i = 0; i < n; ++i) resident += (blocks[i].attributes & 1) ? 4096 : 0;
    }
    return resident;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    size_t regionMb = 1024, untouchedMb = 0;
    bool noSpEffect = false, trimOne = false;
    for (int i = 2; i < argc; ++i) {
        if (!wcscmp(argv[i], L"--no-speffect")) noSpEffect = true;
        else if (!wcscmp(argv[i], L"--trim-one")) trimOne = true;
        else if (!wcscmp(argv[i], L"--untouched") && i + 1 < argc) untouchedMb = size_t(_wtoi(argv[++i]));
        else regionMb = size_t(_wtoi(argv[i]));
    }
    if (regionMb < 64 || regionMb > 4096 || untouchedMb > 4096) return 2;
    const size_t regionSize = regionMb << 20;
    auto* region = (unsigned char*)VirtualAlloc(nullptr, regionSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!region) return 3;
    for (size_t i = 0; i < regionSize; i += 4096) region[i] = 1;   // every page resident
    // Above the tables, so the top-down scan meets it first; committed like a game heap, never touched.
    auto* untouched = untouchedMb ? (unsigned char*)VirtualAlloc(nullptr, untouchedMb << 20,
        MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN, PAGE_READWRITE) : nullptr;
    if (untouchedMb && (!untouched || untouched < region)) return 3;
    size_t at = regionSize / 3, tableAt[abyss::kManagedParamCount]{};
    int index = -1;
    for (auto name : abyss::kManagedParamNames) {
        ++index;
        if (noSpEffect && !strcmp(name, "SpEffectParam")) continue;
        FILE* f = nullptr;
        const std::wstring path = std::wstring(argv[1]) + L"\\" + std::wstring(name, name + strlen(name)) + L".param";
        if (_wfopen_s(&f, path.c_str(), L"rb") || !f) { VirtualFree(region, 0, MEM_RELEASE); return 4; }
        _fseeki64(f, 0, SEEK_END);
        const size_t size = size_t(_ftelli64(f));
        _fseeki64(f, 0, SEEK_SET);
        at = (at + 15) & ~size_t(15);
        if (at > regionSize || size > regionSize - at || fread(region + at, 1, size, f) != size) {
            fclose(f); VirtualFree(region, 0, MEM_RELEASE); return 5;
        }
        fclose(f);
        tableAt[index] = at;
        at += size + 4096;
    }
    // Unlocking pages that are not locked takes them out of the working set (they stay in memory, on standby).
    bool trimmedOut = false;
    if (trimOne) {
        unsigned char* page = region + (tableAt[1] & ~size_t(4095));
        VirtualUnlock(page, 4096);
        trimmedOut = ResidentBytes(page, 4096) == 0;
    }
    timeBeginPeriod(1);
    // Like a render thread, the "frame" loop outranks the machine's other work (a 4-core box at 100 % load
    // preempted it for 100+ ms mid-call); the worker stays normal like LocateThread. What's left is the lock.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    ParamPatcher patcher;
    std::atomic<bool> done = false;
    const Frames idle = Present(patcher, done, 500);   // the machine's own stalls, no scan
    bool located = false;
    unsigned scans = 0;
    double locateMs = 0;
    std::thread worker([&] {
        const auto t0 = Clock::now();
        do { located = patcher.Locate(); ++scans; } while ((noSpEffect || trimOne) && !located && Ms(Clock::now() - t0) < 2000);
        locateMs = Ms(Clock::now() - t0);
        done = true;
    });
    const Frames scan = Present(patcher, done, 60000);
    worker.join();
    timeEndPeriod(1);
    const double blockedPct = scan.wall > 0 ? 100.0 * scan.waited / scan.wall : 100.0;
    const double ctlPct = scan.wall > 0 ? 100.0 * scan.ctlWaited / scan.wall : 100.0;
    // the old code waits out nearly every scan (~90-100 %); the adopt step after a found scan holds the lock briefly
    const double limitPct = noSpEffect ? 5.0 : 25.0;
    // what the scans brought into the untouched block (a page or two of false candidates at most)
    const size_t untouchedResident = untouched ? ResidentBytes(untouched, untouchedMb << 20) : 0;
    bool ok = located == !noSpEffect && blockedPct < limitPct && scan.calls >= (noSpEffect ? 100u : 10u) &&
              (!noSpEffect || scans >= 3) && untouchedResident <= (size_t(1) << 20) && (!trimOne || (trimmedOut && scans == 2));
    bool applied = false, restored = false;
    if (ok && located) {   // the adopted tables still patch and restore
        abyss::Layers layers{};
        for (size_t i = 0; i < abyss::kOptionCount; ++i) layers[i] = abyss::MaxLayer(i);
        applied = patcher.Apply(layers, false);
        patcher.Restore();
        restored = !patcher.Applied() && patcher.LastRestoreSkipped() == 0;
        ok = applied && restored;
    }
    fprintf(stderr, "%s\n", patcher.Report().c_str());
    printf("{\"status\":\"%s\",\"regionMb\":%zu,\"noSpEffect\":%s,\"located\":%s,\"scans\":%u,\"locateMs\":%.1f,"
           "\"idleCalls\":%u,\"idleWorstMs\":%.3f,\"scanCalls\":%u,\"scanWorstMs\":%.3f,\"blockedPct\":%.2f,"
           "\"controlWorstMs\":%.3f,\"controlPct\":%.2f,\"limitPct\":%.0f,\"applied\":%s,\"restored\":%s,"
           "\"untouchedMb\":%zu,\"untouchedResidentKb\":%zu,\"trimOne\":%s,\"trimmedOut\":%s}\n",
           ok ? "PASS" : "FAIL", regionMb, noSpEffect ? "true" : "false", located ? "true" : "false", scans, locateMs,
           idle.calls, idle.worst, scan.calls, scan.worst, blockedPct, scan.ctlWorst, ctlPct, limitPct,
           applied ? "true" : "false", restored ? "true" : "false", untouchedMb, untouchedResident >> 10,
           trimOne ? "true" : "false", trimmedOut ? "true" : "false");
    if (untouched) VirtualFree(untouched, 0, MEM_RELEASE);
    VirtualFree(region, 0, MEM_RELEASE);
    return ok ? 0 : 7;
}

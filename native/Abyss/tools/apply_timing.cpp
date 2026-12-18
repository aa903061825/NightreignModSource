// Times ParamPatcher::Apply/Restore with the PARAM blobs placed inside one large committed, touched
// region - like the game's heap - where every VirtualQuery has to walk the region's pages.
// usage: abyss_apply_timing <regulation-bin dir> [region MB]
#include "param_patch.h"
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    size_t regionMb = argc > 2 ? _wtoi(argv[2]) : 64;
    if (regionMb < 64 || regionMb > 4096) return 2;
    size_t regionSize = regionMb << 20;
    auto* region = (unsigned char*)VirtualAlloc(nullptr, regionSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!region) return 3;
    for (size_t i = 0; i < regionSize; i += 4096) region[i] = 1;  // make every page resident
    size_t at = regionSize / 3;
    for (auto name : abyss::kManagedParamNames) {
        FILE* f = nullptr;
        std::wstring path = std::wstring(argv[1]) + L"\\" + std::wstring(name, name + strlen(name)) + L".param";
        if (_wfopen_s(&f, path.c_str(), L"rb") || !f) { VirtualFree(region, 0, MEM_RELEASE); return 4; }
        _fseeki64(f, 0, SEEK_END);
        size_t size = (size_t)_ftelli64(f);
        _fseeki64(f, 0, SEEK_SET);
        at = (at + 15) & ~size_t(15);
        if (at > regionSize || size > regionSize - at || fread(region + at, 1, size, f) != size) {
            fclose(f); VirtualFree(region, 0, MEM_RELEASE); return 5;
        }
        fclose(f);
        at += size + 4096;
    }
    ParamPatcher patcher;
    if (!patcher.Locate()) { fputs(patcher.Report().c_str(), stderr); VirtualFree(region, 0, MEM_RELEASE); return 6; }
    using clock = std::chrono::steady_clock;
    auto t0 = clock::now();
    abyss::Layers layers{};
    for (size_t i = 0; i < abyss::kOptionCount; ++i) layers[i] = abyss::MaxLayer(i);
    const bool applied = patcher.Apply(layers, false);
    auto t1 = clock::now();
    patcher.Restore();
    auto t2 = clock::now();
    const bool restored = !patcher.Applied() && patcher.LastRestoreSkipped() == 0;
    fprintf(stderr, "%s\n", patcher.Report().c_str());
    printf("{\"status\":\"%s\",\"regionMb\":%zu,\"tables\":%zu,\"applyMs\":%.3f,\"restoreMs\":%.3f,\"gameplayVerified\":false}\n",
           applied && restored ? "PASS" : "FAIL", regionMb, size_t(abyss::kManagedParamCount),
           std::chrono::duration<double, std::milli>(t1 - t0).count(), std::chrono::duration<double, std::milli>(t2 - t1).count());
    VirtualFree(region, 0, MEM_RELEASE);
    return applied && restored ? 0 : 7;
}

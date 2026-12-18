// 加载真正构建出来的 DLL 跑离线自检：验证的是交付物本身，不是另一份副本。
// usage: DllHost.exe <dll> <evidence-directory> [本机测试服地址]
#include <windows.h>
#include <cstdio>
#include <string>

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        std::printf("FAIL usage: DllHost.exe <dll> <evidence-directory>\n");
        return 2;
    }
    if (!SetEnvironmentVariableW(L"DEATHBOX_OFFLINE_SELFTEST", L"1")) {
        std::printf("FAIL cannot set DEATHBOX_OFFLINE_SELFTEST\n");
        return 2;
    }
    SetEnvironmentVariableW(L"ELDENNR_LOBBY_URL", nullptr);
    const HMODULE module = LoadLibraryW(argv[1]);
    if (!module) {
        std::printf("FAIL LoadLibrary error=%lu\n", GetLastError());
        return 2;
    }
    using VersionFn = unsigned(__cdecl*)();
    using SelfTestFn = int(__cdecl*)(const wchar_t*);
    auto version = reinterpret_cast<VersionFn>(GetProcAddress(module, "DeathBoxRecordVersion"));
    auto selfTest = reinterpret_cast<SelfTestFn>(GetProcAddress(module, "DeathBoxSelfTestW"));
    if (!version || !selfTest) {
        std::printf("FAIL missing exports\n");
        return 2;
    }
    const unsigned recordVersion = version();
    const int result = selfTest(argv[2]);
    std::printf("ACTUAL_DLL recordVersion=%u selfTest=%d\n", recordVersion, result);
    if (result <= 0) {
        std::printf("FAIL offline selftest returned %d\n", result);
        return 1;
    }
    std::printf("RESULT pass=%d\n", result);
    if (argc >= 4) {
        using NetTestFn = int(__cdecl*)(const wchar_t*);
        auto netTest = reinterpret_cast<NetTestFn>(GetProcAddress(module, "DeathBoxNetTestW"));
        if (!netTest || !SetEnvironmentVariableW(L"ELDENNR_LOBBY_URL", argv[3])) {
            std::printf("FAIL missing DeathBoxNetTestW\n");
            return 2;
        }
        std::wstring folder = argv[2];
        folder += L"\\net";
        const int drawn = netTest(folder.c_str());
        std::printf("ACTUAL_DLL netTest=%d\n", drawn);
        if (drawn <= 0) {
            std::printf("FAIL local-server network test returned %d\n", drawn);
            return 1;
        }
        std::printf("RESULT net_drawn=%d\n", drawn);
    }
    return 0;
}

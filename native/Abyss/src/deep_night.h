// Local DeepNight provider. No network, event-flag writes, save writes or nrsc patches.
#pragma once
#include <cstdint>
#include <string>
namespace abyss_deepnight {
using LogFn=void(*)(const char*,...);
struct ModuleView { std::uintptr_t base{}; std::wstring path; };
struct Stats { bool active{},gameIdentityMatched{}; std::uint64_t availability{},grade{},rotation{},unlock{},rotationRejected{}; };
// Install is also used by the isolated mapped-image fixture. It never initializes
// a loaded image or calls its entry point. MinHook is initialized by the caller.
bool Install(const ModuleView& game,const ModuleView& nrsc,LogFn log);
// Restore only our own patches. Keep trampolines alive for in-flight callbacks;
// this provider is installed at most once per process, like the existing plugin.
bool Disable();
bool Ready() noexcept;
// Depth 1..5 the grade getter reports while the provider is active (default 5).
void SetLevel(std::uint32_t level) noexcept;
std::uint32_t Level() noexcept;
const char* StatusText() noexcept;
Stats ReadStats() noexcept;
void Start(LogFn log); // module discovery and hashing run outside the game/render threads
void ReportCoreSetterOwner(LogFn log); // read-only, only after the exact game hash matched
bool FileSha256(const std::wstring& path,std::string& digest);
}

#include "ui_dispatch_guard.hpp"
#include "MinHook.h"
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include <cstdio>

namespace nr_ui_dispatch {
namespace {
constexpr std::uint8_t kSite[] = {0x48,0x8b,0x01,0xe9,0x6e,0x0e,0x71,0x00};
constexpr std::uint8_t kOwner[] = {0x49,0x8b,0x8e,0x20,0x14,0x00,0x00};
constexpr std::uint8_t kCall[] = {0xff,0x90,0xd0,0x00,0x00,0x00};
constexpr std::uint8_t kContinue[] = {0x4c,0x8b,0xb4,0x24,0x80,0x00,0x00,0x00};
// Inherited frame from the exact game's 0x7b8bd0..0x7b95cd function.
// The thunk has no prologue; apply every unwind operation at every offset.
constexpr std::uint8_t kInheritedUnwind[] = {
  0x01,0x00,0x0e,0x00,
  0x00,0x88,0x02,0x00, 0x00,0x78,0x03,0x00,
  0x00,0x68,0x04,0x00, 0x00,0x64,0x0f,0x00,
  0x00,0x54,0x0e,0x00, 0x00,0x34,0x0d,0x00,
  0x00,0x92,0x00,0x70};
constexpr std::uint8_t kOriginalUnwind[] = {
  0x01,0x31,0x0e,0x00,
  0x31,0x88,0x02,0x00, 0x2b,0x78,0x03,0x00,
  0x19,0x68,0x04,0x00, 0x14,0x64,0x0f,0x00,
  0x14,0x54,0x0e,0x00, 0x14,0x34,0x0d,0x00,
  0x14,0x92,0x10,0x70};
const char* g_status = "not_installed";
volatile LONG g_installed = 0;
std::uint8_t* g_live_storage = nullptr;

void* InstallAtSite(void* site, std::uintptr_t call, std::uintptr_t continuation) {
  // Reuse the project's MinHook thread-suspension transaction.
  const auto initialized = MH_Initialize();
  if (initialized != MH_OK && initialized != MH_ERROR_ALREADY_INITIALIZED) {
    g_status = "refused_minhook_init"; return nullptr;
  }
  auto* memory = static_cast<std::uint8_t*>(VirtualAlloc(
      nullptr, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  if (!memory) {g_status = "refused_allocation"; return nullptr;}
  BuildThunk(memory, call, continuation);
  std::memcpy(memory + 256, kInheritedUnwind, sizeof(kInheritedUnwind));
  auto* table = reinterpret_cast<RUNTIME_FUNCTION*>(memory + 4096);
  table->BeginAddress = 0; table->EndAddress = static_cast<DWORD>(kThunkSize);
  table->UnwindData = 256;
  DWORD previous_protection = 0;
  bool registered = false;
  bool created = false;
  void* unused_trampoline = nullptr;
  if (VirtualProtect(memory, 4096, PAGE_EXECUTE_READ, &previous_protection) &&
      FlushInstructionCache(GetCurrentProcess(), memory, 4096) &&
      (registered = RtlAddFunctionTable(table, 1,
          reinterpret_cast<DWORD64>(memory)) != FALSE) &&
      (created = MH_CreateHook(site, memory, &unused_trampoline) == MH_OK) &&
      MH_EnableHook(site) == MH_OK) {
    // Process-lifetime ownership; no game-time unload or blanket uninitialize.
    g_status = "enabled_null_dispatch_guard_v1";
    g_live_storage = memory;
    InterlockedExchange(&g_installed, 1);
    return memory;
  }
  if (created) MH_RemoveHook(site);
  if (registered) RtlDeleteFunctionTable(table);
  VirtualFree(memory, 0, MEM_RELEASE);
  g_status = "refused_hook_install";
  return nullptr;
}
}

void BuildThunk(std::uint8_t* bytes, std::uintptr_t call, std::uintptr_t continuation) {
  // R11 is the Windows x64 volatile scratch register, not a call argument.
  // Use mod=01 indirect jumps: mod=00 jumps are interpreted as epilogues
  // by RtlVirtualUnwind, which would incorrectly pop this inherited frame.
  // No stack writes, allocations, calls or flag changes occur in this thunk.
  const std::uint8_t code[kThunkSize] = {
    0xe3,0x16, 0x48,0x8b,0x01,
    0x4c,0x8d,0x1d,4,0,0,0, 0x41,0xff,0x63,0,
    0,0,0,0,0,0,0,0,
    0x4c,0x8d,0x1d,4,0,0,0, 0x41,0xff,0x63,0,
    0,0,0,0,0,0,0,0};
  std::memcpy(bytes, code, sizeof(code));
  std::memcpy(bytes + 16, &call, sizeof(call));
  std::memcpy(bytes + 35, &continuation, sizeof(continuation));
}

bool Install(std::uintptr_t game_base) {
  if (InterlockedCompareExchange(&g_installed, 0, 0) != 0) return true;
  if (!game_base || game_base != reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))) {
    g_status = "refused_process"; return false;
  }
  wchar_t path[MAX_PATH]{};
  if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) {g_status="refused_process"; return false;}
  const auto* leaf = wcsrchr(path, L'\\'); leaf = leaf ? leaf + 1 : path;
  if (_wcsicmp(leaf, L"nightreign.exe") != 0) {g_status="refused_process"; return false;}
  __try {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(game_base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(game_base + dos->e_lfanew);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt->FileHeader.TimeDateStamp != 0x69e0dc2a ||
        nt->OptionalHeader.SizeOfImage != 0x7c5d600 ||
        std::memcmp(reinterpret_cast<void*>(game_base+kSiteRva),kSite,sizeof(kSite)) ||
        std::memcmp(reinterpret_cast<void*>(game_base+0x7b8e2d),kOwner,sizeof(kOwner)) ||
        std::memcmp(reinterpret_cast<void*>(game_base+kCallRva),kCall,sizeof(kCall)) ||
        std::memcmp(reinterpret_cast<void*>(game_base+kContinueRva),kContinue,sizeof(kContinue)) ||
        std::memcmp(reinterpret_cast<void*>(game_base+0x35486c8),kOriginalUnwind,sizeof(kOriginalUnwind))) {
      g_status="refused_image_or_hook_conflict"; return false;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {g_status="refused_unreadable_image"; return false;}
  return InstallAtSite(reinterpret_cast<void*>(game_base+kSiteRva),
      game_base+kCallRva,game_base+kContinueRva) != nullptr;
}
const char* Status() {return g_status;}
#ifdef ELDENNR_UI_GUARD_TESTING
void* InstallFixture(void* site, std::uintptr_t call, std::uintptr_t continuation) {
  return InstallAtSite(site, call, continuation);
}
bool UnwindFixture(void* thunk) {
  auto* mem = static_cast<std::uint8_t*>(thunk);
  auto* table = reinterpret_cast<RUNTIME_FUNCTION*>(mem+4096);
  for (DWORD offset : {0u,2u,5u,12u,24u,31u}) {
    alignas(16) std::uint8_t stack[256]{};
    auto store = [&](std::size_t at, std::uint64_t value){std::memcpy(stack+at,&value,8);};
    store(0x50,0x111); store(0x58,0x12345678); store(0x68,0x222);
    store(0x70,0x333); store(0x78,0x444);
    store(0x40,0x666); store(0x48,0x667); store(0x30,0x777); store(0x38,0x778);
    store(0x20,0x888); store(0x28,0x889);
    CONTEXT context{}; context.ContextFlags=CONTEXT_FULL;
    context.Rsp=reinterpret_cast<DWORD64>(stack); context.Rip=reinterpret_cast<DWORD64>(mem)+offset;
    PVOID handler=nullptr; DWORD64 frame=0;
    RtlVirtualUnwind(UNW_FLAG_NHANDLER,reinterpret_cast<DWORD64>(mem),context.Rip,
        table,&context,&handler,&frame,nullptr);
    std::printf("UNWIND offset=%lu rip=%llx rspDelta=%llx rdi=%llx rbx=%llx rbp=%llx rsi=%llx xmm6=%llx/%llx xmm7=%llx/%llx xmm8=%llx/%llx\n",offset,context.Rip,context.Rsp-reinterpret_cast<DWORD64>(stack),context.Rdi,context.Rbx,context.Rbp,context.Rsi,context.Xmm6.Low,context.Xmm6.High,context.Xmm7.Low,context.Xmm7.High,context.Xmm8.Low,context.Xmm8.High);
    if (context.Rip!=0x12345678 || context.Rsp!=reinterpret_cast<DWORD64>(stack)+0x60 ||
        context.Rdi!=0x111 || context.Rbx!=0x222 || context.Rbp!=0x333 || context.Rsi!=0x444 ||
        context.Xmm6.Low!=0x666 || context.Xmm6.High!=0x667 ||
        context.Xmm7.Low!=0x777 || context.Xmm7.High!=0x778 ||
        context.Xmm8.Low!=0x888 || context.Xmm8.High!=0x889) return false;
  }
  return true;
}
#endif
}
extern "C" __declspec(dllexport) unsigned RevenantFixUiDispatchGuardContractV1() {
  return std::strcmp(nr_ui_dispatch::Status(),"enabled_null_dispatch_guard_v1")==0 ? 1u : 0u;
}

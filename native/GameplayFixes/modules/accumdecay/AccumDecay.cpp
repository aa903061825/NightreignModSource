#include "ModuleHost.h"
#include "HookOwnership.h"
#include "Decay.h"
#include <intrin.h>
#include <cstring>

namespace accum_decay {
constexpr unsigned owner = gameplay_hooks::AccumDecay;
using Update = unsigned char (*)(Manager*,float,unsigned char);
using Write = void (*)(Descriptor*,int);
using Read = int (*)(Slots*,unsigned);
static Update update;
static Write write;
static Read read;
static const void *periodicReturn, *thresholdReturn;
static thread_local Round* current;

static unsigned char UpdateHook(Manager* manager, float dt, unsigned char mode) {
    Round round(manager,dt,mode);
    Round* const outer = current;
    current = &round;
    // Returning inside __try makes MSVC emit _local_unwind on every update.
    unsigned char result;
    __try {
        result = update(manager,dt,mode);
    } __finally {
        current = outer;
    }
    return result;
}

static void WriteHook(Descriptor* d, int delta) {
    if (delta < 0 && _ReturnAddress() == periodicReturn && current) {
        int amount;
        __try {
            amount = decide(*current,*d,delta);
        } __except(EXCEPTION_EXECUTE_HANDLER) {
            amount = delta; // original write is outside SEH, never replay a partially executed write
        }
        if (!amount) return;
        delta = amount;
    }
    write(d,delta);
}

// Only +50DBD5 calls the getter in this image. Sampling on a real comparison
// (not on a reset-only row) also handles a zero-delta tier before the first
// debit and a native result write between listeners. No second list walk.
extern "C" int AccumRead(Slots*,unsigned);
extern "C" int AccumSample(Slots* slots, unsigned i, const Descriptor* d, const void* caller) {
    Round* const pass = current;
    if (caller != thresholdReturn || !pass || i >= 10 || pass->manager->slots != slots ||
        !d || d->slots != slots || d->index != i || !d->listens())
        return read(slots,i);
    const unsigned bit = 1u << i;
    if (!(pass->seen & bit)) {
        pass->sample[i] = read(slots,i);
        pass->seen |= bit;
    }
    return pass->sample[i];
}

// Exact image and ABI checks, also used by the offline native replay.
constexpr DWORD kUpdate = 0x50acd0, kWrite = 0x50db20, kRead = 0x50e570;
constexpr DWORD kPeriodicReturn = 0x511bff, kThresholdReturn = 0x50dbda;
struct Signature {
    DWORD rva;
    const char* bytes;
    size_t size;
};
template<size_t N>
constexpr Signature sig(DWORD rva, const char (&bytes)[N]) { return {rva,bytes,N-1}; }

constexpr Signature guards[] = {
    sig(kUpdate,"\x40\x53\x55\x57\x41\x56\x48\x83\xec\x58\x48\x8b\x51\x28\x45\x32\xf6"),
    sig(kWrite, "\x48\x8b\x01\x48\x85\xc0\x74\x0e\x44\x8b\xc2\x8b\x51\x20\x48\x8b\xc8\xe9\x0a\x07\x00\x00\xc3"),
    sig(kRead,  "\x40\x53\x48\x83\xec\x20\x48\x8b\xd9\x85\xd2\x78\x4d\x48\x89\x7c\x24\x30"),
    sig(0x50aea8,"\x0f\x28\xde\x0f\x28\xd7\x41\x0f\x28\xc8\x48\x8b\xcb\xe8\xc6\x6c\x00\x00"),
    sig(0x50aeeb,"\x48\x8b\x5b\x38\x48\x85\xdb\x0f\x85\xd9\xfe\xff\xff"),
    sig(0x511bf1,"\x0f\x2f\x7b\x54\x72\x0e\x48\x8b\xcb\xe8\x21\x01\x00\x00\x0f\xb6\x4b\x7c\xeb\x04"),
    sig(0x511d42,"\xf3\x0f\x10\x40\x0c\xeb\x03\x0f\x57\xc0\xf3\x0f\x58\x41\x54\xf3\x0f\x11\x41\x54\xe8\x05\xfc\x98\x00"),
    sig(0x511d67,"\x8b\x90\x84\x01\x00\x00\x48\x8d\x4b\x10\x48\x83\xc4\x20\x5b\xe9\xa5\xbd\xff\xff"),
    sig(0x511c1b,"\xf3\x0f\x10\x43\x54\x0f\x2f\xc7\x76\x09\xf3\x0f\x5c\xc6\xf3\x0f\x11\x43\x54"),
    sig(0x511cdd,"\x48\x8d\x4b\x10\xe8\xca\xbe\xff\xff\x80\x63\x7c\xfb"),
    sig(0x50dbb6,"\x8b\x51\x20\x48\x8b\xd9\x85\xd2\x0f\x88\xa5\x00\x00\x00\x48\x8b\x09\x48\x85\xc9\x0f\x84\x99\x00\x00\x00\x48\x89\x7c\x24\x30\xe8\x96\x09\x00\x00\x8b\xf8\x8b\x43\x08"),
    sig(0x50e286,"\x8b\x0c\xb8\x48\x8d\x14\xb8\x33\xc0\x03\xce\x0f\x49\xc1\x89\x02"),
};
static bool supported(const BYTE* base) noexcept {
    __try {
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew != 0x1b8) return false;
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        return nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
            nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
            nt->FileHeader.TimeDateStamp == 0x69e0dc2a && nt->OptionalHeader.SizeOfImage == 0x7c5d600;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static DWORD mismatch(const BYTE* base) noexcept {
    for (const auto& g : guards) {
        const BYTE* p = base + g.rva;
        MEMORY_BASIC_INFORMATION info{};
        if (!VirtualQuery(p,&info,sizeof(info)) || info.State != MEM_COMMIT ||
            info.Protect & (PAGE_GUARD | PAGE_NOACCESS) ||
            !(info.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) ||
            p + g.size > static_cast<BYTE*>(info.BaseAddress) + info.RegionSize) return g.rva;
        __try {
            if (std::memcmp(p,g.bytes,g.size)) return g.rva;
        } __except(EXCEPTION_EXECUTE_HANDLER) { return g.rva; }
    }
    return 0;
}

static bool install(BYTE* base) noexcept {
    if (!supported(base)) {
        gameplay_host::Log(owner,"REFUSED|reason=image");
        return false;
    }
    if (const DWORD at = mismatch(base)) {
        gameplay_host::Log(owner,"REFUSED|reason=native_bytes|code_is_rva",at);
        return false;
    }
    struct Hook { DWORD rva; void* detour; void** original; };
    const Hook hooks[] = {
        {kRead,reinterpret_cast<void*>(&AccumRead),reinterpret_cast<void**>(&read)},
        {kWrite,reinterpret_cast<void*>(&WriteHook),reinterpret_cast<void**>(&write)},
        // Enable last. Both earlier detours forward unchanged without a round.
        {kUpdate,reinterpret_cast<void*>(&UpdateHook),reinterpret_cast<void**>(&update)}
    };
    periodicReturn = base + kPeriodicReturn;
    thresholdReturn = base + kThresholdReturn;
    MH_STATUS status = gameplay_hooks::Initialize(owner);
    if (status != MH_OK) {
        gameplay_host::Log(owner,"REFUSED|reason=initialize",status);
        return false;
    }
    for (const auto& h : hooks) {
        status = gameplay_hooks::Create(owner,base+h.rva,h.detour,h.original);
        if (status != MH_OK) break;
    }
    const DWORD changed = mismatch(base);
    if (status == MH_OK && !changed) {
        for (const auto& h : hooks) {
            status = gameplay_hooks::Enable(owner,base+h.rva,true);
            if (status != MH_OK) break;
        }
        if (status == MH_OK) {
            gameplay_host::Log(owner,"INSTALLED|manager=50acd0|write=50db20|threshold_read=50e570");
            return true;
        }
    }
    gameplay_host::Log(owner,changed ? "REFUSED|reason=changed|code_is_rva" : "REFUSED|reason=hook",
                       changed ? changed : static_cast<DWORD>(status));
    if (gameplay_hooks::Uninitialize(owner) != MH_OK) gameplay_host::Log(owner,"ROLLBACK_FAILED");
    return false;
}
#ifndef ACCUM_TEST
static DWORD WINAPI worker(void*) {
    return install(reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr))) ? 0 : 1;
}
#endif
} // namespace accum_decay

#ifndef ACCUM_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        HANDLE thread = CreateThread(nullptr,0,accum_decay::worker,nullptr,0,nullptr);
        if (!thread) return FALSE;
        CloseHandle(thread);
    }
    return TRUE;
}
#endif

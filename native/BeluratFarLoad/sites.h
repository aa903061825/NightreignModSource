#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <cstdint>
#include <cstring>

using Byte=unsigned char;
extern "C" {
    void EnterGate();
    void StayGate();
    void *EnterYes, *EnterNo, *StayYes, *StayNo;
    volatile LONG Active=0;
}
namespace sites {
struct Anchor { DWORD rva; const char *bytes; size_t length; };
#define AT(addr,seq) {addr,seq,sizeof(seq)-1}
constexpr Anchor anchors[]={
    AT(0x64aec0,"\x40\x55\x53\x56\x57\x41\x55\x41\x56\x41\x57\x48\x8d\xac\x24\xc0\xfe\xff\xff\x48\x81\xec\x40\x02\x00\x00"),
    AT(0x64b0fa,"\xe8\x71\xa1\xff\xff"),
    AT(0x64b10a,"\xe8\x91\xa3\xff\xff"),
    AT(0x64b18e,"\xf3\x45\x0f\x59\xe4"),
    AT(0x64b1d0,"\x8b\x43\x20\x48\x8d\x4c\x24\x3c\x48\x8b\x73\x28\x89\x44\x24\x3c\xe8\x5b\xc5\x02\x00\x8b\x54\x24\x3c"),
    AT(0x64b2aa,"\xc6\x44\x24\x30\x00"),
    AT(0x64b2d7,"\xf3\x45\x0f\x59\xd7"),
    AT(0x64b312,"\xe9\xb5\x06\x50\x06"),
    AT(0x6b4ba24,"\xf3\x0f\x59\xc9\xf3\x0f\x59\xc0\xf3\x0f\x58\xc8\x44\x0f\x2f\xd1\x0f\x83\x46\xf9\xaf\xf9\xe9\x3c\xf9\xaf\xf9"),
    AT(0x64b37b,"\xc6\x44\x24\x30\x01\x41\x80\xbe\xe1\x07\x00\x00\x00"),
    AT(0x64b3f5,"\xc6\x44\x24\x30\x00"),
    AT(0x756bce3,"\x89\x4c\x24\x74\x48\x8d\x4c\x24\x78\xe9\xcf\xf8\x0d\xf9"),
    AT(0x64b5c0,"\xe8\xdb\x01\x06\x00\x49\x8b\xbe\x78\x05\x00\x00\x8b\x44\x24\x78"),
    AT(0x6ab96d,"\x41\x89\x0e"),
    AT(0x64b62f,"\xc6\x44\x24\x30\x00"),
    AT(0x64b68c,"\xe8\xbf\xe8\xac\xff\x90\xe9\xea\x4c\xee\x06"),
    AT(0x75303d9,"\xf3\x0f\x59\xc9\xf3\x0f\x59\xc0\xf3\x0f\x58\xc8\x44\x0f\x2f\xe1\x0f\x82\x11\xb3\x11\xf9\xe9\x07\xb3\x11\xf9"),
    AT(0x64b6fb,"\xc6\x44\x24\x30\x01\x41\x80\xbe\xe1\x07\x00\x00\x00"),
    AT(0x64b839,"\xc6\x44\x24\x30\x01"),
    AT(0x64b873,"\xc6\x44\x24\x30\x01"),
};
#undef AT

bool matches(const Byte* base) {
    __try {
        const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (!dos || dos->e_magic!=IMAGE_DOS_SIGNATURE || ULONG(dos->e_lfanew)>0x1000) return false;
        const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
        if (nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
            nt->FileHeader.TimeDateStamp!=0x69e0dc2a || nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
            nt->OptionalHeader.SizeOfImage!=0x7c5d600) return false;
        for (auto& a:anchors) if (memcmp(base+a.rva,a.bytes,a.length)) return false;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}

// File identity check adapted from the sibling BeluratPrefetch loader.
bool identity(const wchar_t* path) {
    constexpr Byte expected[32]={
        0x95,0x45,0xe8,0x73,0x29,0x19,0xbb,0x6a,0x63,0x90,0x4c,0xb7,0x32,0x23,0x64,0x1b,
        0x3c,0x4f,0x9a,0x67,0x86,0x9b,0xe5,0x72,0x26,0x12,0xac,0xca,0x41,0x3e,0x8b,0x3a};
    HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
                         OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if (f==INVALID_HANDLE_VALUE) return false;
    BCRYPT_ALG_HANDLE alg=nullptr;
    BCRYPT_HASH_HANDLE hash=nullptr;
    LARGE_INTEGER len{};
    Byte buf[64*1024],result[32];
    bool ok=GetFileSizeEx(f,&len) && len.QuadPart==118835320 &&
            BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
            BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0;
    while(ok && len.QuadPart>0) {
        DWORD got=0;
        ok=ReadFile(f,buf,sizeof(buf),&got,nullptr) && got && BCryptHashData(hash,buf,got,0)>=0;
        len.QuadPart-=got;
    }
    ok=ok && !len.QuadPart && BCryptFinishHash(hash,result,32,0)>=0 && !memcmp(result,expected,32);
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    CloseHandle(f);
    return ok;
}

// One RX allocation holds both relays at the same low 16 bits as their
// respective original destinations. Only an aligned displacement word changes.
struct Patch {
    Byte* base{};
    Byte* relays{};
    struct Word {
        DWORD rva;
        SHORT before;
        SHORT after;
        bool live;
    } words[2]={{0x75303f2,0xf911-0x10000,0,false},{0x6b4ba38,0xf9af-0x10000,0,false}};
    bool prepare() {
        const uintptr_t origin=uintptr_t(base)+0x640000;
        if (origin & 65535) return false;
        for (int k=1;k<0x7000 && !relays;++k) {
            for (int sign=-1;sign<=1;sign+=2) {
                const uintptr_t p=origin+intptr_t(k)*sign*65536;
                MEMORY_BASIC_INFORMATION m{};
                if (!VirtualQuery((void*)p,&m,sizeof(m)) || m.State!=MEM_FREE) continue;
                relays=(Byte*)VirtualAlloc((void*)p,65536,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
                if (relays) break;
            }
        }
        if (!relays) return false;
        auto relay=[&](Word& w, DWORD low, void(*dest)()) {
            Byte* code=relays+low;
            // jmp qword ptr [rip+0] to resident MASM gate
            code[0]=0xff; code[1]=0x25;
            memcpy(code+6,&dest,sizeof(dest));
            const auto next=uintptr_t(base+w.rva+2);
            int32_t d=int32_t(uintptr_t(code)-next);
            memcpy(&w.after,reinterpret_cast<Byte*>(&d)+2,2);
            return next+intptr_t(d)==uintptr_t(code) && !memcmp(base+w.rva-2,&d,2) && w.before!=w.after;
        };
        DWORD old;
        if (!relay(words[0],0xb6fb,EnterGate) || !relay(words[1],0xb380,StayGate) ||
            !VirtualProtect(relays,65536,PAGE_EXECUTE_READ,&old) ||
            !FlushInstructionCache(GetCurrentProcess(),relays,65536)) return false;
        EnterYes=base+0x64b6fb; EnterNo=base+0x64b700;
        StayYes=base+0x64b380; StayNo=base+0x64b37b;
        return true;
    }
    bool change(Word& w,bool install) {
        auto p=reinterpret_cast<volatile SHORT*>(base+w.rva);
        DWORD prot,ignored;
        if (!VirtualProtect(base+w.rva,2,PAGE_EXECUTE_READWRITE,&prot)) return false;
        SHORT expected=install?w.before:w.after;
        bool ok=InterlockedCompareExchange16(p,install?w.after:w.before,expected)==expected;
        if (ok) {
            w.live=install;
            ok=!!FlushInstructionCache(GetCurrentProcess(),base+w.rva-4,6);
        }
        return VirtualProtect(base+w.rva,2,prot,&ignored) && ok;
    }
    bool install(Byte* image) {
        base=image;
        if (!matches(base) || !prepare() || !matches(base)) return false;
        // Active is still zero. Even a partial install takes both vanilla edges.
        if (change(words[0],true) && change(words[1],true)) return true;
        for (auto& w:words) if (w.live) change(w,false);
        return false;
    }
};
} // namespace sites


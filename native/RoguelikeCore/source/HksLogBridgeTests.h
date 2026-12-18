#pragma once
#ifdef NATIVE_SELFTEST
#include <string>
namespace hks_log_tests {
namespace bridge = hks_log;
inline unsigned calls{};
inline UP seenContext{}, seenState{};
inline int seenId{};
inline DWORD seenError{};
inline void __fastcall Original(UP context, int id, UP state) {
    seenContext=context; seenId=id; seenState=state; seenError=GetLastError(); ++calls;
}

inline int Exercise(U8* image) {
    // A sparse mock image, no game code loaded. Test guards separately before
    // substituting a recorder for the dispatcher and exercising both relay arms.
    auto commit = [&](UP rva) { return VirtualAlloc(image+rva,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr; };
    if (!commit(0) || !commit(bridge::Site) || !commit(0x3C0F0A8)) return 801;
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(image);
    dos->e_magic=IMAGE_DOS_SIGNATURE; dos->e_lfanew=0x100;
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(image+0x100);
    nt->Signature=IMAGE_NT_SIGNATURE; nt->FileHeader.Machine=IMAGE_FILE_MACHINE_AMD64;
    nt->OptionalHeader.Magic=IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    nt->OptionalHeader.SizeOfImage=resolve_observer_abi::ImageSize;
    if (!bridge::Guard()) return 802;
    nt->FileHeader.TimeDateStamp=resolve_observer_abi::Timestamp;
    auto* site=image+bridge::Site;
    std::memcpy(site,bridge::Tail.data(),8);
    for (const auto& s:bridge::Checks) {
        if (!commit(s.rva)) return 803;
        std::memcpy(image+s.rva,s.bytes,s.length);
    }
    if (bridge::Guard()) return 804;
    site[2]^=1;
    bridge::Install();
    if (site[2]!=(bridge::Tail[2]^1) || bridge::enabled.load()) return 805;
    site[2]^=1;
    for (const auto& s:bridge::Checks) {
        image[s.rva]^=1;
        if (!bridge::Guard() || std::memcmp(site,bridge::Tail.data(),8)) return 806;
        image[s.rva]^=1;
    }
    U8 stub[]{0xFF,0x25,0,0,0,0,0,0,0,0,0,0,0,0};
    const UP original=reinterpret_cast<UP>(&Original);
    std::memcpy(stub+6,&original,sizeof original);
    std::memcpy(image+bridge::Dispatch,stub,sizeof stub);
    DWORD old{};
    if (!VirtualProtect(site,4096,PAGE_EXECUTE_READ,&old) ||
        !FlushInstructionCache(GetCurrentProcess(),site,4096) || bridge::Publish()) return 807;
    if (std::memcmp(site+5,bridge::Tail.data()+5,3)) return 808;
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(site,&info,sizeof info) || info.Protect!=PAGE_EXECUTE_READ) return 809;
    static UP world[0x174E8/8+1]{};
    *reinterpret_cast<UP*>(image+0x3C0F0A8)=reinterpret_cast<UP>(world);
    UP actor=0x12345000;
    world[0x174E8/8]=actor;
    struct HksString { UP unused, length; U32 hash; char data[1100]; } str{};
    static_assert(offsetof(HksString,data)==0x14);
    UP slots[4]{3,0,4,reinterpret_cast<UP>(&str)};
    UP state[11]{};
    state[9]=reinterpret_cast<UP>(slots+4); state[10]=reinterpret_cast<UP>(slots);
    const auto entry=reinterpret_cast<bridge::Act>(site);
    const UP context=reinterpret_cast<UP>(&actor), vm=reinterpret_cast<UP>(state);
    bool passed=true;
    auto send = [&](int id,const char* value,UP arg) {
        str.length=std::strlen(value) | (1ULL<<62);
        strcpy_s(str.data,value);
        const unsigned before=calls;
        SetLastError(123);
        entry(context,id,arg);
        passed=passed && calls==before+1 && seenContext==context && seenId==id && seenState==arg && seenError==123;
    };
    send(9001,"R4_OTHER|wrong_act",vm);
    for (const char* value : {"SwordArtRequest 1","", "R4","r4_ART"," R4_AIR","X|R4_ART","R5_TEST"})
        send(9000,value,vm);
    send(9000,"R4_BAD",imageBase+0x80000); // reserved page
    state[9]-=16; send(9000,"R4_SHORT",vm); state[9]+=16;
    slots[2]=3; send(9000,"R4_NUMBER",vm); slots[2]=4;
    send(9000,"R4_ART|event=W_SwordArtsOneShot|art=382|raw=382",vm);
    actor=0x22222000;
    send(9000,"R4_ART|peer=1",vm);
    actor=0;
    send(9000,"R4_EXTRA|%s\r\nline",vm);
    actor=world[0x174E8/8];
    for (unsigned i=2; i<bridge::Limit; ++i) send(9000,"R4_ART|another=1",vm);
    for (unsigned i=0; i<12; ++i) send(9000,"R4_ART|over",vm);
    for (unsigned i=0; i<bridge::Limit+3; ++i) send(9000,"R4_AIR|id=1|f=52|phase=FIRE",vm);
    send(9000,"R4_PLAIN",vm);
    const std::string large="R4_LONG|"+std::string(1024,'x');
    send(9000,large.c_str(),vm);
    return passed ? 0 : 810;
}

inline int Run() {
    wchar_t path[32768]{};
    const auto n=GetModuleFileNameW(nullptr,path,static_cast<DWORD>(std::size(path)));
    if (!n || n>=std::size(path)-40 || !wcsrchr(path,L'\\')) return 811;
    wcsrchr(path,L'\\')[1]=0;
    wcscat_s(path,L"hks-bridge-selftest.log");
    auto* image=static_cast<U8*>(VirtualAlloc(nullptr,resolve_observer_abi::ImageSize,MEM_RESERVE,PAGE_READWRITE));
    if (!image) return 812;
    const auto prevDrops=async_log::dropped.exchange(0);
    if (!async_log::StartPath(path)) return 813;
    const UP prevBase=imageBase, prevObserver=resolve_observer::base;
    imageBase=resolve_observer::base=reinterpret_cast<UP>(image);
    const int result=Exercise(image);
    bridge::enabled.store(false);
    imageBase=prevBase; resolve_observer::base=prevObserver;
    VirtualFree(image,0,MEM_RELEASE);
    async_log::RequestStop();
    if (WaitForSingleObject(async_log::worker,5000)!=WAIT_OBJECT_0) return 814;
    CloseHandle(async_log::worker); async_log::worker=nullptr;
    if (async_log::dropped.exchange(prevDrops)) return 815;
    if (result) { std::printf("HKS_BRIDGE_SELFTEST_FAIL|code=%d\n",result); return result; }
    const auto file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return 816;
    static char contents[65536]{};
    DWORD bytes{};
    const bool ok=ReadFile(file,contents,sizeof contents-1,&bytes,nullptr)!=FALSE;
    CloseHandle(file);
    if (!ok) return 817;
    unsigned art=0, air=0, limits=0, other=0, skip=0;
    for (const char* p=contents; *p;) {
        const auto digits=std::strspn(p,"0123456789");
        const auto* end=std::strchr(p,'\n');
        if (!digits || !end || end<=p+digits || p[digits]!='|') return 818;
        const std::string line(p+digits+1,end);
        if (line=="HKS_BRIDGE_SKIP|reason=tail_mismatch") ++skip;
        else if (line=="HKS_ACT|local=1|R4_ART|event=W_SwordArtsOneShot|art=382|raw=382" && art==0) ++art;
        else if (line=="HKS_ACT|local=0|R4_ART|peer=1" && art==1) ++art;
        else if (line=="HKS_ACT|local=1|R4_ART|another=1" && art>=2) ++art;
        else if (line=="HKS_ACT|local=1|R4_AIR|id=1|f=52|phase=FIRE") ++air;
        else if (line=="HKS_ACT_LIMIT|scope=process|limit=144|tag=R4_ART" && art==144 && !limits) ++limits;
        else if (line=="HKS_ACT_LIMIT|scope=process|limit=144|tag=R4_AIR" && air==144 && limits==1) ++limits;
        else if (line=="HKS_ACT|local=?|R4_EXTRA|%s  line" || line=="HKS_ACT|local=1|R4_PLAIN" ||
                 line=="HKS_ACT|local=1|R4_LONG|"+std::string(952,'x')+"|truncated=1") ++other;
        else { std::printf("HKS_BRIDGE_UNEXPECTED|%s\n",line.c_str()); return 819; }
        p=end+1;
    }
    if (skip!=1 || art!=144 || air!=144 || other!=3 || limits!=2) return 820;
    std::printf("HKS_BRIDGE_SELFTEST_PASS|art=%u|air=%u|markers=%u|forwarded=%u|guard_skip|local_peer_unknown|async_file|NOT_GAMEPLAY\n",art,air,limits,calls);
    return 0;
}
}
#endif

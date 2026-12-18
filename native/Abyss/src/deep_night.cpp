// Built-in DeepNight for the pinned game, with or without Seamless Coop.
// Only four dedicated getters are owned here. Core's event-flag setter is never
// installed, changed, called, or restored by this provider. nrsc is never read,
// patched or called: its file hash is logged only. The original and the rebuilt
// Seamless both run the same four game hooks, and so does a launch without it (the
// launcher's private-server profile), as Nighter did there before 2.6.0.
#include <windows.h>
#include <bcrypt.h>
#include <intrin.h>
#include "deep_night.h"
#include "deep_night_contract.h"
#include "MinHook.h"
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#pragma comment(lib,"bcrypt.lib")

namespace abyss_deepnight {
namespace c=abyss_deepnight_contract;
namespace {
enum class State { Waiting,Ready,GameRejected,SeamlessRejected,ExternalProvider,HookConflict,HookFailure,Disabled,RestoreConflict,ThreadFailure };
std::atomic<State> state{State::Waiting};
std::atomic<bool> active{false},gameMatched{false},started{false};
std::atomic<std::uintptr_t> verifiedGame{0};
std::atomic<std::uint32_t> level{c::level};
std::atomic<std::uint64_t> availabilityCalls{0},gradeCalls{0},rotationCalls{0},unlockCalls{0},rotationRejected{0};
std::mutex installMutex;
LogFn logger=nullptr;
bool committed=false;
std::uintptr_t seamlessBase=0;
using Availability=std::uint32_t(*)();
using Grade=std::uint32_t(*)(std::uint32_t);
using Rotation=const void*(*)(const void*);
using Unlock=int*(*)(const void*,int*);
Availability originalAvailability=nullptr;
Grade originalGrade=nullptr;
Rotation originalRotation=nullptr;
Unlock originalUnlock=nullptr;

bool Copy(void* to,const void* from,size_t count) noexcept {
    if(!to||!from||!count)return false;
    __try {std::memcpy(to,from,count);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool Image64(const ModuleView& module,IMAGE_NT_HEADERS64& nt) noexcept {
    IMAGE_DOS_HEADER dos{};
    return module.base&&Copy(&dos,reinterpret_cast<const void*>(module.base),sizeof dos)&&
        dos.e_magic==IMAGE_DOS_SIGNATURE&&dos.e_lfanew>0&&dos.e_lfanew<0x100000&&
        Copy(&nt,reinterpret_cast<const void*>(module.base+dos.e_lfanew),sizeof nt)&&
        nt.Signature==IMAGE_NT_SIGNATURE&&nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64;
}
bool Header(const ModuleView& module,std::uint32_t stamp,std::uint32_t size) noexcept {
    IMAGE_NT_HEADERS64 nt{};
    return Image64(module,nt)&&nt.FileHeader.TimeDateStamp==stamp&&nt.OptionalHeader.SizeOfImage==size;
}
std::string Hex(const unsigned char* bytes,size_t count){
    static constexpr char digits[]="0123456789abcdef";std::string result(count*2,'0');
    for(size_t i=0;i<count;++i){result[i*2]=digits[bytes[i]>>4];result[i*2+1]=digits[bytes[i]&15];}return result;
}
std::uint32_t AvailabilityHook(){
    if(!active.load(std::memory_order_acquire))return originalAvailability();
    availabilityCalls.fetch_add(1,std::memory_order_relaxed);return 1;
}
std::uint32_t GradeHook(std::uint32_t points){
    if(!active.load(std::memory_order_acquire))return originalGrade(points);
    gradeCalls.fetch_add(1,std::memory_order_relaxed);return level.load(std::memory_order_acquire);
}
// The five pinned callers only read this view. Two copy its vector, two also
// read the opaque dword at +0x20, and one iterates its byte IDs. Do not return a
// 32-byte vector alone and do not replace the native allocator or opaque value.
struct alignas(8) RotationView {
    std::uintptr_t allocator{},begin{},end{},capacity{};
    std::uint32_t opaque{},padding{};
};
static_assert(sizeof(RotationView)==0x28);
bool ValidRotation(const RotationView& view) noexcept {
    if(view.allocator<0x10000||view.allocator>=0x800000000000ull||(view.allocator&7))return false;
    std::uintptr_t allocatorHead{};
    if(!Copy(&allocatorHead,reinterpret_cast<const void*>(view.allocator),sizeof allocatorHead))return false;
    if(!view.begin)return !view.end&&!view.capacity;
    return view.begin>=0x10000&&view.begin<0x800000000000ull&&view.end>=view.begin&&
        view.capacity>=view.end&&view.end-view.begin<=256&&view.capacity-view.begin<=4096;
}
__declspec(noinline) const void* RotationHook(const void* manager){
    const auto caller=reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    const void* source=originalRotation(manager);
    // The menu constructor and selection-refresh transaction consume the same
    // getter as the expedition pool. Keep their native rotation rows and styles;
    // all non-menu consumers retain the existing seven-sovereign gameplay view.
    const auto image=verifiedGame.load(std::memory_order_acquire);
    if(active.load(std::memory_order_acquire)&&
       (caller==image+0x9E96B9||caller==image+0x9EF178)){
        static std::atomic<unsigned> observed{0};
        const unsigned bit=caller==image+0x9E96B9?1u:2u;
        if(!(observed.fetch_or(bit,std::memory_order_relaxed)&bit)&&logger)
            logger("ABYSS_NATIVE_LIST_ROTATION|caller=%08X|native_view_preserved=1|list_ids_and_styles_native=1|expedition_pool=0,1,2,3,4,5,6|no_native_heap_write=1",unsigned(caller-image));
        return source;
    }
    if(!active.load(std::memory_order_acquire))return source;
    RotationView original{};
    if(!Copy(&original,source,sizeof original)||!ValidRotation(original)){
        if(rotationRejected.fetch_add(1,std::memory_order_relaxed)==0&&logger)
            logger("DEEP_NIGHT_ROTATION_REJECT|invalid_native_view|native_view_preserved|no_heap_write");
        return source;
    }
    thread_local RotationView shadow{};
    shadow=original;
    shadow.begin=reinterpret_cast<std::uintptr_t>(c::sovereignIndices.data());
    shadow.end=shadow.capacity=shadow.begin+c::sovereignIndices.size();
    if(rotationCalls.fetch_add(1,std::memory_order_relaxed)==0&&logger)
        logger("DEEP_NIGHT_ROTATION|indices=0,1,2,3,4,5,6|target_ids=10,11,12,13,14,15,16|native_opaque=%u|native_allocator_preserved|native_selection_weights",shadow.opaque);
    return &shadow;
}
// Verified native ABI: ParamRef.id at +0; row pointer at +8; this getter returns
// its caller-provided int output. Override the ID100 condition, not the PARAM
// row, its directory, save flags, or the generic event flag API.
int* UnlockHook(const void* parameter,int* output){
    int id=-1;
    if(active.load(std::memory_order_acquire)&&Copy(&id,parameter,sizeof id)&&id==c::deepNightMenuId){
        const int noCondition=0;
        if(Copy(output,&noCondition,sizeof noCondition)){
            if(unlockCalls.fetch_add(1,std::memory_order_relaxed)==0&&logger)
                logger("DEEP_NIGHT_UNLOCK|menu_id=100|condition=0|param_bytes_unchanged|event_flags_untouched");
            return output;
        }
    }
    return originalUnlock(parameter,output);
}
struct Hook {
    const char* name;std::uintptr_t rva;const unsigned char* guard;size_t guardSize;
    LPVOID detour;LPVOID* original;LPVOID address=nullptr;
    bool created=false,enabled=false;std::array<unsigned char,5> owned{};
};
std::array<Hook,4> hooks{{
    {"availability",c::availabilityRva,c::availabilityBytes.data(),c::availabilityBytes.size(),reinterpret_cast<LPVOID>(&AvailabilityHook),reinterpret_cast<LPVOID*>(&originalAvailability)},
    {"grade",c::gradeRva,c::gradeBytes.data(),c::gradeBytes.size(),reinterpret_cast<LPVOID>(&GradeHook),reinterpret_cast<LPVOID*>(&originalGrade)},
    {"rotation",c::rotationRva,c::rotationBytes.data(),c::rotationBytes.size(),reinterpret_cast<LPVOID>(&RotationHook),reinterpret_cast<LPVOID*>(&originalRotation)},
    {"unlock",c::unlockRva,c::unlockBytes.data(),c::unlockBytes.size(),reinterpret_cast<LPVOID>(&UnlockHook),reinterpret_cast<LPVOID*>(&originalUnlock)}
}};
bool Reject(State reason,const char* detail){
    state.store(reason,std::memory_order_release);
    if(logger)logger("DEEP_NIGHT_REJECT|reason=%s|detail=%s|nrsc_writes=0|event_flag_setter_hook=0",StatusText(),detail);
    return false;
}
ModuleView Describe(HMODULE module){
    ModuleView result{};if(!module)return result;
    std::vector<wchar_t> path(32768);const DWORD n=GetModuleFileNameW(module,path.data(),static_cast<DWORD>(path.size()));
    if(!n||n>=path.size())return result;
    result.base=reinterpret_cast<std::uintptr_t>(module);result.path.assign(path.data(),n);return result;
}
// Seamless is a load-early native (order 0), loaded before this DLL. Still missing
// after this wait means the launch has no Seamless at all. The getters must be
// owned before the expedition menu is first built, so the wait stays short.
constexpr ULONGLONG kSeamlessGraceMs=5000;
// Any loaded x64 Seamless image is accepted; the hash is for the log only.
bool SeamlessImage(const ModuleView& nrsc,std::string& hash){
    if(!FileSha256(nrsc.path,hash))hash="unreadable";
    IMAGE_NT_HEADERS64 nt{};
    return Image64(nrsc,nt);
}
DWORD WINAPI ProviderThread(LPVOID){
    try{
        if(logger)logger("DEEP_NIGHT_WAIT|provider=builtin|level=%u|waiting_for_nrsc|grace_ms=%llu|no_network",level.load(),static_cast<unsigned long long>(kSeamlessGraceMs));
        HMODULE seamless=nullptr;
        const ULONGLONG since=GetTickCount64();
        while(!(seamless=GetModuleHandleW(L"nrsc.dll"))){
            if(GetModuleHandleW(L"nighter.dll")){Reject(State::ExternalProvider,"Nighter already loaded; built-in provider yields");return 0;}
            if(GetTickCount64()-since>=kSeamlessGraceMs){
                if(logger)logger("DEEP_NIGHT_NO_SEAMLESS|waited_ms=%llu|game_hooks_only",static_cast<unsigned long long>(GetTickCount64()-since));
                break;
            }
            Sleep(250);
        }
        if(!Install(Describe(GetModuleHandleW(nullptr)),Describe(seamless),logger))return 0;
        while(active.load(std::memory_order_acquire)){
            Sleep(1000);
            const auto current=GetModuleHandleW(L"nrsc.dll");
            if(!seamlessBase&&current&&!GetModuleHandleW(L"nighter.dll")){
                // Seamless after the grace keeps the provider; only a later module swap stops it.
                std::string hash;
                if(SeamlessImage(Describe(current),hash)){
                    seamlessBase=reinterpret_cast<std::uintptr_t>(current);
                    if(logger)logger("DEEP_NIGHT_SEAMLESS_LATE|nrsc_sha256=%s|provider_kept",hash.c_str());
                    continue;
                }
                if(logger)logger("DEEP_NIGHT_SEAMLESS_LATE|nrsc_sha256=%s|unreadable_image",hash.c_str());
            }
            if(GetModuleHandleW(L"nighter.dll")||reinterpret_cast<std::uintptr_t>(current)!=seamlessBase){
                const bool restored=Disable();
                if(restored)state.store(State::ExternalProvider,std::memory_order_release);
                if(logger)logger("DEEP_NIGHT_DISABLED|external_provider_or_seamless_module_changed|restored_owned_sites=%u",restored?1u:0u);
                return 0;
            }
        }
    }catch(...){active.store(false,std::memory_order_release);Reject(State::HookFailure,"initialization exception; provider inactive");}
    return 0;
}
}

bool FileSha256(const std::wstring& path,std::string& digest){
    digest.clear();
    // Only local drive paths are accepted. No URL, UNC share, HTTP client, or
    // version-download fallback is part of this provider.
    if(path.size()<3||path[1]!=L':')return false;
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    BCRYPT_ALG_HANDLE algorithm=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;
    BY_HANDLE_FILE_INFORMATION before{},after{};DWORD objectSize=0,returned=0;
    bool ok=GetFileInformationByHandle(file,&before)!=0;
    std::vector<unsigned char> object;std::array<unsigned char,65536> buffer{};std::array<unsigned char,32> result{};
    if(ok)ok=BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
    if(ok)ok=BCryptGetProperty(algorithm,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&objectSize),sizeof objectSize,&returned,0)>=0&&objectSize>0&&objectSize<1024*1024;
    if(ok){object.resize(objectSize);ok=BCryptCreateHash(algorithm,&hash,object.data(),objectSize,nullptr,0,0)>=0;}
    while(ok){
        DWORD bytes=0;if(!ReadFile(file,buffer.data(),static_cast<DWORD>(buffer.size()),&bytes,nullptr)){ok=false;break;}
        if(!bytes)break;
        ok=BCryptHashData(hash,buffer.data(),bytes,0)>=0;
    }
    if(ok)ok=BCryptFinishHash(hash,result.data(),static_cast<ULONG>(result.size()),0)>=0;
    if(ok)ok=GetFileInformationByHandle(file,&after)&&before.nFileSizeHigh==after.nFileSizeHigh&&before.nFileSizeLow==after.nFileSizeLow&&
        before.nFileIndexHigh==after.nFileIndexHigh&&before.nFileIndexLow==after.nFileIndexLow&&
        before.ftLastWriteTime.dwHighDateTime==after.ftLastWriteTime.dwHighDateTime&&before.ftLastWriteTime.dwLowDateTime==after.ftLastWriteTime.dwLowDateTime;
    if(hash)BCryptDestroyHash(hash);if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);CloseHandle(file);
    if(ok)digest=Hex(result.data(),result.size());return ok;
}

bool Install(const ModuleView& game,const ModuleView& nrsc,LogFn log){
    std::lock_guard<std::mutex> lock(installMutex);logger=log;
    if(committed){if(logger)logger("DEEP_NIGHT_REJECT|already_committed|no_reinstallation");return false;}
    if(GetModuleHandleW(L"nighter.dll"))return Reject(State::ExternalProvider,"Nighter loaded; no competing provider installed");
    gameMatched.store(false,std::memory_order_release);verifiedGame.store(0,std::memory_order_release);
    std::string gameHash,nrscHash;
    if(!FileSha256(game.path,gameHash)||gameHash!=c::gameSha256||!Header(game,c::gameTimestamp,c::gameImageSize)){
        if(logger)logger("DEEP_NIGHT_IDENTITY|game=%ls|sha256=%s",game.path.c_str(),gameHash.c_str());
        return Reject(State::GameRejected,"game SHA256/header does not match the pinned input");
    }
    verifiedGame.store(game.base,std::memory_order_release);gameMatched.store(true,std::memory_order_release);
    // No module view = no Seamless in this launch. A loaded one is logged, not pinned.
    if(!nrsc.base)nrscHash="absent";
    else if(!SeamlessImage(nrsc,nrscHash)){
        if(logger)logger("DEEP_NIGHT_IDENTITY|nrsc=%ls|sha256=%s",nrsc.path.c_str(),nrscHash.c_str());
        return Reject(State::SeamlessRejected,"nrsc module is not a readable x64 image");
    }
    for(auto& hook:hooks){
        hook.address=reinterpret_cast<LPVOID>(game.base+hook.rva);
        std::array<unsigned char,64> actual{};
        const bool read=hook.guardSize<=actual.size()&&Copy(actual.data(),hook.address,hook.guardSize);
        if(!read||std::memcmp(actual.data(),hook.guard,hook.guardSize)){
            if(logger)logger("DEEP_NIGHT_HOOK_CONFLICT|name=%s|rva=%llX|expected=%s|observed=%s|no_sites_changed",hook.name,static_cast<unsigned long long>(hook.rva),Hex(hook.guard,hook.guardSize).c_str(),Hex(actual.data(),hook.guardSize).c_str());
            return Reject(State::HookConflict,hook.name);
        }
    }
    for(auto& hook:hooks){
        const MH_STATUS result=MH_CreateHook(hook.address,hook.detour,hook.original);
        if(result!=MH_OK){
            if(logger)logger("DEEP_NIGHT_CREATE_FAILED|name=%s|status=%d",hook.name,int(result));
            for(auto& prior:hooks)if(prior.created){MH_RemoveHook(prior.address);prior.created=false;}
            return Reject(State::HookFailure,"all new hooks were still disabled; construction rolled back");
        }
        hook.created=true;
    }
    for(auto& hook:hooks){
        const MH_STATUS result=MH_QueueEnableHook(hook.address);
        if(result!=MH_OK){
            for(auto& prior:hooks)if(prior.created){MH_RemoveHook(prior.address);prior.created=false;}
            return Reject(State::HookFailure,"enable queue rejected before commit");
        }
    }
    committed=true; // no trampoline is freed after another thread could have entered it
    const MH_STATUS applied=MH_ApplyQueued();
    if(applied!=MH_OK){
        bool clean=true;
        for(auto& hook:hooks){const auto result=MH_DisableHook(hook.address);clean=clean&&(result==MH_OK||result==MH_ERROR_DISABLED);}
        return Reject(clean?State::HookFailure:State::RestoreConflict,"enable transaction failed; inactive forwarding trampolines retained");
    }
    for(auto& hook:hooks){
        hook.enabled=true;
        if(!Copy(hook.owned.data(),hook.address,hook.owned.size()))return Reject(State::HookFailure,"committed site unreadable; provider remains inactive");
    }
    seamlessBase=nrsc.base;
    state.store(State::Ready,std::memory_order_release);active.store(true,std::memory_order_release);
    if(logger)logger("DEEP_NIGHT_READY|provider=builtin|level=%u|game_sha256=%s|nrsc_sha256=%s|hooks=4|param_writes=0|nrsc_writes=0|event_flag_setter_hook=0|gameplay_pending",level.load(),gameHash.c_str(),nrscHash.c_str());
    return true;
}

bool Disable(){
    std::lock_guard<std::mutex> lock(installMutex);active.store(false,std::memory_order_release);bool restored=true;
    for(auto& hook:hooks){
        if(!hook.enabled)continue;
        std::array<unsigned char,5> now{};
        if(!Copy(now.data(),hook.address,now.size())||now!=hook.owned){
            restored=false;if(logger)logger("DEEP_NIGHT_RESTORE_SKIPPED|name=%s|ownership_changed|foreign_patch_preserved",hook.name);continue;
        }
        const auto result=MH_DisableHook(hook.address);
        if(result!=MH_OK&&result!=MH_ERROR_DISABLED){restored=false;continue;}
        hook.enabled=false;
        std::array<unsigned char,64> check{};
        restored=Copy(check.data(),hook.address,hook.guardSize)&&!std::memcmp(check.data(),hook.guard,hook.guardSize)&&restored;
    }
    state.store(restored?State::Disabled:State::RestoreConflict,std::memory_order_release);
    if(logger)logger("DEEP_NIGHT_RESTORE|owned_getters_restored=%u|trampolines_retained_for_inflight_calls|param_writes=0|event_flags_untouched",restored?1u:0u);
    return restored;
}
bool Ready() noexcept{return active.load(std::memory_order_acquire);}
void SetLevel(std::uint32_t value) noexcept{level.store(value<1?1u:value>5?5u:value,std::memory_order_release);}
std::uint32_t Level() noexcept{return level.load(std::memory_order_acquire);}
const char* StatusText() noexcept{
    switch(state.load(std::memory_order_acquire)){
    case State::Waiting:return "waiting for seamless or launch grace";
    case State::Ready:return "builtin ready";
    case State::GameRejected:return "game identity rejected";
    case State::SeamlessRejected:return "seamless identity rejected";
    case State::ExternalProvider:return "external provider conflict";
    case State::HookConflict:return "getter already modified";
    case State::HookFailure:return "getter installation failed";
    case State::Disabled:return "disabled and restored";
    case State::RestoreConflict:return "foreign patch preserved";
    default:return "provider thread failed";
    }
}
Stats ReadStats() noexcept{return {Ready(),gameMatched.load(),availabilityCalls.load(),gradeCalls.load(),rotationCalls.load(),unlockCalls.load(),rotationRejected.load()};}
void Start(LogFn log){
    if(started.exchange(true))return;logger=log;
    const HANDLE worker=CreateThread(nullptr,0,ProviderThread,nullptr,0,nullptr);
    if(worker)CloseHandle(worker);else Reject(State::ThreadFailure,"CreateThread failed");
}

void ReportCoreSetterOwner(LogFn log){
    if(!log)return;
    if(!gameMatched.load(std::memory_order_acquire)){log("DEEP_NIGHT_CORE_OWNER|not_inspected|exact_game_identity_not_ready");return;}
    const auto image=verifiedGame.load(std::memory_order_acquire);
    std::uintptr_t address=image+c::coreFlagSetterRva;std::array<unsigned char,16> head{};
    if(!Copy(head.data(),reinterpret_cast<const void*>(address),head.size())){log("DEEP_NIGHT_CORE_OWNER|rva=5E79F0|unreadable|read_only");return;}
    log("DEEP_NIGHT_CORE_OWNER|rva=5E79F0|observed=%s|read_only|provider_never_hooks_this_site",Hex(head.data(),head.size()).c_str());
    if(!std::memcmp(head.data(),c::coreFlagSetterBytes.data(),c::coreFlagSetterBytes.size())){
        log("DEEP_NIGHT_CORE_OWNER|rva=5E79F0|original_game_bytes|no_setter_detour|inspect_Core_failure_detail_for_other_site");return;
    }
    for(unsigned hop=0;hop<6;++hop){
        if(!Copy(head.data(),reinterpret_cast<const void*>(address),head.size()))break;
        std::uintptr_t destination=0;
        if(head[0]==0xE9){std::int32_t offset{};std::memcpy(&offset,head.data()+1,4);destination=address+5+offset;}
        else if(head[0]==0xEB){destination=address+2+static_cast<signed char>(head[1]);}
        else if(head[0]==0xFF&&head[1]==0x25){std::int32_t offset{};std::memcpy(&offset,head.data()+2,4);Copy(&destination,reinterpret_cast<const void*>(address+6+offset),sizeof destination);}
        else if(head[0]==0x48&&head[1]==0xB8&&head[10]==0xFF&&head[11]==0xE0){std::memcpy(&destination,head.data()+2,8);}
        else if(head[0]==0x49&&head[1]==0xBB&&head[10]==0x41&&head[11]==0xFF&&head[12]==0xE3){std::memcpy(&destination,head.data()+2,8);}
        if(!destination||destination==address)break;
        MEMORY_BASIC_INFORMATION memory{};wchar_t path[32768]{};
        const bool mapped=VirtualQuery(reinterpret_cast<const void*>(destination),&memory,sizeof memory)!=0;
        const DWORD count=mapped?GetModuleFileNameW(reinterpret_cast<HMODULE>(memory.AllocationBase),path,32768):0;
        log("DEEP_NIGHT_CORE_OWNER_HOP|hop=%u|from=%llX|target=%llX|allocation=%llX|type=%lX|owner=%ls|read_only",hop,
            static_cast<unsigned long long>(address),static_cast<unsigned long long>(destination),
            static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(memory.AllocationBase)),memory.Type,
            count&&count<32768?path:L"<not a loaded module; private trampoline or unmapped>");
        address=destination;
    }
}
}

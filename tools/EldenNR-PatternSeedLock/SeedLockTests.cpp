#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
#include "SeedLockCore.h"
#include "NativeIdentity.h"

namespace {
using U8=std::uint8_t;
using U32=std::uint32_t;
using U64=std::uint64_t;
using UP=std::uintptr_t;
struct Result {std::string name;bool passed;};
struct Suite {
    std::vector<Result> results;
    void check(const std::string& name,bool passed) {
        results.push_back({name,passed});
        if(!passed)std::cerr<<"FAIL: "<<name<<'\n';
    }
    unsigned failures() const {
        unsigned count=0;for(const auto& r:results)if(!r.passed)++count;return count;
    }
    std::string json() const {
        std::ostringstream out;
        out<<"{\n  \"schema\": \"EldenNR.PatternSeedLock.OfflineTests.v1\",\n  \"status\": \""<<(failures()?"FAIL":"PASS")
           <<"\",\n  \"gameLoaded\": false,\n  \"fixtureMemoryOnly\": true,\n  \"passed\": "<<(results.size()-failures())
           <<",\n  \"failed\": "<<failures()<<",\n  \"cases\": [\n";
        for(std::size_t i=0;i<results.size();++i)out<<"    {\"name\":\""<<results[i].name<<"\",\"passed\":"<<(results[i].passed?"true":"false")<<'}'<<(i+1<results.size()?",":"")<<'\n';
        out<<"  ]\n}\n";return out.str();
    }
};

// Logical addresses ensure the reader cannot accidentally dereference game or
// process memory. Layout constants here are independently stated native offsets.
struct Region {UP base;std::vector<U8> bytes;};
struct Memory {
    std::vector<Region> regions;
    UP blocked=0;std::size_t blockedSize=0;
    unsigned calls=0;std::size_t modeReadSize=0;
    static constexpr UP image=0x100000000ULL,manager=0x200000000ULL,gameData=0x300000000ULL;
    static constexpr UP head=0x400000000ULL,fallback=0x400001000ULL,node=0x500000000ULL,child=0x500001000ULL;
    void add(UP base,std::size_t size){regions.push_back({base,std::vector<U8>(size)});}
    template<class T>void put(UP address,T value) {
        for(auto& r:regions)if(address>=r.base && address-r.base<=r.bytes.size() && sizeof value<=r.bytes.size()-static_cast<std::size_t>(address-r.base)){
            std::memcpy(r.bytes.data()+static_cast<std::size_t>(address-r.base),&value,sizeof value);return;
        }
        throw std::runtime_error("fixture write outside logical region");
    }
    bool operator()(UP address,void* output,std::size_t size) noexcept {
        ++calls;if(address==gameData+0xD8)modeReadSize=size;
        if(blockedSize && address<blocked+blockedSize && blocked<address+size)return false;
        for(const auto& r:regions)if(address>=r.base && address-r.base<=r.bytes.size() && size<=r.bytes.size()-static_cast<std::size_t>(address-r.base)){
            std::memcpy(output,r.bytes.data()+static_cast<std::size_t>(address-r.base),size);return true;
        }
        return false;
    }
    void nodeAt(UP address,std::int32_t key,UP sentinel) {
        put<UP>(address,sentinel);put<UP>(address+0x10,sentinel);
        put<U8>(address+0x19,0);put<std::int32_t>(address+0x20,key);
        put<U8>(address+0x28+0x18,2);
        put<std::int32_t>(address+0x28+0x24,7600);
        put<std::int32_t>(address+0x28+0x2C,7700);
    }
    Memory() {
        add(image+0x3C13258,8);add(image+0x3C078D0,8);add(manager,0xC10);add(gameData,0x100);
        add(head,0x40);add(fallback,0x40);add(node,0x200);add(child,0x200);
        put<UP>(image+0x3C13258,manager);put<UP>(image+0x3C078D0,gameData);
        put<std::int32_t>(manager+0xBB4,-1);
        put<U8>(gameData+0xD8,0);put<U8>(gameData+0xD9,0xA7);put<U8>(gameData+0xDA,3);put<U8>(gameData+0xDB,0x53);
        put<UP>(manager+0xBE0,head);put<UP>(manager+0xBF8,fallback);
        put<UP>(head+8,node);put<U8>(head+0x19,1);
        put<UP>(fallback+8,fallback);put<U8>(fallback+0x19,1);
        nodeAt(node,11,head);nodeAt(child,11,head);
    }
};
void expectChoice(Suite& suite,const char* name,Memory& memory,std::int32_t original,std::int32_t target,U32 count,nrseed::Decision decision,std::int32_t selected) {
    const auto c=nrseed::choose(memory,Memory::image,original,target,count);
    suite.check(name,c.decision==decision && c.selected==selected);
}
void choiceTests(Suite& suite) {
    using D=nrseed::Decision;
    {Memory m;expectChoice(suite,"native_layout_primary_cache_ready",m,511,11,5200,D::Applied,11);suite.check("native_mode_field_is_one_byte",m.modeReadSize==1);}
    {Memory m;m.put<U8>(Memory::gameData+0xD8,1);expectChoice(suite,"mode1_with_nonzero_adjacent_native_bytes_is_rejected",m,511,11,5200,D::SpecialMode,511);}
    {Memory m;m.put<U8>(Memory::gameData+0xD8,3);expectChoice(suite,"ordinary_native_mode3_is_allowed",m,511,11,5200,D::Applied,11);}
    {Memory m;m.put<std::int32_t>(Memory::manager+0xBB4,800123);expectChoice(suite,"native_debug_override_takes_priority",m,511,11,5200,D::NativeOverride,511);}
    {Memory m;m.put<std::int32_t>(Memory::manager+0xBB4,11);expectChoice(suite,"any_nonempty_force_slot_is_rejected",m,511,11,5200,D::NativeOverride,511);}
    {Memory m;m.blocked=Memory::manager+0xBB4;m.blockedSize=4;expectChoice(suite,"unreadable_force_slot_fails_closed",m,511,11,5200,D::NativeOverride,511);}
    {Memory m;m.put<UP>(Memory::image+0x3C13258,0);expectChoice(suite,"missing_manager_preserves_original",m,511,11,5200,D::ManagerUnavailable,511);}
    {Memory m;m.put<UP>(Memory::image+0x3C13258,Memory::manager+1);expectChoice(suite,"misaligned_manager_is_rejected",m,511,11,5200,D::ManagerUnavailable,511);}
    {Memory m;m.put<UP>(Memory::image+0x3C078D0,0);expectChoice(suite,"missing_game_data_is_rejected",m,511,11,5200,D::ModeUnavailable,511);}
    {Memory m;m.blocked=Memory::gameData+0xD8;m.blockedSize=1;expectChoice(suite,"unreadable_native_mode_is_rejected",m,511,11,5200,D::ModeUnavailable,511);}
    {Memory m;m.put<UP>(Memory::head+8,Memory::head);m.put<UP>(Memory::fallback+8,Memory::node);expectChoice(suite,"fallback_tree_after_empty_primary",m,511,11,5200,D::Applied,11);}
    {Memory m;m.put<UP>(Memory::head+8,Memory::head);expectChoice(suite,"both_caches_empty_preserve_original",m,511,11,5200,D::TargetUnavailable,511);}
    {Memory m;m.put<UP>(Memory::manager+0xBE0,0);m.put<UP>(Memory::manager+0xBF8,0);expectChoice(suite,"no_cache_heads_preserve_original",m,511,11,5200,D::TargetUnavailable,511);}
    {Memory m;m.put<UP>(Memory::head+8,0x600000000ULL);m.put<UP>(Memory::fallback+8,Memory::node);expectChoice(suite,"corrupt_primary_does_not_use_fallback",m,511,11,5200,D::TargetUnavailable,511);}
    {Memory m;m.put<U8>(Memory::node+0x19,2);expectChoice(suite,"invalid_nil_marker_is_rejected",m,511,11,5200,D::TargetUnavailable,511);}
    {Memory m;m.put<std::int32_t>(Memory::node+0x20,10);m.put<UP>(Memory::node+0x10,Memory::node);expectChoice(suite,"cyclic_tree_is_bounded_and_rejected",m,511,11,5200,D::TargetUnavailable,511);suite.check("tree_walk_stays_bounded",m.calls<210);}
    {Memory m;m.put<std::int32_t>(Memory::node+0x20,20);m.put<UP>(Memory::node,Memory::child);expectChoice(suite,"left_child_offset_is_native_zero",m,511,11,5200,D::Applied,11);}
    {Memory m;m.put<std::int32_t>(Memory::node+0x20,-10);m.put<UP>(Memory::node+0x10,Memory::child);expectChoice(suite,"right_child_and_signed_native_key",m,511,11,5200,D::Applied,11);}
    {Memory m;m.put<U8>(Memory::node+0x40,21);expectChoice(suite,"cache_flag_count_above_native20_rejected",m,511,11,5200,D::TargetUnavailable,511);}
    {Memory m;m.put<U8>(Memory::node+0x40,20);expectChoice(suite,"cache_flag_count_native20_allowed",m,511,11,5200,D::Applied,11);}
    {Memory m;m.put<std::int32_t>(Memory::node+0x4C,7700);expectChoice(suite,"duplicate_night1_flag_rejected",m,511,11,5200,D::TargetUnavailable,511);}
    {Memory m;m.put<std::int32_t>(Memory::node+0x4C,7720);expectChoice(suite,"night2_flag_with_night1_rejected",m,511,11,5200,D::TargetUnavailable,511);}
    {Memory m;m.put<std::int32_t>(Memory::node+0x54,0);m.put<std::int32_t>(Memory::node+0x50,7700);expectChoice(suite,"modifier_word_does_not_count_as_flag",m,511,11,5200,D::TargetUnavailable,511);}
    {Memory m;m.blocked=Memory::node+0x54;m.blockedSize=4;expectChoice(suite,"unreadable_flag_pair_fails_closed",m,511,11,5200,D::TargetUnavailable,511);}
    {Memory m;expectChoice(suite,"original_lower_boundary0",m,0,11,5200,D::Applied,11);}
    {Memory m;expectChoice(suite,"original_upper_valid_boundary5199",m,5199,11,5200,D::Applied,11);}
    {Memory m;expectChoice(suite,"negative_original_rejected",m,-1,11,5200,D::InvalidOriginal,-1);suite.check("invalid_original_does_not_read_memory",m.calls==0);}
    {Memory m;expectChoice(suite,"original5200_rejected",m,5200,11,5200,D::InvalidOriginal,5200);}
    {Memory m;expectChoice(suite,"negative_target_rejected",m,17,-1,5200,D::InvalidOriginal,17);}
    {Memory m;expectChoice(suite,"target5200_rejected",m,17,5200,5200,D::InvalidOriginal,17);}
    {Memory m;expectChoice(suite,"zero_pattern_count_rejected",m,0,0,0,D::InvalidOriginal,0);}
    {Memory m;m.put<std::int32_t>(Memory::node+0x20,5199);expectChoice(suite,"target_upper_valid_boundary5199",m,17,5199,5200,D::Applied,5199);}
}

struct alignas(16) Capture {
    std::array<U64,16> gpr{};
    U64 flags=0,expectedRsp=0;
    std::array<std::array<U8,16>,6> xmm{};
    U32 path=99;
    std::array<U8,12> padding{};
};
struct CallbackObservation {U32 calls=0;std::int32_t original=-1;U64 rsp=0;};
static_assert(std::is_standard_layout_v<Capture> && std::is_standard_layout_v<CallbackObservation>);
static_assert(sizeof(Capture)==256 && offsetof(Capture,xmm)==144);
struct Emit {
    std::vector<U8> b;
    void add(std::initializer_list<U8> values){b.insert(b.end(),values);}
    void d(U32 value){const auto* p=reinterpret_cast<const U8*>(&value);b.insert(b.end(),p,p+4);}
    void q(U64 value){const auto* p=reinterpret_cast<const U8*>(&value);b.insert(b.end(),p,p+8);}
    void imm(unsigned reg,U64 value){add({static_cast<U8>(reg>=8?0x49:0x48),static_cast<U8>(0xB8+(reg&7))});q(value);}
    void store(unsigned reg,U32 offset){add({static_cast<U8>(reg>=8?0x4C:0x48),0x89,static_cast<U8>(0x80+((reg&7)*8))});d(offset);}
    void jump(UP target){add({0xFF,0x25,0,0,0,0});q(static_cast<U64>(target));}
};
U32 off(std::size_t value){return static_cast<U32>(value);}
void captureCode(Emit& c,Capture& out,bool padded,U32 path) {
    c.add({0x50}); // Save RAX before using it as an output address.
    c.imm(0,reinterpret_cast<UP>(&out));
    for(unsigned r=1;r<16;++r)if(r!=4)c.store(r,off(offsetof(Capture,gpr)+r*8));
    c.add({0x48,0x8D,0x54,0x24,0x08});c.store(2,off(offsetof(Capture,gpr)+4*8));
    c.add({0x48,0x8B,0x14,0x24});c.store(2,off(offsetof(Capture,gpr)));
    c.add({0x9C,0x5A});c.store(2,off(offsetof(Capture,flags)));
    for(unsigned n=0;n<6;++n){c.add({0xF3,0x0F,0x7F,static_cast<U8>(0x80+n*8)});c.d(off(offsetof(Capture,xmm)+n*16));}
    c.add({0xC7,0x80});c.d(off(offsetof(Capture,path)));c.d(path);
    c.add({0xFC,0x48,0x83,0xC4,0x08}); // Always return to C++ with DF clear.
    if(padded)c.add({0x48,0x83,0xC4,0x08});
    c.add({0x41,0x5F,0x41,0x5E,0x41,0x5D,0x41,0x5C,0x5F,0x5E,0x5D,0x5B,0xC3});
}
void callbackCode(Emit& c,CallbackObservation& observation,std::int32_t returned) {
    c.imm(0,reinterpret_cast<UP>(&observation));
    c.add({0xFF,0x80});c.d(off(offsetof(CallbackObservation,calls)));
    c.add({0x89,0x88});c.d(off(offsetof(CallbackObservation,original)));
    c.add({0x48,0x89,0xE2});c.store(2,off(offsetof(CallbackObservation,rsp)));
    // Exercise every byte of the callee-owned four argument shadow slots.
    for(U8 displacement:{U8{8},U8{16},U8{24},U8{32}}){c.add({0x48,0xC7,0x44,0x24,displacement});c.d(0x12345678);}
    for(unsigned n=0;n<6;++n)c.add({0x66,0x0F,0x76,static_cast<U8>(0xC0+n*9)}); // PCMPEQD XMMn,XMMn.
    for(unsigned r:{1u,2u,8u,9u,10u,11u})c.imm(r,0xF0F0000000000000ULL+r);
    c.add({0x31,0xC0,0x83,0xE8,0x01,0xF9,0xB8});c.d(static_cast<U32>(returned));c.add({0xC3});
}
void entryCode(Emit& c,Capture& out,const std::array<U64,16>& registers,const std::array<std::array<U8,16>,6>& xmm,bool padded,UP body) {
    c.add({0x53,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57});
    if(padded)c.add({0x48,0x83,0xEC,0x08});
    c.imm(0,reinterpret_cast<UP>(&out));c.store(4,off(offsetof(Capture,expectedRsp)));
    c.imm(0,reinterpret_cast<UP>(&xmm));
    for(unsigned n=0;n<6;++n)c.add({0xF3,0x0F,0x6F,static_cast<U8>(0x40+n*8),static_cast<U8>(n*16)});
    for(unsigned r=1;r<16;++r)if(r!=4)c.imm(r,registers[r]);
    c.add({0x68,0x02,0x02,0,0,0x9D});c.imm(0,registers[0]);c.jump(body);
}
struct Executable {
    U8* memory=static_cast<U8*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    ~Executable(){if(memory)(void)VirtualFree(memory,0,MEM_RELEASE);}
    Executable()=default;Executable(const Executable&)=delete;Executable& operator=(const Executable&)=delete;
    UP at(std::size_t offset) const{return reinterpret_cast<UP>(memory+offset);}
    bool put(std::size_t offset,const std::vector<U8>& bytes){if(!memory || offset>4096 || bytes.size()>4096-offset)return false;std::memcpy(memory+offset,bytes.data(),bytes.size());return true;}
    bool protect(){DWORD old=0;return memory && VirtualProtect(memory,4096,PAGE_EXECUTE_READ,&old)!=FALSE && FlushInstructionCache(GetCurrentProcess(),memory,4096)!=FALSE;}
};
struct Run {Capture output;CallbackObservation callback;bool executed=false;};
Run executeRelay(bool actual,bool padded,U32 index,U32 count,std::int32_t returned,std::array<U64,16> registers,const std::array<std::array<U8,16>,6>& xmm) {
    Run run;
    Executable code;if(!code.memory)return run;
    constexpr std::size_t bodyOffset=0x200,successOffset=0x500,boundsOffset=0x700,callbackOffset=0x900;
    registers[0]=0x71AC000000000000ULL|index;registers[7]=count;
    Emit entry,success,bounds,callback;
    entryCode(entry,run.output,registers,xmm,padded,code.at(bodyOffset));
    captureCode(success,run.output,padded,0);captureCode(bounds,run.output,padded,1);callbackCode(callback,run.callback,returned);
    std::vector<U8> body;
    if(actual)body=nrseed::relay(code.at(callbackOffset),code.at(successOffset),code.at(boundsOffset)).bytes;
    else {
        Emit reference;reference.add({0x8B,0xC8,0x48,0x3B,0xF9,0x0F,0x86});
        reference.d(static_cast<U32>(boundsOffset-(bodyOffset+11)));
        reference.add({0x45,0x8B,0x24,0x8F});reference.jump(code.at(successOffset));body=reference.b;
    }
    if(!code.put(0,entry.b) || !code.put(bodyOffset,body) || !code.put(successOffset,success.b) || !code.put(boundsOffset,bounds.b) || !code.put(callbackOffset,callback.b) || !code.protect())return run;
    reinterpret_cast<void(__fastcall*)()>(code.memory)();run.executed=true;return run;
}
void relayTests(Suite& suite) {
    alignas(16) const std::array<std::int32_t,3> candidates={37,811,5199};
    alignas(16) std::array<std::array<U8,16>,6> xmm{};
    for(unsigned n=0;n<6;++n)for(unsigned j=0;j<16;++j)xmm[n][j]=static_cast<U8>(11+n*31+j*3);
    std::array<U64,16> registers{};
    for(unsigned r=0;r<16;++r)registers[r]=0x1A23000000000000ULL+static_cast<U64>(r)*0x01010101010101ULL;
    registers[15]=reinterpret_cast<UP>(candidates.data());
    for(const bool padded:{false,true})for(const U32 index:{0u,1u,2u,3u,4u,0xFFFFFFFFu}) {
        const std::string prefix=std::string("actual_relay_")+(padded?"rsp0_":"rsp8_")+std::to_string(index);
        const auto reference=executeRelay(false,padded,index,3,11,registers,xmm);
        const auto actual=executeRelay(true,padded,index,3,11,registers,xmm);
        const bool valid=index<candidates.size();
        suite.check(prefix+"_executed",reference.executed && actual.executed);
        if(!reference.executed || !actual.executed)continue;
        suite.check(prefix+"_native_unsigned_boundary",actual.output.path==(valid?0u:1u) && reference.output.path==actual.output.path);
        suite.check(prefix+"_callback_count",actual.callback.calls==(valid?1u:0u));
        suite.check(prefix+"_original_candidate_argument",!valid || actual.callback.original==candidates[index]);
        suite.check(prefix+"_callback_entry_alignment",!valid || (actual.callback.rsp&15)==8);
        suite.check(prefix+"_rsp_restored",actual.output.gpr[4]==actual.output.expectedRsp && reference.output.gpr[4]==reference.output.expectedRsp && (actual.output.gpr[4]&15)==(padded?0u:8u));
        suite.check(prefix+"_callback_return_reaches_r12",actual.output.gpr[12]==(valid?11ULL:registers[12]) && reference.output.gpr[12]==(valid?static_cast<U64>(candidates[index]):registers[12]));
        bool intact=true;
        for(unsigned r=0;r<16;++r)if(r!=4 && r!=12) {
            const U64 expected=r==0?(0x71AC000000000000ULL|index):(r==1?index:(r==7?3:registers[r]));
            intact=intact && actual.output.gpr[r]==expected && reference.output.gpr[r]==expected;
        }
        suite.check(prefix+"_all_other_gprs_preserved",intact);
        suite.check(prefix+"_rflags_preserved",actual.output.flags==reference.output.flags);
        suite.check(prefix+"_all_volatile_xmm_preserved",actual.output.xmm==xmm && reference.output.xmm==xmm);
    }
    const auto edge=executeRelay(true,true,1,3,5199,registers,xmm);
    suite.check("actual_relay_returns_upper_valid_pattern5199",edge.executed && edge.output.gpr[12]==5199 && edge.callback.original==811);
}
void identityTests(Suite& suite) {
    std::array<wchar_t,MAX_PATH> directory{},path{};
    const DWORD length=GetTempPathW(static_cast<DWORD>(directory.size()),directory.data());
    const bool named=length && length<directory.size() && GetTempFileNameW(directory.data(),L"nrs",0,path.data())!=0;
    suite.check("private_hash_fixture_created",named);if(!named)return;
    HANDLE file=CreateFileW(path.data(),GENERIC_WRITE,0,nullptr,TRUNCATE_EXISTING,FILE_ATTRIBUTE_TEMPORARY,nullptr);
    DWORD written=0;
    const bool saved=file!=INVALID_HANDLE_VALUE && WriteFile(file,"abc",3,&written,nullptr)!=FALSE && written==3;
    if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
    constexpr const char* abc="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    constexpr const char* wrong="0000000000000000000000000000000000000000000000000000000000000000";
    suite.check("sha256_exact_private_fixture",saved && nrseed::file_sha256(path.data(),abc));
    suite.check("sha256_wrong_digest_rejected",saved && !nrseed::file_sha256(path.data(),wrong));
    suite.check("private_hash_fixture_removed",DeleteFileW(path.data())!=FALSE);
    suite.check("sha256_missing_file_rejected",!nrseed::file_sha256(path.data(),abc));
}
}
int wmain(int argc,wchar_t** argv) {
    Suite suite;
    try{choiceTests(suite);relayTests(suite);identityTests(suite);}catch(const std::exception& e){std::cerr<<e.what()<<'\n';suite.check("unexpected_test_exception",false);}
    const auto json=suite.json();
    if(argc>1){std::ofstream file(std::filesystem::path(argv[1]),std::ios::binary);file<<json;if(!file){std::cerr<<"Cannot write result JSON\n";return 2;}}
    std::cout<<(suite.failures()?"FAIL":"PASS")<<": "<<suite.results.size()<<" checks, "<<suite.failures()<<" failures\n";
    return suite.failures()?1:0;
}

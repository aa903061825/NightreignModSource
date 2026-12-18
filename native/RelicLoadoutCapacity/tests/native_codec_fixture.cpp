// Private PE fixture: native codec instructions execute, game entry point does not.
// No loader/import resolution, game process, network or save file is used.
#define NOMINMAX
#include <Windows.h>
#include <bcrypt.h>
#include "native_image_fixture.h"
#include <array>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include "../CodecPolicy.h"
using Image=abyss_fixture::Image;
using Byte=unsigned char;
static std::vector<std::pair<std::string,bool>> checks;
static void Check(bool b,const char* n){checks.emplace_back(n,b);std::cout<<n<<"="<<b<<std::endl;if(!b)throw std::runtime_error(n);}
template<class T> static T& At(void* p,size_t n){return *reinterpret_cast<T*>(static_cast<Byte*>(p)+n);}
static std::string Hash(const std::filesystem::path& p){
    std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("cannot read input PE");
    BCRYPT_ALG_HANDLE a{};BCRYPT_HASH_HANDLE h{};DWORD size{},done{};
    if(BCryptOpenAlgorithmProvider(&a,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0||BCryptGetProperty(a,BCRYPT_OBJECT_LENGTH,reinterpret_cast<Byte*>(&size),4,&done,0)<0)throw std::runtime_error("sha setup");
    std::vector<Byte> object(size);std::array<Byte,32> digest{};
    if(BCryptCreateHash(a,&h,object.data(),size,nullptr,0,0)<0)throw std::runtime_error("sha create");
    std::array<char,65536> chunk{};while(f){f.read(chunk.data(),chunk.size());if(f.gcount()&&BCryptHashData(h,reinterpret_cast<Byte*>(chunk.data()),DWORD(f.gcount()),0)<0)throw std::runtime_error("sha data");}
    if(BCryptFinishHash(h,digest.data(),32,0)<0)throw std::runtime_error("sha finish");BCryptDestroyHash(h);BCryptCloseAlgorithmProvider(a,0);
    std::ostringstream out;for(Byte b:digest)out<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(b);return out.str();
}
struct alignas(8) Node {std::array<Byte,0x60> b{};};
struct Tree {
    Node head;std::vector<std::unique_ptr<Node>> nodes;
    explicit Tree(size_t n){
        head.b[0x19]=1;for(size_t i=0;i<n;++i)nodes.push_back(std::make_unique<Node>());
        At<void*>(head.b.data(),0)=n?nodes.front()->b.data():head.b.data();
        At<void*>(head.b.data(),8)=n?nodes.front()->b.data():head.b.data();
        At<void*>(head.b.data(),16)=n?nodes.back()->b.data():head.b.data();
        for(size_t i=0;i<n;++i){auto p=nodes[i]->b.data();At<void*>(p,0)=head.b.data();At<void*>(p,8)=i?nodes[i-1]->b.data():head.b.data();At<void*>(p,16)=i+1<n?nodes[i+1]->b.data():head.b.data();}
    }
};
struct Owner {
    alignas(8) std::array<Byte,0x2000> b{};Tree shared{70},heroes{10};std::vector<std::unique_ptr<Tree>> vessels;
    explicit Owner(int generic,std::uint32_t salt){
        At<void*>(b.data(),8)=shared.head.b.data();At<size_t>(b.data(),16)=70;At<void*>(b.data(),0x20)=heroes.head.b.data();At<size_t>(b.data(),0x28)=10;
        At<size_t>(b.data(),0x1f78)=100;At<std::uint16_t>(b.data(),0x1f80)=70;At<std::uint16_t>(b.data(),0x1f82)=std::uint16_t(generic);
        for(int h=0;h<10;++h){vessels.push_back(std::make_unique<Tree>(generic));auto p=heroes.nodes[h]->b.data();p[0x20]=p[0x28]=Byte(h+1);p[0x29]=Byte(h);At<int>(p,0x2c)=19000+generic-1;At<void*>(p,0x38)=vessels[h]->head.b.data();At<size_t>(p,0x40)=generic;for(int j=0;j<generic;++j)Fill(*vessels[h]->nodes[j],19000+j,salt+10000*(h+1)+100*j);}
        for(int j=0;j<70;++j)Fill(*shared.nodes[j],1000+j,salt+100*j);
        for(int j=0;j<100;++j){auto p=b.data()+0x30+j*0x50;p[0]=1;p[1]=Byte(j%10+1);p[2]=Byte(j);p[3]=Byte(j);At<int>(p,0x2c)=19000+generic-1;for(int k=0;k<6;++k)At<std::uint32_t>(p,0x30+k*4)=salt+200000+100*j+k+1;At<std::uint64_t>(p,0x48)=0x1234567800000000ull+j;}
    }
    static void Fill(Node& n,int id,std::uint32_t first){At<int>(n.b.data(),0x1c)=At<int>(n.b.data(),0x20)=id;for(int k=0;k<6;++k)At<std::uint32_t>(n.b.data(),0x24+k*4)=first+k+1;}
};
static std::array<Byte,16> heroParam{},sharedParam{};
static size_t paramCalls{},remapCalls{},sortCalls{};
// Environmental boundary: known fixture vessel rows, not game parameter loading.
static void* ParamLookup(void* out,int id){++paramCalls;At<void*>(out,0)=id>=19000?heroParam.data():sharedParam.data();At<int>(out,8)=id;return out;}
// Environmental boundary: registry's already established mapping is represented
// by a deterministic +0x100000 transform; zero remains zero. The native loops,
// number of calls and all six destination fields remain real game instructions.
static std::uint32_t* Remap(void*,std::uint32_t* out,const std::uint32_t* in){++remapCalls;*out=*in?*in+0x100000:*in;return out;}
// Sort requires the game's allocator and changes only order metadata. Omitted
// explicitly; this fixture does not assert preset sorting or allocator lifetime.
static void Sort(void*){++sortCalls;}
static void Stub(Image& g,size_t rva,void* fn){std::array<Byte,12> code{0x48,0xb8};std::memcpy(code.data()+2,&fn,8);code[10]=0xff;code[11]=0xe0;g.Write(rva,code.data(),code.size());}
using Writer=bool(*)(void*,void*);using Reader=bool(*)(void*,void*,int);
struct alignas(8) Stream{std::array<Byte,0x30> b{};Stream(Byte* data,size_t size){At<Byte*>(b.data(),0x10)=data;At<size_t>(b.data(),0x18)=size;At<Byte*>(b.data(),0x20)=data;}};
static size_t nativeFaults{};
static bool InvokeWrite(Writer fn,void* owner,void* stream){__try{return fn(owner,stream);}__except(EXCEPTION_EXECUTE_HANDLER){++nativeFaults;return false;}}
static bool InvokeRead(Reader fn,void* owner,void* stream,int version=307){__try{return fn(owner,stream,version);}__except(EXCEPTION_EXECUTE_HANDLER){++nativeFaults;return false;}}
static void TestLegacyConversion(Reader read,int version){
    // Independently encoded documented legacy wire formats. Empty hero tree
    // avoids the unrelated legacy preset-selection matcher/allocator boundary.
    Owner target(5,5555);Tree noHeroes(0);At<void*>(target.b.data(),0x20)=noHeroes.head.b.data();At<size_t>(target.b.data(),0x28)=0;
    std::vector<Byte> wire(version<201?0xc00:0x1000);auto p=wire.data();
    At<std::uint16_t>(p,0)=version<201?1:2;At<std::uint16_t>(p,6)=1;At<std::uint16_t>(p,8)=1;
    At<int>(p,12)=1000;const int slots=version<201?3:6;for(int k=0;k<slots;++k)At<std::uint32_t>(p,16+k*4)=900+k;
    const size_t preset=(12+(version<201?16:28)+7)&~size_t(7);auto q=p+preset;q[0]=1;q[1]=2;q[2]=3;At<int>(q,4)=1000;for(int k=0;k<slots;++k)At<std::uint32_t>(q,8+k*4)=1900+k;At<std::uint64_t>(q,version<201?24:32)=0x1234567812345678ull;
    Stream stream(wire.data(),wire.size());Check(InvokeRead(read,target.b.data(),stream.b.data(),version),version<201?"native_pre201_decoder_conversion_succeeds":"native_201_to206_decoder_conversion_succeeds");
    bool vessel=true,presetHandles=true;for(int k=0;k<6;++k){vessel&=At<std::uint32_t>(target.shared.nodes[0]->b.data(),0x24+k*4)==(k<slots?900+k+0x100000u:0);presetHandles&=At<std::uint32_t>(target.b.data(),0x30+0x30+k*4)==(k<slots?1900+k+0x100000u:0);}
    Check(vessel,version<201?"native_pre201_three_slots_expand_to_six":"native_201_to206_six_vessel_slots_preserved");Check(presetHandles,version<201?"native_pre201_preset32_converts_to80":"native_201_to206_preset40_converts_to80");Check(At<std::uint64_t>(target.b.data(),0x30+0x48)==0x1234567812345678ull,"legacy_preset_timestamp_preserved");Check(At<int>(target.b.data(),0x30+99*0x50+0x2c)==-1,"legacy_missing_presets_use_native_empty_vessel");
}
static void Compare(const Owner& src,const Owner& dst,int generic,int presets=100){
    bool active=true,hero=true,shared=true,handles=true,last=true;
    for(int h=0;h<10;++h){active&=At<int>(const_cast<Byte*>(src.heroes.nodes[h]->b.data()),0x2c)==At<int>(const_cast<Byte*>(dst.heroes.nodes[h]->b.data()),0x2c);for(int j=0;j<generic;++j)for(int k=0;k<6;++k)hero&=At<std::uint32_t>(const_cast<Byte*>(dst.vessels[h]->nodes[j]->b.data()),0x24+k*4)==At<std::uint32_t>(const_cast<Byte*>(src.vessels[h]->nodes[j]->b.data()),0x24+k*4)+0x100000;}
    for(int j=0;j<70;++j)for(int k=0;k<6;++k)shared&=At<std::uint32_t>(const_cast<Byte*>(dst.shared.nodes[j]->b.data()),0x24+k*4)==At<std::uint32_t>(const_cast<Byte*>(src.shared.nodes[j]->b.data()),0x24+k*4)+0x100000;
    for(int j=0;j<presets;++j){auto a=const_cast<Byte*>(src.b.data())+0x30+j*0x50;auto b=const_cast<Byte*>(dst.b.data())+0x30+j*0x50;for(int k=0;k<6;++k)handles&=At<std::uint32_t>(b,0x30+k*4)==At<std::uint32_t>(a,0x30+k*4)+0x100000;last&=At<std::uint64_t>(a,0x48)==At<std::uint64_t>(b,0x48);}
    Check(active,"all_hero_active_vessels_preserved");Check(hero,"all_hero_relics_remapped");Check(shared,"all_shared_relics_remapped");Check(handles,"all_complete_preset_relics_remapped");Check(last,"all_complete_preset_last_fields_preserved");
}
struct OuterStream {
    void** vtable{};std::vector<Byte> bytes;size_t cursor{},calls{},shortCall{};bool write{};
    static std::uint64_t Transfer(void* self,void* data,std::uint64_t n){
        auto& s=*static_cast<OuterStream*>(self);++s.calls;size_t take=size_t(n);if(s.calls==s.shortCall&&take)--take;
        if(s.write){s.bytes.resize(s.cursor+take);std::memcpy(s.bytes.data()+s.cursor,data,take);}
        else {take=std::min(take,s.bytes.size()-std::min(s.cursor,s.bytes.size()));if(take)std::memcpy(data,s.bytes.data()+s.cursor,take);}
        s.cursor+=take;return take;
    }
    explicit OuterStream(bool writing=false):write(writing){static void* table[4]{nullptr,nullptr,nullptr,reinterpret_cast<void*>(&Transfer)};vtable=table;}
};
static std::vector<Byte> Envelope(const std::vector<Byte>& payload,std::uint16_t version=3){std::vector<Byte> b(payload.size()+8);At<std::uint16_t>(b.data(),0)=0xc2;At<std::uint16_t>(b.data(),2)=version;At<std::uint32_t>(b.data(),4)=std::uint32_t(payload.size());std::memcpy(b.data()+8,payload.data(),payload.size());return b;}
static void TestInstall(Image& game,HMODULE module,const Owner& source){
    auto install=reinterpret_cast<bool(*)(void*)>(GetProcAddress(module,"RelicFixtureInstall"));Check(install!=nullptr,"actual_install_export_available");
    const Byte originalLimit=117;game.Write(0x27bf96a,&originalLimit,1);std::array<Byte,16> reader{},writer{};std::memcpy(reader.data(),game.bytes+0x1dfb90,16);std::memcpy(writer.data(),game.bytes+0x1dfca0,16);
    const Byte originalReader=game.bytes[0x1e0d50],wrong=0x90;game.Write(0x1e0d50,&wrong,1);Check(!install(game.bytes),"install_rejects_wrong_inner_reader_opcode");Check(game.bytes[0x27bf96a]==117&&std::memcmp(reader.data(),game.bytes+0x1dfb90,16)==0&&std::memcmp(writer.data(),game.bytes+0x1dfca0,16)==0,"failed_install_leaves_limit_and_both_outer_entries_unchanged");game.Write(0x1e0d50,&originalReader,1);
    auto exportedWrite=reinterpret_cast<Writer>(GetProcAddress(module,"RelicFixtureWrite"));OuterStream refused(true);Check(!InvokeWrite(exportedWrite,const_cast<Byte*>(source.b.data()),&refused)&&refused.bytes.empty(),"failed_activation_gate_refuses_writes");
    Check(install(game.bytes),"actual_minhook_install_succeeds_on_pinned_image");Check(game.bytes[0x27bf96a]==127,"install_sets_modern_limit_127");Check(std::memcmp(reader.data(),game.bytes+0x1dfb90,16)!=0&&std::memcmp(writer.data(),game.bytes+0x1dfca0,16)!=0,"install_patches_both_outer_entries");
    auto hookedWrite=reinterpret_cast<Writer>(game.bytes+0x1dfca0);auto hookedRead=reinterpret_cast<Reader>(game.bytes+0x1dfb90);OuterStream output(true);Check(InvokeWrite(hookedWrite,const_cast<Byte*>(source.b.data()),&output)&&output.bytes.size()==0x3008,"native_outer_entry_routes_to_expanded_writer");
    Owner restored(5,7777);OuterStream input;input.bytes=output.bytes;Check(InvokeRead(hookedRead,restored.b.data(),&input),"native_outer_entry_routes_to_compatible_reader");Compare(source,restored,5);
    // Keep module loaded until process exit: installed hooks target its code.
}
static void TestWrappers(Image& game,const wchar_t* dll,const Owner& source,const std::vector<Byte>& nativeExpanded,const std::vector<Byte>& nativeOld){
    HMODULE module=LoadLibraryW(dll);Check(module!=nullptr,"fixture_dll_loaded_without_production_start_thread");
    auto bind=reinterpret_cast<void(*)(void*)>(GetProcAddress(module,"RelicFixtureBind"));auto write=reinterpret_cast<Writer>(GetProcAddress(module,"RelicFixtureWrite"));auto read=reinterpret_cast<Reader>(GetProcAddress(module,"RelicFixtureRead"));Check(bind&&write&&read,"fixture_exports_present");bind(game.bytes);
    OuterStream written(true);Check(InvokeWrite(write,const_cast<Byte*>(source.b.data()),&written),"production_wrapper_writes_expanded_native_body");Check(written.bytes.size()==0x3008,"production_wrapper_writes_consistent_header_and_body_length");Check(At<std::uint32_t>(written.bytes.data(),4)==0x3000,"production_header_size_is_0x3000");Check(std::memcmp(written.bytes.data()+8,nativeExpanded.data(),0x3000)==0,"production_body_equals_native_writer");
    Owner loaded(5,9999);OuterStream input;input.bytes=written.bytes;Check(InvokeRead(read,loaded.b.data(),&input),"production_wrapper_reads_native_expanded_body");Compare(source,loaded,5);
    for(size_t shortCall:{1u,2u}){
        OuterStream output(true);output.shortCall=shortCall;Check(!InvokeWrite(write,const_cast<Byte*>(source.b.data()),&output),shortCall==1?"production_wrapper_rejects_short_header_write":"production_wrapper_rejects_short_body_write");
        Owner untouched(5,8888);auto before=untouched.b;OuterStream in;in.bytes=written.bytes;in.shortCall=shortCall;auto maps=remapCalls;Check(!InvokeRead(read,untouched.b.data(),&in),shortCall==1?"production_wrapper_rejects_short_header_read":"production_wrapper_rejects_short_body_read");Check(untouched.b==before&&remapCalls==maps,"short_read_never_reaches_native_decoder");
    }
    Owner invalidOwner(5,9999);At<size_t>(invalidOwner.b.data(),0x1f78)=101;OuterStream out(true);Check(!InvokeWrite(write,invalidOwner.b.data(),&out)&&out.bytes.empty(),"invalid_owner_refused_before_output_commit");
    std::vector<Byte> old(nativeOld.begin(),nativeOld.begin()+0x2c00);old[13]=99;const auto saved=old;bool repaired=false;auto temp=old;Check(relic::PrepareRead(temp,3,307,&repaired)&&repaired&&temp.size()==0x3000,"policy_salvages_only_temporary_old_five_buffer");
    Owner recovered(5,9999);OuterStream oldInput;oldInput.bytes=Envelope(old);const auto exactInput=oldInput.bytes;Check(InvokeRead(read,recovered.b.data(),&oldInput),"production_wrapper_reads_truncated_legacy_five");Check(oldInput.bytes==exactInput&&old==saved,"legacy_input_bytes_remain_unchanged");Compare(source,recovered,5,97);Check(recovered.heroes.nodes[0]->b[0x29]==255,"missing_tail_preset_index_cleared");
    for(size_t j=97;j<100;++j){auto p=recovered.b.data()+0x30+j*0x50;Check(At<int>(p,0x2c)==-1,"missing_tail_preset_vessel_is_native_empty");bool empty=true;for(int k=0;k<6;++k)empty&=At<std::uint32_t>(p,0x30+k*4)==0;Check(empty&&p[0]==0,"missing_tail_preset_handles_and_enabled_flag_empty");}
    Owner malformed(5,9999);OuterStream bad;bad.bytes=written.bytes;At<std::uint16_t>(bad.bytes.data(),8+2)=11;const auto maps=remapCalls;Check(!InvokeRead(read,malformed.b.data(),&bad)&&maps==remapCalls,"malformed_payload_rejected_before_native_decode");TestInstall(game,module,source);
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3&&argc!=4){std::cerr<<"usage: NativeCodecFixture game.exe report.json [fixture.dll]\n";return 2;}bool pass=false;
    try{
        Check(Hash(argv[1])=="9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a","pinned_game_sha256");
        Image game(argv[1],true);heroParam[8]=0x0b;
        Stub(game,0xe6cbc0,reinterpret_cast<void*>(&ParamLookup));Stub(game,0x69f820,reinterpret_cast<void*>(&Remap));Stub(game,0x1e17a0,reinterpret_cast<void*>(&Sort));
        const size_t managerSentinel=1;game.Write(0x3c131c8,&managerSentinel,8);
        auto write=reinterpret_cast<Writer>(game.bytes+0x1e14a0);auto read=reinterpret_cast<Reader>(game.bytes+0x1e0d50);
        Owner five(5,1000);std::vector<Byte> old(0x2c00+32,0xcd),expanded(0x3000+32,0xcd);std::fill(old.begin(),old.begin()+0x2c00,Byte{0});std::fill(expanded.begin(),expanded.begin()+0x3000,Byte{0});
        Stream shortStream(old.data(),0x2c00);Check(!InvokeWrite(write,five.b.data(),shortStream.b.data()),"original_five_vessel_writer_reports_capacity_failure");Check(std::all_of(old.begin()+0x2c00,old.end(),[](Byte b){return b==0xcd;}),"failed_writer_guard_unchanged");
        Stream large(expanded.data(),0x3000);Check(InvokeWrite(write,five.b.data(),large.b.data()),"expanded_five_vessel_writer_succeeds");Check(At<Byte*>(large.b.data(),0x10)-expanded.data()==11456,"expanded_native_size_is_11456");Check(std::all_of(expanded.begin()+0x3000,expanded.end(),[](Byte b){return b==0xcd;}),"expanded_writer_guard_unchanged");
        Owner rejected(5,9000);auto before=rejected.b;Stream rejectStream(expanded.data(),0x3000);Check(!InvokeRead(read,rejected.b.data(),rejectStream.b.data()),"original_decoder_rejects_120_records");Check(before==rejected.b,"original_reject_does_not_mutate_owner");
        const std::array<Byte,3> original{0x83,0xf9,0x75};Check(std::memcmp(game.bytes+0x27bf968,original.data(),3)==0,"modern_limit_opcode_verified");const Byte limit=127;game.Write(0x27bf96a,&limit,1);
        // ONLY this compare is changed, as in the production coordinated fix.
        Owner restored(5,9000);Stream readLarge(expanded.data(),0x3000);remapCalls=0;Check(InvokeRead(read,restored.b.data(),readLarge.b.data()),"patched_native_decoder_accepts_expanded_five");Check(remapCalls==1320,"native_decoder_remaps_120_vessels_and_100_presets");Compare(five,restored,5);
        Owner four(4,2000);std::vector<Byte> legacy(0x2c00);Stream oldWrite(legacy.data(),legacy.size());Check(InvokeWrite(write,four.b.data(),oldWrite.b.data()),"old_four_vessel_native_writer_succeeds");
        Owner upgraded(5,7777);std::array<std::array<Byte,0x1c>,10> added{};for(int h=0;h<10;++h)std::memcpy(added[h].data(),upgraded.vessels[h]->nodes[4]->b.data()+0x20,0x1c);
        Stream oldRead(legacy.data(),legacy.size());remapCalls=0;Check(InvokeRead(read,upgraded.b.data(),oldRead.b.data()),"old_four_vessel_native_decoder_into_five_succeeds");Check(remapCalls==1260,"old_four_vessel_remap_count");Compare(four,upgraded,4);for(int h=0;h<10;++h)Check(std::memcmp(added[h].data(),upgraded.vessels[h]->nodes[4]->b.data()+0x20,0x1c)==0,"new_fifth_vessel_defaults_preserved");
        Check(sortCalls==2,"modern_sort_boundary_invoked_twice");TestLegacyConversion(read,200);TestLegacyConversion(read,206);Check(sortCalls==4,"legacy_sort_boundary_invoked_twice");if(argc==4)TestWrappers(game,argv[3],five,expanded,old);Check(paramCalls>0,"native_tree_lookup_and_parameter_boundary_executed");Check(nativeFaults==0,"no_native_exception_hidden_as_failure");pass=true;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';}
    std::ofstream out(std::filesystem::path(argv[2]),std::ios::binary);out<<"{\"status\":\""<<(pass?"PASS":"FAIL")<<"\",\"nativeCodecExecuted\":true,\"gameLaunched\":false,\"saveFilesAccessed\":false,\"gameplayVerified\":false,\"environmentalStubs\":[\"E6CBC0 parameter lookup\",\"69F820 registry remap\",\"1E17A0 preset order rebuild\"],\"fixtureOnlyChanges\":[\"private PE DIR64 relocation\",\"3C131C8 nonnull manager sentinel\",\"27BF96A modern record ceiling 117 to 127\"],\"checks\":[";
    for(size_t i=0;i<checks.size();++i)out<<(i?",":"")<<"{\"name\":\""<<checks[i].first<<"\",\"pass\":"<<(checks[i].second?"true":"false")<<"}";out<<"]}\n";return pass&&out?0:1;
}

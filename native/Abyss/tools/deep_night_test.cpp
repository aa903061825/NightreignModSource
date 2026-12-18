// Isolated fixture for the production provider. It constructs private PE images
// from the pinned files; no loader, game entrypoint, process attachment, server,
// save file, or nrsc instruction is used. Only four leaf/getter paths execute.
#include <windows.h>
#include "deep_night.h"
#include "abyss_native_entry.h"
#include "abyss_native_detail.h"
#include <algorithm>
#include "deep_night_contract.h"
#include "MinHook.h"
#include <array>
#include <atomic>
#include <barrier>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
namespace c=abyss_deepnight_contract;
static std::vector<std::pair<std::string,bool>> checks;
static std::vector<std::string> logs;
static std::mutex logMutex;
static std::string observedNrsc="absent";
static void Log(const char* format,...){
    char line[65536]{};va_list args;va_start(args,format);vsnprintf(line,sizeof line,format,args);va_end(args);
    std::lock_guard<std::mutex> lock(logMutex);logs.emplace_back(line);
}
static void Check(bool ok,const char* name){checks.emplace_back(name,ok);if(!ok)throw std::runtime_error(name);}
#include "native_image_fixture.h"
using Image=abyss_fixture::Image;
struct MinHookScope{MinHookScope(){Check(MH_Initialize()==MH_OK,"minhook_initialized_in_fixture_only");}~MinHookScope(){MH_Uninitialize();}};
struct alignas(8) RotationView{std::uintptr_t allocator,begin,end,capacity;std::uint32_t opaque,padding;};
struct alignas(8) Ref{int id;unsigned short version,padding;std::uintptr_t row;};
static void Marker(){}
static void WriteReport(const std::filesystem::path& path,bool passed){
    std::filesystem::create_directories(path.parent_path());std::ofstream out(path,std::ios::binary);
    out<<"{\n  \"status\":\""<<(passed?"PASS":"FAIL")<<"\",\n  \"schema\":\"EldenNR.Abyss.DeepNightFixture.v1\",\n"
       <<"  \"gameLaunched\":false,\n  \"nativeEntrypointsCalled\":false,\n  \"nrscInstructionsExecuted\":false,\n"
       <<"  \"networkUsed\":false,\n  \"saveFilesAccessed\":false,\n  \"gameplayVerified\":false,\n  \"coopVerified\":false,\n"
       <<"  \"level\":5,\n  \"sovereignIndices\":[0,1,2,3,4,5,6],\n  \"coreSetterPreserved\":"<<(passed?"true":"false")<<",\n"
       <<"  \"expectedGameSha256\":\""<<c::gameSha256<<"\",\n  \"observedNrscSha256\":\""<<observedNrsc<<"\",\n  \"checks\":{\n";
    for(size_t i=0;i<checks.size();++i)out<<"    \""<<checks[i].first<<"\":"<<(checks[i].second?"true":"false")<<(i+1<checks.size()?",":"")<<"\n";
    out<<"  }\n}\n";out.close();if(!out)throw std::runtime_error("cannot write fixture report");
    std::ofstream log(path.parent_path()/"deep-night-fixture.log",std::ios::binary);for(const auto& line:logs)log<<line<<'\n';
}
int wmain(int argc,wchar_t** argv){
    if(argc!=4){std::cerr<<"Usage: AbyssDeepNightTests game.exe nrsc.dll|- report.json  (- = launch without Seamless)\n";return 2;}
    bool passed=false;
    try{
        // Without Seamless (the private-server profile) the provider gets no nrsc module view.
        const bool seamless=wcscmp(argv[2],L"-")!=0;
        Image game(argv[1]),nrsc(seamless?argv[2]:argv[1]);MinHookScope minhook;
        abyss_deepnight::ModuleView g{game.base(),argv[1]},n=seamless?abyss_deepnight::ModuleView{nrsc.base(),argv[2]}:abyss_deepnight::ModuleView{};
        std::array<unsigned char,14> coreBefore{};std::memcpy(coreBefore.data(),game.bytes+c::coreFlagSetterRva,coreBefore.size());
        Check(coreBefore==c::coreFlagSetterBytes,"input_core_setter_matches_pinned_original");
        auto wrongGame=g;wrongGame.path=argv[2];Check(!abyss_deepnight::Install(wrongGame,n,Log),"unknown_game_sha256_rejected");
        // nrsc is not pinned: any loaded Seamless image (original or rebuilt) is accepted and only logged.
        if(seamless)Check(abyss_deepnight::FileSha256(argv[2],observedNrsc),"nrsc_hash_readable_for_log");
        auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(game.bytes);auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(game.bytes+dos->e_lfanew);
        const auto timestamp=nt->FileHeader.TimeDateStamp;nt->FileHeader.TimeDateStamp^=1;
        Check(!abyss_deepnight::Install(g,n,Log),"changed_memory_header_rejected");nt->FileHeader.TimeDateStamp=timestamp;
        const unsigned char foreign=0xCC;game.Write(c::availabilityRva,&foreign,1);
        Check(!abyss_deepnight::Install(g,n,Log),"foreign_getter_patch_rejected_before_commit");
        Check(game.bytes[c::availabilityRva]==foreign&&!std::memcmp(game.bytes+c::gradeRva,c::gradeBytes.data(),c::gradeBytes.size())&&
            !std::memcmp(game.bytes+c::rotationRva,c::rotationBytes.data(),c::rotationBytes.size())&&
            !std::memcmp(game.bytes+c::unlockRva,c::unlockBytes.data(),c::unlockBytes.size()),"negative_preflight_left_all_sites_unchanged");
        game.Write(c::availabilityRva,c::availabilityBytes.data(),1);
        alignas(8) std::array<unsigned char,0xD00> configuration{};
        const auto configurationAddress=reinterpret_cast<std::uintptr_t>(configuration.data());game.Write(0x3C13258,&configurationAddress,sizeof configurationAddress);
        Check(abyss_deepnight::Install(g,n,Log)&&abyss_deepnight::Ready(),
            seamless?"production_provider_installed_on_private_pinned_images":"production_provider_installed_without_seamless");
        bool loggedNrsc=false;for(const auto& line:logs)loggedNrsc=loggedNrsc||(line.find("DEEP_NIGHT_READY")!=std::string::npos&&line.find("nrsc_sha256="+observedNrsc)!=std::string::npos);
        Check(loggedNrsc,"ready_log_records_actual_nrsc_identity");
        Check(abyss_entry::runtime.Install(game.base()),"existing_native_entrance_coexists_with_builtin_provider");
        Check(abyss_detail::runtime.Install(game.base()),"existing_native_detail_coexists_with_builtin_provider");
        Check(!std::memcmp(game.bytes+c::coreFlagSetterRva,coreBefore.data(),coreBefore.size()),"four_hooks_leave_core_setter_original");
        using Availability=std::uint32_t(*)();using Grade=std::uint32_t(*)(std::uint32_t);
        using Rotation=const RotationView*(*)(const void*);using Unlock=int*(*)(const void*,int*);
        const auto availability=reinterpret_cast<Availability>(game.base()+c::availabilityRva);
        const auto grade=reinterpret_cast<Grade>(game.base()+c::gradeRva);
        const auto rotation=reinterpret_cast<Rotation>(game.base()+c::rotationRva);
        const auto unlock=reinterpret_cast<Unlock>(game.base()+c::unlockRva);
        Check(availability()==1&&configuration[0xB40]==0,"availability_override_without_singleton_write");
        bool levels=true;for(auto points:{0u,1u,999u,1000u,6000u,9999u,0xffffffffu})levels=levels&&grade(points)==5;
        Check(levels,"grade_is_five_for_every_native_points_input");
        std::array<unsigned char,68> row{};int flag=130;std::memcpy(row.data()+12,&flag,4);const auto rowBefore=row;
        Ref ref{100,1,0,reinterpret_cast<std::uintptr_t>(row.data())};const Ref refBefore=ref;int output=-1;
        Check(unlock(&ref,&output)==&output&&output==0,"id100_unlock_condition_is_zero");
        Check(row==rowBefore&&!std::memcmp(&ref,&refBefore,sizeof ref),"unlock_changes_neither_param_row_nor_handle");
        bool otherRows=true;for(int id:{0,10,11,12,13,14,15,16,18,3000}){ref.id=id;output=-1;otherRows=otherRows&&unlock(&ref,&output)==&output&&output==130;}
        Check(otherRows,"all_other_menu_unlock_conditions_preserved");
        std::array<std::uintptr_t,4> allocator{};std::array<signed char,2> previous{2,4};
        alignas(8) std::array<unsigned char,128> owner{};
        RotationView view{reinterpret_cast<std::uintptr_t>(allocator.data()),reinterpret_cast<std::uintptr_t>(previous.data()),reinterpret_cast<std::uintptr_t>(previous.data()+previous.size()),reinterpret_cast<std::uintptr_t>(previous.data()+previous.size()),0x1234abcd,0x55667788};
        std::memcpy(owner.data()+0x30,&view,sizeof view);const auto ownerBefore=owner;
        // Actual return-address scoping on both pinned UI calls. No native
        // menu body executes: only this private caller and the real getter.
        for(std::uint32_t callSite:{0x9E96B4u,0x9EF173u}){
            std::array<unsigned char,14> stub{0x48,0x83,0xec,0x28,0xe8,0,0,0,0,0x48,0x83,0xc4,0x28,0xc3};
            const auto delta=static_cast<std::int32_t>(c::rotationRva-callSite-5);
            std::memcpy(stub.data()+5,&delta,4);
            std::array<unsigned char,14> before{};std::memcpy(before.data(),game.bytes+callSite-4,before.size());
            game.Write(callSite-4,stub.data(),stub.size());
            const auto uiCaller=reinterpret_cast<Rotation>(game.base()+callSite-4);
            const auto* native=uiCaller(owner.data());
            Check(native==reinterpret_cast<const RotationView*>(owner.data()+0x30)&&
                  native->end-native->begin==2&&owner==ownerBefore,
                  callSite==0x9E96B4?"native_menu_rotation_rows_preserved":"native_selection_refresh_rotation_preserved");
            game.Write(callSite-4,before.data(),before.size());
        }
        const auto* supplied=rotation(owner.data());
        Check(supplied&&supplied!=reinterpret_cast<const RotationView*>(owner.data()+0x30)&&supplied->end-supplied->begin==7&&
            !std::memcmp(reinterpret_cast<const void*>(supplied->begin),c::sovereignIndices.data(),7),"seven_distinct_native_sovereign_indices_supplied");
        Check(supplied->allocator==view.allocator&&supplied->opaque==view.opaque&&supplied->padding==view.padding&&owner==ownerBefore&&previous[0]==2&&previous[1]==4,"rotation_preserves_native_allocator_opaque_fields_and_storage");
        const auto saved=view.allocator;view.allocator=0;std::memcpy(owner.data()+0x30,&view,sizeof view);
        Check(rotation(owner.data())==reinterpret_cast<const RotationView*>(owner.data()+0x30),"invalid_native_rotation_view_is_not_replaced");
        view.allocator=saved;std::memcpy(owner.data()+0x30,&view,sizeof view);
        std::barrier barrier(4);std::array<std::uintptr_t,4> shadows{};std::atomic<bool> threadedOk{true};std::array<std::thread,4> threads;
        for(unsigned i=0;i<4;++i)threads[i]=std::thread([&,i]{
            alignas(8) std::array<unsigned char,128> own{};auto local=view;local.opaque=i+10;std::memcpy(own.data()+0x30,&local,sizeof local);
            const auto result=rotation(own.data());shadows[i]=reinterpret_cast<std::uintptr_t>(result);barrier.arrive_and_wait();
            if(result->opaque!=i+10||result->end-result->begin!=7)threadedOk=false;
        });
        for(auto& thread:threads)thread.join();std::set<std::uintptr_t> addresses(shadows.begin(),shadows.end());
        Check(threadedOk&&addresses.size()==4,"concurrent_rotation_views_do_not_alias");
        // Diagnose a simulated foreign Core detour only in the private image.
        // The setter is never called, and the observer must not alter this stub.
        const size_t stubAt=game.size-0x1000;std::array<unsigned char,14> savedStub{};std::memcpy(savedStub.data(),game.bytes+stubAt,14);
        std::array<unsigned char,14> stub{0xFF,0x25,0,0,0,0};const auto marker=reinterpret_cast<std::uintptr_t>(&Marker);std::memcpy(stub.data()+6,&marker,8);game.Write(stubAt,stub.data(),stub.size());
        std::array<unsigned char,14> jump=coreBefore;jump[0]=0xE9;const auto delta=static_cast<std::int32_t>(stubAt-c::coreFlagSetterRva-5);std::memcpy(jump.data()+1,&delta,4);game.Write(c::coreFlagSetterRva,jump.data(),jump.size());
        abyss_deepnight::ReportCoreSetterOwner(Log);
        Check(!std::memcmp(game.bytes+c::coreFlagSetterRva,jump.data(),jump.size()),"core_owner_diagnostic_is_read_only");
        bool traced=false;for(const auto& line:logs)traced=traced||(line.find("DEEP_NIGHT_CORE_OWNER_HOP|hop=1")!=std::string::npos&&line.find("owner=")!=std::string::npos);
        Check(traced,"core_owner_diagnostic_follows_private_trampoline_to_module");
        game.Write(c::coreFlagSetterRva,coreBefore.data(),coreBefore.size());game.Write(stubAt,savedStub.data(),savedStub.size());
        Check(abyss_deepnight::Disable()&&!abyss_deepnight::Ready(),"owned_getters_disable_and_restore");
        Check(availability()==0&&grade(1000)==1,"native_availability_and_grade_resume_after_disable");
        ref.id=100;output=-1;Check(unlock(&ref,&output)==&output&&output==130&&rotation(owner.data())==reinterpret_cast<const RotationView*>(owner.data()+0x30),"native_unlock_and_rotation_resume_after_disable");
        Check(!std::memcmp(game.bytes+c::coreFlagSetterRva,coreBefore.data(),coreBefore.size()),"core_setter_unchanged_after_complete_test");
        const auto stats=abyss_deepnight::ReadStats();Check(stats.availability>0&&stats.grade>=7&&stats.rotation>=5&&stats.unlock>0&&stats.rotationRejected>0,"production_getter_counters_record_real_fixture_calls");
        passed=true;
    }catch(const std::exception& error){std::cerr<<"FAILED: "<<error.what()<<'\n';}
    try{WriteReport(argv[3],passed);}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
    std::cout<<(passed?"DEEP_NIGHT_FIXTURE_PASS":"DEEP_NIGHT_FIXTURE_FAIL")<<" checks="<<checks.size()<<" gameLaunched=false coopVerified=false\n";
    return passed?0:1;
}

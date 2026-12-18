// Complete production departure installation on real, SHA-pinned private PE
// images with loader DIR64 relocations. Never loads or starts the game/NRSC.
#include <Windows.h>
#include "abyss_native_departure.h"
#include "abyss_native_entry.h"
#include "abyss_native_detail.h"
#include "native_image_fixture.h"
#include <array>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
namespace c=abyss_departure_contract;
using abyss_fixture::Image;
static std::vector<std::pair<std::string,bool>> checks;
static std::vector<std::string> logs;
static void Check(bool ok,const std::string& name){checks.emplace_back(name,ok);if(!ok)throw std::runtime_error(name);}
static void Log(const char* format,...){char text[2048]{};va_list args;va_start(args,format);vsnprintf(text,sizeof text,format,args);va_end(args);logs.emplace_back(text);}
static void __fastcall Marker(void*){}
struct HookScope{bool alive=true;HookScope(){Check(MH_Initialize()==MH_OK,"fixture_minhook_initialized");}~HookScope(){if(alive)MH_Uninitialize();}};
static constexpr std::array<std::uint32_t,4> hookRvas={c::updateRva,c::acceptedRva,c::confirmRva,c::cancelRva};
using Saved=std::array<std::array<unsigned char,32>,4>;
static Saved Save(const Image& image){Saved out{};for(size_t i=0;i<hookRvas.size();++i)std::memcpy(out[i].data(),image.bytes+hookRvas[i],out[i].size());return out;}
static bool Same(const Image& image,const Saved& before){return before==Save(image);}
static bool LegacyRawGuard(const Image& image){
 if(!abyss_menu::GuardGame(image.base()))return false;
 for(const auto& sig:c::signatures)if(std::memcmp(image.bytes+sig.rva,sig.bytes.data(),sig.size))return false;
 return true;
}
static void Report(const std::filesystem::path& path,bool passed,std::uintptr_t base,size_t relocations,size_t mutations){
 std::filesystem::create_directories(path.parent_path());std::ofstream out(path,std::ios::binary);
 out<<"{\n\"status\":\""<<(passed?"PASS":"FAIL")<<"\",\n\"checks\":"<<checks.size()<<",\n"
    <<"\"actualProductionInstaller\":true,\"actualMinHookTransaction\":true,\"PE_DIR64_relocationsApplied\":"<<relocations<<",\n"
    <<"\"mappedBase\":"<<base<<",\"preferredBase\":"<<c::preferredImageBase<<",\"mutatedGuardBytesRejected\":"<<mutations<<",\n"
    <<"\"oldRawComparisonFailureReproduced\":"<<(passed?"true":"false")<<",\"exactRebasedPointerValidation\":true,\n"
    <<"\"gameSha256\":\""<<c::gameSha256<<"\",\"gameLaunched\":false,\"gameEntryPointCalled\":false,\"gameModified\":false,\"networkUsed\":false,\"coopVerified\":false,\n\"results\":{\n";
 for(size_t i=0;i<checks.size();++i)out<<'"'<<checks[i].first<<"\":"<<(checks[i].second?"true":"false")<<(i+1<checks.size()?",":"")<<'\n';
 out<<"}\n}\n";out.close();if(!out)throw std::runtime_error("cannot write installation report");
 auto logpath=path;logpath.replace_extension("log");std::ofstream log(logpath,std::ios::binary);for(const auto& line:logs)log<<line<<'\n';
}
int wmain(int argc,wchar_t** argv){
 if(argc!=5){std::cerr<<"Usage: AbyssDepartureInstallTests game.exe nrsc.dll report.json allocationBase\n";return 2;}
 bool passed=false;std::uintptr_t mapped=0;size_t relocations=0,mutations=0;
 try{
  const auto allocation=static_cast<std::uintptr_t>(std::wcstoull(argv[4],nullptr,0));
  Image game(argv[1],true,allocation),nrsc(argv[2]);HookScope scope;
  mapped=game.base();relocations=game.relocationCount;
  Check(mapped!=game.preferredBase&&(!allocation||mapped==allocation),"actual_nonpreferred_image_base");
  Check(relocations>0,"actual_PE_relocation_directory_applied");
  Check(!LegacyRawGuard(game),"v11r2_fixed_byte_guard_reproduces_startup_rejection");
  std::uint64_t target=0;std::memcpy(&target,game.bytes+0x9EB595,8);
  Check(target==mapped+0x593C40,"loader_relocated_inline_address_is_not_a_version_change");
  abyss_departure::InstallIssue issue{};
  Check(abyss_departure::Guard(mapped,&issue),"production_exact_relocated_guard_passes");
  const auto saved=Save(game);std::array<unsigned char,14> core{};std::memcpy(core.data(),game.bytes+0x5E79F0,core.size());
  auto& runtime=abyss_departure::runtime;
  abyss_deepnight::ModuleView valid{mapped,argv[1]},wrong{mapped,argv[2]};
  Check(!runtime.Install(wrong,Log)&&runtime.installStage==abyss_departure::InstallStage::HashMismatch,"different_file_sha_rejected");
  Check(Same(game,saved),"hash_rejection_writes_no_hooks");
  wrong.path=std::wstring(argv[1])+L".missing-v11r3-fixture";
  Check(!runtime.Install(wrong,Log)&&runtime.installStage==abyss_departure::InstallStage::HashRead,"missing_file_has_distinct_diagnostic");
  auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(game.bytes);auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(game.bytes+dos->e_lfanew);
  nt->FileHeader.TimeDateStamp^=1;
  Check(!runtime.Install(valid,Log)&&runtime.installStage==abyss_departure::InstallStage::MenuContract,"changed_memory_header_rejected_after_file_hash");nt->FileHeader.TimeDateStamp^=1;
  // Exercise every unique guarded byte, including all eight rebased pointer
  // bytes. There are no wildcard holes for unexpected patches to hide in.
  std::set<std::uint32_t> positions;
  for(const auto& sig:c::signatures)for(unsigned i=0;i<sig.size;++i)positions.insert(sig.rva+i);
  for(const auto at:positions){
   const unsigned char original=game.bytes[at],changed=original^0x01;game.Write(at,&changed,1);
   const bool rejected=!abyss_departure::Guard(mapped,&issue)&&issue.stage==abyss_departure::InstallStage::SignatureBytes&&issue.rva==at;
   game.Write(at,&original,1);Check(rejected,"changed_byte_rejected_"+std::to_string(at));++mutations;
  }
  const std::uint64_t diskPointer=c::preferredImageBase+0x593C40;
  game.Write(0x9EB595,&diskPointer,8);
  Check(!runtime.Install(valid,Log)&&runtime.installStage==abyss_departure::InstallStage::SignatureBytes,"unrelocated_or_stale_address_is_rejected");
  game.Write(0x9EB595,&target,8);
  const auto vt=c::confirmVtableRva+16;const std::uint64_t correctInvoke=mapped+c::confirmRva,wrongInvoke=correctInvoke+1;
  game.Write(vt,&wrongInvoke,8);
  Check(!runtime.Install(valid,Log)&&runtime.installStage==abyss_departure::InstallStage::ConfirmVtable,"wrong_relocated_confirm_vtable_rejected");game.Write(vt,&correctInvoke,8);
  Check(Same(game,saved),"all_preflight_rejections_preserve_hook_sites");
  // A pre-existing, disabled hook makes the third create fail. The production
  // installer must roll back only its first two hooks and preserve this owner.
  void* prior=nullptr;auto confirm=reinterpret_cast<void*>(mapped+c::confirmRva);
  Check(MH_CreateHook(confirm,reinterpret_cast<void*>(Marker),&prior)==MH_OK,"third_site_fixture_owner_created");
  Check(!runtime.Install(valid,Log)&&runtime.installStage==abyss_departure::InstallStage::CreateHook&&runtime.installRva==c::confirmRva&&runtime.installCode==MH_ERROR_ALREADY_CREATED,"partial_install_failure_identifies_exact_site_and_minhook_status");
  Check(!runtime.Enabled()&&Same(game,saved),"partial_install_was_not_published_or_left_patched");
  Check(MH_RemoveHook(reinterpret_cast<void*>(mapped+c::updateRva))==MH_ERROR_NOT_CREATED,"first_owned_hook_removed_on_failure");
  Check(MH_RemoveHook(reinterpret_cast<void*>(mapped+c::acceptedRva))==MH_ERROR_NOT_CREATED,"second_owned_hook_removed_on_failure");
  Check(MH_RemoveHook(confirm)==MH_OK,"unrelated_preexisting_hook_not_removed_by_rollback");
  Check(runtime.Install(valid,Log)&&runtime.Enabled()&&runtime.installStage==abyss_departure::InstallStage::Ready,"complete_production_installer_succeeds_after_failure");
  Check(runtime.original.update&&runtime.original.accepted&&runtime.original.confirm&&runtime.original.cancel,"all_four_actual_trampolines_exist");
  for(const auto at:hookRvas)Check(MH_EnableHook(reinterpret_cast<void*>(mapped+at))==MH_ERROR_ENABLED,"actual_hook_enabled_"+std::to_string(at));
  Check(runtime.Install(valid,Log),"same_image_install_is_idempotent");
  Check(abyss_entry::runtime.Install(mapped),"native_row_3000_coexists_after_departure_install");
  Check(abyss_detail::runtime.Install(mapped),"native_detail_coexists_after_departure_install");
  abyss_deepnight::ModuleView seamless{nrsc.base(),argv[2]};
  Check(abyss_deepnight::Install(valid,seamless,Log),"unchanged_builtin_deepnight_provider_coexists");
  Check(std::memcmp(core.data(),game.bytes+0x5E79F0,core.size())==0,"core_5E79F0_owner_untouched");
  Check(abyss_deepnight::Disable(),"fixture_builtin_provider_disabled");
  Check(MH_Uninitialize()==MH_OK,"fixture_all_hooks_removed");scope.alive=false;
  runtime.installed=false;runtime.Cancel();
  Check(Same(game,saved),"full_install_disable_restores_exact_relocated_original_bytes");
  Check(std::memcmp(core.data(),game.bytes+0x5E79F0,core.size())==0,"core_setter_still_unchanged_after_fixture");
  passed=true;
 }catch(const std::exception& e){std::cerr<<"INSTALL_TEST_FAILED: "<<e.what()<<'\n';}
 try{Report(argv[3],passed,mapped,relocations,mutations);}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
 std::cout<<"{\"status\":\""<<(passed?"PASS":"FAIL")<<"\",\"checks\":"<<checks.size()<<",\"mappedBase\":"<<mapped<<",\"relocations\":"<<relocations<<",\"changedBytesRejected\":"<<mutations<<",\"actualProductionInstaller\":true,\"gameLaunched\":false}"<<std::endl;
 return passed?0:1;
}

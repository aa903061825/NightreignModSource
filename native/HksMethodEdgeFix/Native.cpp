#include "Trace.h"
#include "StatusIo.h"
using namespace status_io;
static HMODULE self=nullptr;
static DWORD WINAPI Run(void*){
 try{
  const auto image=fs::path(SelfPath());const auto witness=Env(L"ELDENNR_CRASH_WITNESS_BIN");
  const auto root=witness.empty()?fs::path():fs::path(witness).parent_path()/L"flight-recorder";
  auto status=[&](const char* value){if(root.empty())return;try{fs::create_directories(root);Write(root/L"hks-lifetime.status.json","{\"state\":"+Q(value)+",\"pid\":"+std::to_string(GetCurrentProcessId())+",\"at\":"+Q(Now())+",\"gameplayAccepted\":false}");}catch(...){}};
  if(_wcsicmp(image.filename().c_str(),L"nightreign.exe")){status("REFUSED_NOT_GAME");return 0;}
  auto hash=Sha256(image);if(hash!="9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a"){status("REFUSED_HASH");return 0;}
  auto b=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
  auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(b);auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(b+dos->e_lfanew);
  if(!hks_lifetime::GuardRepairOnly(b,nt->OptionalHeader.SizeOfImage,hash.c_str())){status("REFUSED_CODE");return 0;}
  if(!hks_lifetime::InstallRepairOnly(b+0x167e250,b+0x167e070)){status("REFUSED_HOOK_INSTALL");return 0;}
  status("REPAIR_ONLY_METHOD_EDGE_ACTIVE");
  // The mapped ring survives process exit. No file operations or game calls occur in observations.
  // Keep the mapping and handles alive for the pinned DLL's entire process lifetime.
 }catch(...){hks_lifetime::Stop();}
 return 0;
}
BOOL WINAPI DllMain(HMODULE m,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){self=m;HMODULE pin=nullptr;GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&Run),&pin);DisableThreadLibraryCalls(m);auto t=CreateThread(nullptr,0,Run,nullptr,0,nullptr);if(t)CloseHandle(t);}return TRUE;}

#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
int wmain(int argc,wchar_t** argv){
 if(argc!=4)return 2;
 namespace fs=std::filesystem;
 auto root=fs::path(argv[2]);fs::create_directories(root);
 SetEnvironmentVariableW(L"ELDENNR_CRASH_WITNESS_BIN",(root/L"crash-witness.bin").c_str());
 if(!LoadLibraryW(argv[1]))return 3;
 auto status=root/L"flight-recorder"/L"hks-lifetime.status.json";
 for(unsigned i=0;i<100;++i){
  std::ifstream f(status);std::string s((std::istreambuf_iterator<char>(f)),{});std::wstring wide(s.begin(),s.end());
  if(wide.find(argv[3])!=std::wstring::npos){if(fs::exists(root/L"flight-recorder"/L"hks-lifetime.events.bin"))return 4;std::cout<<s<<"\n";return 0;}
  Sleep(50);
 }
 return 5;
}

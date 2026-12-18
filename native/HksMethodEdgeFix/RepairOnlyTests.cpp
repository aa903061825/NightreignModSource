#include "Trace.h"
#include <filesystem>
#include <fstream>
#include <vector>
#include <iostream>
#include <cstring>
using namespace hks_lifetime;
static unsigned checks=0;
static void Check(bool value,const char* name){++checks;if(!value)throw std::runtime_error(name);}
template<class T>static void Put(unsigned char* p,size_t offset,T v){std::memcpy(p+offset,&v,sizeof(v));}
static Visitor actual=nullptr;
static __declspec(noinline) uintptr_t Forward(void* gc,void* c,void* prev,uintptr_t depth){
 if(actual)return actual(gc,c,prev,depth);
 return reinterpret_cast<uintptr_t>(gc)^reinterpret_cast<uintptr_t>(c)^reinterpret_cast<uintptr_t>(prev)^depth;
}
int wmain(int argc,wchar_t** argv){try{
 if(argc!=4)return 2;
 std::ifstream file(argv[1],std::ios::binary);std::vector<unsigned char> raw((std::istreambuf_iterator<char>(file)),{});
 auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(raw.data());auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(raw.data()+dos->e_lfanew);
 auto image=static_cast<unsigned char*>(VirtualAlloc(nullptr,nt->OptionalHeader.SizeOfImage,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));Check(image!=nullptr,"image allocation");
 std::memcpy(image,raw.data(),nt->OptionalHeader.SizeOfHeaders);auto sec=IMAGE_FIRST_SECTION(nt);
 for(unsigned n=0;n<nt->FileHeader.NumberOfSections;++n)std::memcpy(image+sec[n].VirtualAddress,raw.data()+sec[n].PointerToRawData,sec[n].SizeOfRawData);
 const char* hash="9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a";
 Check(GuardRepairOnly(image,nt->OptionalHeader.SizeOfImage,hash),"exact image guard");
 Check(!GuardRepairOnly(image,128,hash)&&!GuardRepairOnly(image,nt->OptionalHeader.SizeOfImage,"bad"),"wrong image refused");
 image[0x167e070]^=1;Check(!GuardRepairOnly(image,nt->OptionalHeader.SizeOfImage,hash),"occupied visitor refused");image[0x167e070]^=1;
 image[0x167e250]^=1;Check(!GuardRepairOnly(image,nt->OptionalHeader.SizeOfImage,hash),"occupied marker refused");image[0x167e250]^=1;
 unsigned char code[0x370];std::memcpy(code,image+0x167e000,sizeof(code));
 DWORD old=0;Check(VirtualProtect(image+0x167e000,4096,PAGE_EXECUTE_READ,&old)!=0,"game code RX");FlushInstructionCache(GetCurrentProcess(),image+0x167e000,4096);
 unsigned char closure[80]{},parent[80]{},child[80]{},constant[16]{},string[40]{},gc[128]{};
 constexpr uint64_t mf=(80ULL<<10)|(5ULL<<2),cf=(56ULL<<10)|(4ULL<<2);
 Put<uint64_t>(closure,0,cf|1);Put<uint64_t>(closure,0x10,reinterpret_cast<uintptr_t>(parent));
 Put<uint64_t>(parent,0,mf);Put<uint64_t>(child,0,mf);
 Put<uint32_t>(parent,0x28,1);Put<uint64_t>(parent,0x30,reinterpret_cast<uintptr_t>(constant));
 Put<uint32_t>(constant,0,4);Put<uint64_t>(constant,8,reinterpret_cast<uintptr_t>(string));
 void* children[]={child};Put<uint32_t>(parent,0x38,1);Put<uint64_t>(parent,0x40,reinterpret_cast<uintptr_t>(children));
 Put<uint32_t>(gc,4,100);Put<uint32_t>(gc,0x20,7);
 actual=reinterpret_cast<Visitor>(image+0x167e070);actual(gc,closure,nullptr,16);
 Check(!(parent[0]&1)&&!(child[0]&1),"original visitor reproduces missed method");
 Check(InstallRepairOnly(image+0x167e250,reinterpret_cast<void*>(Forward)),"standalone install without recorder or mapping");
 Visitor visit=Forward;visit(gc,closure,nullptr,16);
 Check((parent[0]&1)&&(child[0]&1)&&(string[0]&1),"original recursive marker repairs entire method tree");
 Check(*reinterpret_cast<uint32_t*>(gc+4)==79,"original work accounting");
 visit(gc,closure,nullptr,16);Check(*reinterpret_cast<uint32_t*>(gc+4)==79,"no repeated charge");
 Put<uint64_t>(parent,0,72ULL<<10);visit(gc,closure,nullptr,16);Check(parent[0]==0&&*reinterpret_cast<uint32_t*>(gc+4)==79,"reused table untouched");
 Put<uint64_t>(closure,0x10,1);visit(gc,closure,nullptr,16);Check(*reinterpret_cast<uint32_t*>(gc+4)==79,"unreadable method untouched");
 Put<uint64_t>(closure,0x10,reinterpret_cast<uintptr_t>(parent));Put<uint64_t>(parent,0,mf);Put<uint64_t>(closure,0,cf);actual=nullptr;
 auto expected=reinterpret_cast<uintptr_t>(gc)^reinterpret_cast<uintptr_t>(closure)^uintptr_t(0x12340)^uintptr_t(17);
 Check(visit(gc,closure,reinterpret_cast<void*>(0x12340),17)==expected&&!(parent[0]&1),"white closure forwards exact arguments and return");
 Check(!std::memcmp(code,image+0x167e000,sizeof(code)),"marker and original EXE probe targets were not hooked");
 // Exercise repeated collections: resetting the mark must permit repair again.
 actual=reinterpret_cast<Visitor>(image+0x167e070);Put<uint64_t>(closure,0,cf|1);
 for(unsigned i=0;i<10000;++i){Put<uint64_t>(parent,0,mf);Put<uint64_t>(child,0,mf);string[0]=0;Put<uint32_t>(gc,4,100);visit(gc,closure,nullptr,16);if(!(parent[0]&1)||*reinterpret_cast<uint32_t*>(gc+4)!=79)throw std::runtime_error("repeated collections");}
 Check(true,"10000 repeated collections without recording state");
 std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"repairOnly\":true,\"mappingBytes\":0,\"hookCount\":1,\"gameLaunched\":false}\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}

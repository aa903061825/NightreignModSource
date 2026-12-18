#include "Trace.h"
#include "History.h"
#include <filesystem>
#include <fstream>
#include <vector>
#include <thread>
#include <iostream>
#include <cstring>
using namespace hks_lifetime;
static int checks=0;
static void Check(bool b,const char* label){++checks;if(!b)throw std::runtime_error(label);}
static std::vector<unsigned char> Read(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {(std::istreambuf_iterator<char>(f)),{}};}
static unsigned char* ctorCode=nullptr;
static void* expectedState=nullptr;
static __declspec(noinline) void* Make(void* state,void* method,void* env){
 if(state!=expectedState)return nullptr;
 static thread_local unsigned char obj[80];std::memset(obj,0xa5,80);*reinterpret_cast<uint64_t*>(obj)=0xe010;
 return reinterpret_cast<Creator>(ctorCode)(obj,method,env);
}
static __declspec(noinline) uintptr_t Free(void* owner,void* object){return reinterpret_cast<uintptr_t>(owner)^reinterpret_cast<uintptr_t>(object)^0x123456789abcdef0ULL;}
static Visitor actualVisitor=nullptr;
static __declspec(noinline) uintptr_t Visit(void* gc,void* object,void* previous,uintptr_t depth){
 if(actualVisitor)return actualVisitor(gc,object,previous,depth);
 return reinterpret_cast<uintptr_t>(gc)^reinterpret_cast<uintptr_t>(object)^reinterpret_cast<uintptr_t>(previous)^depth;
}
template<class T>static void Put(unsigned char* b,size_t n,T value){std::memcpy(b+n,&value,sizeof(value));}
int wmain(int argc,wchar_t** argv){try{
 if(argc!=4)throw std::runtime_error("image constructor-bytes output required");
 const auto raw=Read(argv[1]);auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(raw.data());auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(raw.data()+dos->e_lfanew);
 auto image=static_cast<unsigned char*>(VirtualAlloc(nullptr,nt->OptionalHeader.SizeOfImage,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));Check(image!=nullptr,"image allocation");
 std::memcpy(image,raw.data(),nt->OptionalHeader.SizeOfHeaders);auto sec=IMAGE_FIRST_SECTION(nt);
 for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)std::memcpy(image+sec[i].VirtualAddress,raw.data()+sec[i].PointerToRawData,sec[i].SizeOfRawData);
 const char* hash="9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a";
 Check(Guard(image,nt->OptionalHeader.SizeOfImage,hash),"real image guard");
 Check(!Guard(image,nt->OptionalHeader.SizeOfImage,"bad"),"unknown hash refused");Check(!Guard(image,128,hash),"short image refused");
 image[0x1660b70]^=1;Check(!Guard(image,nt->OptionalHeader.SizeOfImage,hash),"occupied constructor refused");image[0x1660b70]^=1;
 image[0x165bc90]^=1;Check(!Guard(image,nt->OptionalHeader.SizeOfImage,hash),"occupied destructor refused");image[0x165bc90]^=1;
 image[0x167e250]^=1;Check(!Guard(image,nt->OptionalHeader.SizeOfImage,hash),"occupied method marker refused");image[0x167e250]^=1;
 image[0x167e070]^=1;Check(!Guard(image,nt->OptionalHeader.SizeOfImage,hash),"occupied closure visitor refused");image[0x167e070]^=1;
 const auto body=Read(argv[2]);Check(body.size()==0x38,"exact original constructor field writes");
 Check(!std::memcmp(body.data(),image+0x70f8a7f,body.size()),"constructor bytes equal actual exe");
 ctorCode=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
 // Preserve callee-saved registers; pass an owned buffer to the real constructor field writes.
 const unsigned char begin[]={0x53,0x57,0x48,0x8b,0xc1,0x48,0x8b,0xfa,0x49,0x8b,0xd8};
 const unsigned char end[]={0x48,0x8b,0xc2,0x5f,0x5b,0xc3};
 std::memcpy(ctorCode,begin,sizeof(begin));std::memcpy(ctorCode+sizeof(begin),body.data(),body.size());std::memcpy(ctorCode+sizeof(begin)+body.size(),end,sizeof(end));
 DWORD previous=0;Check(VirtualProtect(ctorCode,4096,PAGE_EXECUTE_READ,&previous)!=0,"fixture RX");FlushInstructionCache(GetCurrentProcess(),ctorCode,4096);
 std::filesystem::create_directories(argv[3]);
 HANDLE file=CreateFileW((std::filesystem::path(argv[3])/L"events.bin").c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 Check(file!=INVALID_HANDLE_VALUE,"real mapped output file");
 HANDLE mapping=CreateFileMappingW(file,nullptr,PAGE_READWRITE,0,DWORD(MappingBytes),nullptr);Check(mapping!=nullptr,"real file mapping");
 auto memory=static_cast<Header*>(MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,0));Check(memory!=nullptr,"output mapping");
 *memory=Header{};strcpy_s(memory->magic,"NRHKSLIFE1");memory->pid=GetCurrentProcessId();strcpy_s(memory->imageHash,hash);
#ifdef HKS_RETAIN_OBJECT_HISTORY
 HANDLE historyFile=CreateFileW((std::filesystem::path(argv[3])/L"history.bin").c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 Check(historyFile!=INVALID_HANDLE_VALUE,"durable history mapped output");
 HANDLE historyMap=CreateFileMappingW(historyFile,nullptr,PAGE_READWRITE,0,DWORD(HistoryMappingBytes),nullptr);Check(historyMap!=nullptr,"durable history mapping");
 auto durable=static_cast<HistoryHeader*>(MapViewOfFile(historyMap,FILE_MAP_WRITE,0,0,0));Check(durable!=nullptr,"durable history view");
 *durable=HistoryHeader{};strcpy_s(durable->magic,"NRHKSHISTORY1");durable->pid=memory->pid;strcpy_s(durable->imageHash,hash);
 Check(SetHistory(durable),"history attached before hook activation");
#endif
 unsigned char method[80]{},debug[72]{},source[160]{},name[160]{};
 Put<uint64_t>(method,0,(80ULL<<10)|(5ULL<<2));Put<uint16_t>(method,0x12,2);method[0x15]=2;method[0x14]=0;
 Put<uint64_t>(method,0x20,0x1122334455667788ULL);Put<uint64_t>(method,0x30,0x2233445566778899ULL);Put<uint64_t>(method,0x48,reinterpret_cast<uintptr_t>(debug));
 Put<uint64_t>(source,8,19);std::memcpy(source+0x14,"fixture_c0000.hks",17); // Length may include zero; bounded capture remains explicit.
 Put<uint64_t>(name,8,7);std::memcpy(name+0x14,"fixture",7);
 Put<uint64_t>(debug,0x28,reinterpret_cast<uintptr_t>(source));Put<uint64_t>(debug,0x30,reinterpret_cast<uintptr_t>(name));
 unsigned char state[256]{},manager[512]{};for(unsigned n=0;n<512;++n)manager[n]=static_cast<unsigned char>(n);
 Put<uint64_t>(state,0x10,reinterpret_cast<uintptr_t>(manager));expectedState=state;
 Check(VirtualProtect(image+0x167e000,4096,PAGE_EXECUTE_READ,&previous)!=0,"real method marker RX");FlushInstructionCache(GetCurrentProcess(),image+0x167e000,4096);
#ifdef HKS_REPAIR_MARKED_CLOSURE
 constexpr bool repair=true;
#else
 constexpr bool repair=false;
#endif
 Check(Install(reinterpret_cast<void*>(Make),reinterpret_cast<void*>(Free),memory,image+0x167e250,reinterpret_cast<void*>(Visit),repair),"four real MinHook installs");
 Creator make=Make;Destructor release=Free;
 auto obj=static_cast<unsigned char*>(make(expectedState,method,reinterpret_cast<void*>(0x87650000)));
 Check(obj!=nullptr,"constructor return preserved");
 Check(*reinterpret_cast<uint64_t*>(obj+0x10)==reinterpret_cast<uintptr_t>(method),"real constructor method field");
 uint64_t cache=0;std::memcpy(&cache,obj+0x21,8);Check(cache==0x2233445566778899ULL,"real unaligned constants cache");
 std::memcpy(&cache,obj+0x29,8);Check(cache==0x1122334455667788ULL,"real unaligned instruction cache");
 Check(memory->total==2,"create begin and return events");auto events=reinterpret_cast<Event*>(memory+1);
 Check(events[0].kind==CreateBegin&&events[1].kind==Create&&events[0].method==events[1].method,"create event relation");
 Check(events[1].readFlags==31&&std::string(events[1].source)=="fixture_c0000.hks"&&std::string(events[1].name)=="fixture","captured source through real layout");
 Check(events[1].gcRead==1&&events[1].memoryManager==reinterpret_cast<uintptr_t>(manager)&&!std::memcmp(events[1].managerBytes,manager,512),"actual state to manager snapshot");
 auto result=release(manager,method);Check(result==(reinterpret_cast<uintptr_t>(manager)^reinterpret_cast<uintptr_t>(method)^0x123456789abcdef0ULL),"destructor return preserved");
 Check(memory->total==3&&events[2].chunkType==5&&events[2].method==reinterpret_cast<uintptr_t>(method),"method release captured before reuse");
 Check(events[2].gcRead==1&&!std::memcmp(events[2].managerBytes,manager,512),"destructor memory owner snapshot");
 Put<uint64_t>(method,0,72ULL<<10);release(manager,method);Check(memory->total==3,"table release filtered");
 unsigned char unreadableFixtureClosure[80]{};std::memcpy(unreadableFixtureClosure,obj,80);
 Observe(Create,expectedState,unreadableFixtureClosure,reinterpret_cast<void*>(1),nullptr);Check(memory->total==4&&events[3].readFlags==1,"unreadable method explicit");
 {std::ofstream first(std::filesystem::path(argv[3])/L"first-events.bin",std::ios::binary);first.write(reinterpret_cast<char*>(memory),MappingBytes);}
 unsigned char emptyMethod[80]{};Put<uint64_t>(emptyMethod,0,(80ULL<<10)|(5ULL<<2));
 Marker mark=reinterpret_cast<Marker>(image+0x167e250);auto marked=mark(emptyMethod);
 Check(marked==1&&*reinterpret_cast<uint64_t*>(emptyMethod)==((80ULL<<10)|(5ULL<<2)|1),"real EXE marker return and mark-bit write preserved");
 Check(events[4].kind==MarkBegin&&events[5].kind==MarkEnd&&events[4].objectBytes[0]==0x14&&events[5].objectBytes[0]==0x15,"method before/after mark captured");
 Visitor visit=Visit;auto expectedVisit=reinterpret_cast<uintptr_t>(manager+0x58)^reinterpret_cast<uintptr_t>(obj)^uintptr_t(0x12340)^uintptr_t(17);
 Check(visit(manager+0x58,obj,reinterpret_cast<void*>(0x12340),17)==expectedVisit,"visitor forwards four arguments and return");
 Check(events[6].kind==VisitBegin&&events[7].kind==VisitEnd&&events[6].gcRead==1&&!std::memcmp(events[6].managerBytes,manager,512),"closure visitor GC owner snapshot");
 {std::ofstream phases(std::filesystem::path(argv[3])/L"phase-events.bin",std::ios::binary);phases.write(reinterpret_cast<char*>(memory),MappingBytes);}
 Put<uint64_t>(method,0,(80ULL<<10)|(5ULL<<2));
 std::vector<std::thread> threads;for(unsigned n=0;n<4;++n)threads.emplace_back([&]{for(unsigned i=0;i<17000;++i)Observe(Destroy,manager,method,nullptr,nullptr);});for(auto& t:threads)t.join();
 Check(memory->total==68008,"multithread count");
 for(uint64_t seq=memory->total-Capacity+1;seq<=memory->total;++seq){auto&e=events[(seq-1)%Capacity];if(e.commit!=seq||e.sequence!=seq||e.kind!=Destroy)throw std::runtime_error("ring commit order");}Check(true,"ring wrap committed");
#ifdef HKS_RETAIN_OBJECT_HISTORY
 auto historyEntries=reinterpret_cast<HistoryEntry*>(durable+1);const HistoryEntry* closureHistory=nullptr;const HistoryEntry* methodHistory=nullptr;
 for(unsigned n=0;n<HistoryCapacity;++n){if(historyEntries[n].address==reinterpret_cast<uintptr_t>(obj))closureHistory=&historyEntries[n];if(historyEntries[n].address==reinterpret_cast<uintptr_t>(method))methodHistory=&historyEntries[n];}
 Check(closureHistory&&closureHistory->firstValid.sequence==2&&closureHistory->flags&ConstructorSeen,"actual constructor history survives 68000 later events");
 Check(methodHistory&&methodHistory->firstValid.sequence==1&&methodHistory->lastDestroy.sequence==68008&&methodHistory->destroyCount==68001,"actual four-thread destructor history committed without birth eviction");
 Check(durable->droppedLookups==0&&durable->anomalyCount>=1,"invalid method captured before original visitor forwarding");
#endif
 Stop();auto before=memory->total;make(expectedState,method,nullptr);release(expectedState,method);Check(memory->total==before,"stop remains pass-through");
 if(repair){
  unsigned char closure[80]{},parent[80]{},child[80]{},constant[16]{},string[40]{},gc[128]{};
  const uint64_t methodFlags=(80ULL<<10)|(5ULL<<2);
  Put<uint64_t>(closure,0,(56ULL<<10)|(4ULL<<2)|1);Put<uint64_t>(closure,0x10,reinterpret_cast<uintptr_t>(parent));
  Put<uint64_t>(parent,0,methodFlags);Put<uint64_t>(child,0,methodFlags);
  Put<uint32_t>(parent,0x28,1);Put<uint64_t>(parent,0x30,reinterpret_cast<uintptr_t>(constant));
  Put<uint32_t>(constant,0,4);Put<uint64_t>(constant,8,reinterpret_cast<uintptr_t>(string));
  void* children[]={child};Put<uint32_t>(parent,0x38,1);Put<uint64_t>(parent,0x40,reinterpret_cast<uintptr_t>(children));
  Put<uint32_t>(gc,4,100);Put<uint32_t>(gc,0x20,7);
  // Execute the original EXE visitor on the captured black-closure/white-method
  // relationship: the method remains white and would fail the sweep mark test.
  actualVisitor=reinterpret_cast<Visitor>(image+0x167e070);
  actualVisitor(gc,closure,nullptr,16);
  Check(!(parent[0]&1)&&!(child[0]&1)&&!(string[0]&1),"real EXE reproduces skipped method edge");
  visit(gc,closure,nullptr,16);
  Check((parent[0]&1)&&(child[0]&1)&&(string[0]&1),"repair uses real recursive marker for method children and constants");
  Check(*reinterpret_cast<uint32_t*>(gc+4)==79,"original cost accounting for three marked objects");
  Check(memory->reserved==1,"repair counted once");
  visit(gc,closure,nullptr,16);
  Check(memory->reserved==1&&*reinterpret_cast<uint32_t*>(gc+4)==79,"repeated visit does not remark or charge twice");
  Put<uint64_t>(parent,0,72ULL<<10);
  visit(gc,closure,nullptr,16);
  Check(parent[0]==0&&memory->reserved==1,"reused non-method object is not patched");
  Put<uint64_t>(closure,0x10,1);
  visit(gc,closure,nullptr,16);
  Check(memory->reserved==1,"unreadable method is not dereferenced by repair");
  Put<uint64_t>(closure,0x10,reinterpret_cast<uintptr_t>(parent));Put<uint64_t>(parent,0,methodFlags);
  Put<uint64_t>(closure,0,(56ULL<<10)|(4ULL<<2));actualVisitor=nullptr;
  auto expected=reinterpret_cast<uintptr_t>(gc)^reinterpret_cast<uintptr_t>(closure)^uintptr_t(0x12340)^uintptr_t(17);
  Check(visit(gc,closure,reinterpret_cast<void*>(0x12340),17)==expected&&!(parent[0]&1)&&memory->reserved==1,"white closure stays with original visitor and arguments");
  Check(memory->total==before,"stopped recorder does not change repair behavior");
 }
 Check(FlushViewOfFile(memory,0)!=0,"mapped evidence flush");Check(FlushFileBuffers(file)!=0,"mapped file flush");
#ifdef HKS_RETAIN_OBJECT_HISTORY
 Check(durable->state==2&&durable->updates==before,"stopped durable recorder remains inactive");
 Check(FlushViewOfFile(durable,0)!=0&&FlushFileBuffers(historyFile)!=0,"durable mapped evidence flush");
#endif
 std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"events\":"<<memory->total<<",\"realExeConstructorFieldsExecuted\":true,\"gameLaunched\":false}\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}

// Exercise the production adapter against owned memory and native endpoints.
// No game process, network, DLL initialization or real inventory is used.
#include "WeaponDropRepair.cpp"
#include <cstdlib>
#include <string>
namespace fixture {
std::array<uint8_t,0x600> manager{};
std::array<uint8_t,0x17500> world{};
std::array<uint8_t,0x100> player{},selected{},other{},ground{};
std::array<uint8_t,0x200> queue{};
bool selectedLive{},otherLive{};U32 rewardItem=6670002;U16 rewardQty=1;bool exportWrongId{};unsigned checks{},spawnCalls{},materialCalls{},resolveCalls{},releaseCalls{},wrapperCalls{},applyCalls{},removeCalls{},forwardCalls{};int mode{};
template<class T>void Put(Ptr at,T value){std::memcpy(reinterpret_cast<void*>(at),&value,sizeof(value));}
template<size_t N>Ptr P(std::array<uint8_t,N>& data){return reinterpret_cast<Ptr>(data.data());}
void Check(bool ok,const char* name){++checks;if(!ok){std::fprintf(stderr,"DROP_RUNTIME_FAIL %s\n",name);std::exit(1);}}
Ptr __fastcall Find(Ptr m,U32 id){if(m!=P(manager))return 0;if(id==0x211)return P(ground);if((id==0x102||id==0x112)&&selectedLive)return P(selected);if(id==0x122&&otherLive)return P(other);return 0;}
void __fastcall Spawn(Ptr m,Ptr data,uint8_t variant,int16_t flags){
 ++spawnCalls;Check(m==P(manager)&&data!=P(selected)+0x20&&variant==0&&flags==0,"native producer receives rebuilt inventory payload exactly once, with the backpack-discard arguments (0,0)");
 if((rewardItem>>28)==0)Check(SameWeapon(data+8,P(selected)+0x28)&&Read<U16>(data+0x50)==1&&Read<U16>(data+0x52)==7&&Read<U32>(data+0x54)==0,"weapon and all weapon fields retained; item instance auxiliary exported");
 else Check(Read<U32>(data+8)==rewardItem&&Read<U32>(data+0xc)==0xffffffff&&Read<U16>(data+0x50)==rewardQty,"talisman/goods: full id with category and stack count exported");
 Check(Read<U32>(data+8+0x30)==0xffffffff&&Read<U32>(data+8+0x34)==0xffffffff&&Read<U32>(data+8+0x38)==0xffffffff,"native roundtrip exports canonical secondary slots");
 if(mode==0)return;
 Put(m+0x1c,U32(1));
 if(mode==1){std::memcpy(ground.data()+0x20,reinterpret_cast<void*>(data),0x58);Put(P(ground)+0x78,U32(0x211));Put(m+0x38,P(ground));}
 // 5710c0 places a queued drop at the local player (map +0x74, position +0x78, start +0x84).
 if(mode==2||mode==3){std::memcpy(queue.data(),reinterpret_cast<void*>(data),0x58);Put(P(queue)+0x74,U32(0x99999999));for(unsigned i=0;i<6;++i)Put(P(queue)+0x78+4*i,float(i+1));Put(P(queue)+0x58,U32(0x11));if(mode==3)Put(P(queue)+8,U32(1));Put(m+0x90,P(queue));Put(m+0x98,P(queue)+0xc8);}
}
Ptr __fastcall ResolveItem(Ptr m,U32* out,Ptr source){++resolveCalls;Check(m==P(manager)&&source==P(selected)+0x28,"acquisition conversion before inventory insertion");*out=0x10001234;return reinterpret_cast<Ptr>(out);}
void __fastcall Materialize(Ptr out,U32* handle,U16 qty){++materialCalls;Check(*handle==0x10001234&&qty==rewardQty&&releaseCalls+1==materialCalls,"inventory exporter reads a live temporary item with the reward count");std::memcpy(reinterpret_cast<void*>(out),selected.data()+0x28,0x48);
 if((rewardItem>>28)!=0){std::memset(reinterpret_cast<void*>(out),0xff,0x40);Put(out+0x20,uint64_t(0));Put(out+0x40,uint64_t(0));Put(out,exportWrongId?(rewardItem&0x0fffffffu):rewardItem);}for(unsigned i=0x30;i<0x3c;++i)Put(out+i,uint8_t(0xff));Put(out+0x1e,uint8_t(Read<uint8_t>(out+0x1e)&3));Put(out+0x44,U32(0));Put(out+0x48,qty);Put(out+0x4a,U16(7));Put(out+0x4c,U32(0));}
void __fastcall ReleaseItem(U32* handle){++releaseCalls;Check(*handle==0x10001234&&releaseCalls==materialCalls,"temporary native item released exactly once after export");}
void __fastcall SingleDrop(Ptr m,Ptr entry,uint8_t variant,uint8_t flags){++wrapperCalls;std::array<uint8_t,0x58> list{};list[0]=1;std::memcpy(list.data()+8,reinterpret_cast<void*>(entry),0x50);Spawn(m,P(list),variant,flags);}
void __fastcall Apply(Ptr m,Ptr node){++applyCalls;Check(m==P(manager)&&node==P(selected),"native selected choice cleanup endpoint");otherLive=false;}
void __fastcall Remove(Ptr m,U32 id){++removeCalls;Check(m==P(manager),"native removal uses original manager");if(id==0x102)selectedLive=false;if(id==0x122)otherLive=false;}
void __fastcall Forward(void*,U32){++forwardCalls;}
unsigned observerCalls{};
void __fastcall ParseObserved(Ptr,Ptr){++observerCalls;}
uint64_t __fastcall PayloadObserved(Ptr){++observerCalls;return 0x123401;}
uint64_t __fastcall IncomingObserved(Ptr,Ptr){++observerCalls;return 0x567800;}
Ptr __fastcall GroundObserved(Ptr,Ptr){++observerCalls;return P(ground);}
void __fastcall DispatchObserved(Ptr,Ptr){++observerCalls;}
uint64_t __fastcall RemoveObserved(Ptr m,U32 id,uint8_t notify){++observerCalls;Check(m==P(manager)&&notify==1,"removal observer forwards manager and notify unchanged");return id==0x211?0xabcd01:0xabcd00;}
// Counts production log lines (the logger writes next to this test executable).
bool SiblingPath(const wchar_t* name,wchar_t (&path)[32768]){if(!GetModuleFileNameW(nullptr,path,32768))return false;auto* slash=wcsrchr(path,L'\\');return slash&&!wcscpy_s(slash+1,32768-static_cast<size_t>(slash+1-path),name);}
std::string ReadAll(const wchar_t* path){FILE* f{};std::string all;if(_wfopen_s(&f,path,L"rb")||!f)return all;char buffer[4096];size_t n;while((n=std::fread(buffer,1,sizeof(buffer),f))>0)all.append(buffer,n);std::fclose(f);return all;}
unsigned LogCount(const char* needle){wchar_t path[32768];if(!GetModuleFileNameW(self,path,32768))return 0;auto* slash=wcsrchr(path,L'\\');if(!slash)return 0;wcscpy_s(slash+1,32768-static_cast<size_t>(slash+1-path),L"WeaponDropRepair.log");FILE* f{};if(_wfopen_s(&f,path,L"rb")||!f)return 0;std::string all;char buffer[4096];size_t n;while((n=std::fread(buffer,1,sizeof(buffer),f))>0)all.append(buffer,n);std::fclose(f);unsigned count=0;for(size_t at=all.find(needle);at!=std::string::npos;at=all.find(needle,at+1))++count;return count;}
// Host public placement (57f930 hook) fixture: the record native 57cf30 leaves.
std::array<uint8_t,0x20> net{};unsigned publicOriginalCalls{},recordRemoveCalls{},removeBroadcastCalls{};uint64_t recordRemoveResult=1;
void __fastcall PublicOriginal(Ptr m,U32* id){++publicOriginalCalls;Check(m==P(manager)&&id&&*id==0x112&&spawnCalls==0&&recordRemoveCalls==0,"native 0x0C broadcast runs first, unchanged");}
uint64_t __fastcall RecordRemove(Ptr m,U32 id,uint8_t notify){++recordRemoveCalls;Check(m==P(manager)&&id==0x112&&notify==1&&spawnCalls==1,"converted record removed like a completed pickup, after the drop");if(recordRemoveResult&255)selectedLive=false;return recordRemoveResult;}
void __fastcall RemoveBroadcast(Ptr m,U32 id){++removeBroadcastCalls;Check(m==P(manager)&&id==0x112&&recordRemoveCalls==1&&!selectedLive,"0x03 removal broadcast only after a successful removal");}
bool PublicPacketAtOrb(){return Read<U32>(P(queue)+0x74)==0x2a1e3c00&&Read<float>(P(queue)+0x78)==10.5f&&Read<float>(P(queue)+0x7c)==-3.25f&&Read<float>(P(queue)+0x80)==200.f&&Read<float>(P(queue)+0x84)==10.5f&&Read<float>(P(queue)+0x88)==-3.25f&&Read<float>(P(queue)+0x8c)==200.f;}
void PublicPlaceCall(){U32 id=0x112;PublicBroadcastHook(P(manager),&id);}
void Code(Ptr rva,void* destination){const uint8_t op[]={0xff,0x25,0,0,0,0};std::memcpy(reinterpret_cast<void*>(game+rva),op,6);std::memcpy(reinterpret_cast<void*>(game+rva+6),&destination,8);}
void Reset(int route){
 manager={};world={};player={};selected={};other={};ground={};queue={};state={};selectedLive=otherLive=true;spawnCalls=materialCalls=resolveCalls=releaseCalls=wrapperCalls=applyCalls=removeCalls=forwardCalls=0;mode=route;
 Put(game+0x3c10b68,P(manager));Put(game+0x3c0f0a8,P(world));Put(P(world)+0x174e8,P(player));Put(P(player)+8,Ptr(0xabcdef));
 Put(P(selected)+0x78,U32(0x102));Put(P(other)+0x78,U32(0x122));Put(P(selected)+0x10,P(other));Put(P(other)+0x18,P(selected));
 for(auto* n:{&selected,&other}){Put(P(*n)+0x80,Ptr(0xabcdef));Put(P(*n)+0xca,U16(0x5843));Put(P(*n)+0xd8,U32(67000001));Put(P(*n)+0x20,uint8_t(1));Put(P(*n)+0x28,rewardItem);Put(P(*n)+0x70,rewardQty);}
 // Non-default reward auxiliary metadata, plus distinct weapon/affix bytes.
 for(unsigned i=8;i<0x48;++i)selected[0x28+i]=static_cast<uint8_t>(i*7);
 Put(P(selected)+0x72,U16(7));Put(P(selected)+0x74,U32(0x12345678));
 Put(P(manager)+0x58,P(selected));forwardRequest=&Forward;
}
void PublicReset(int route,int netMode){
 Reset(route);publicOriginalCalls=recordRemoveCalls=removeBroadcastCalls=0;recordRemoveResult=1;publicBusy=false;originalPublicBroadcast=&PublicOriginal;
 net={};Put(game+0x3c21ec8,P(net));Put(P(net)+0xc,netMode);
 // Networked enemy reward, owner bits cleared, other choices released, orb spot kept.
 Put(P(selected)+0x78,U32(0x112));Put(P(selected)+0xca,U16(0x0840));Put(P(selected)+0x10,Ptr(0));Put(P(selected)+0x18,Ptr(0));otherLive=false;
 Put(P(selected)+0x94,U32(0x2a1e3c00));Put(P(selected)+0x98,10.5f);Put(P(selected)+0x9c,-3.25f);Put(P(selected)+0xa0,200.f);Put(P(selected)+0xa4,77.f);
}
}
int main(){using namespace fixture;
 game=reinterpret_cast<Ptr>(VirtualAlloc(nullptr,0x3c22000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));Check(game!=0,"owned native fixture image");
 Code(0x582680,reinterpret_cast<void*>(&Find));Code(0x57b490,reinterpret_cast<void*>(&ResolveItem));Code(0x578950,reinterpret_cast<void*>(&Materialize));Code(0x6c1c80,reinterpret_cast<void*>(&ReleaseItem));Code(0x574a60,reinterpret_cast<void*>(&SingleDrop));Code(0x57cf30,reinterpret_cast<void*>(&Apply));Code(0x580f70,reinterpret_cast<void*>(&Remove));Code(0x57d400,reinterpret_cast<void*>(&RecordRemove));Code(0x57fb50,reinterpret_cast<void*>(&RemoveBroadcast));FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(game),0x6d0000);
 for(int route:{1,2}){Reset(route);const auto before=selected;RequestHook(manager.data(),0x102);Check(spawnCalls==1&&materialCalls==1&&resolveCalls==1&&releaseCalls==1&&wrapperCalls==1&&applyCalls==1&&removeCalls==1&&!selectedLive&&!otherLive,"actual adapter confirms inventory route and releases item then removes sphere");Check(selected==before,"reward bytes untouched, no capacity or inventory call");Check(forwardCalls==0,"private conversion is not also forwarded");RequestHook(manager.data(),0x102);Check(spawnCalls==1,"old click never produces another weapon");}
 // Talisman and goods choices: native 575810 ignores owner-zero choices, so these go the same route.
 for(auto item:{std::pair<U32,U16>{U32(0x20000fa1),U16(1)},std::pair<U32,U16>{U32(0x40002774),U16(1)},std::pair<U32,U16>{U32(0x401e9039),U16(2)}})for(int route:{1,2}){rewardItem=item.first;rewardQty=item.second;Reset(route);const auto before=selected;RequestHook(manager.data(),0x102);
  Check(spawnCalls==1&&materialCalls==1&&releaseCalls==1&&applyCalls==1&&removeCalls==1&&!selectedLive&&!otherLive&&forwardCalls==0,"talisman/goods placed once through the inventory export route");Check(selected==before,"talisman/goods reward bytes untouched");RequestHook(manager.data(),0x102);Check(spawnCalls==1,"talisman/goods second click cannot duplicate");}
 rewardItem=0x20000fa1;rewardQty=1;exportWrongId=true;Reset(2);RequestHook(manager.data(),0x102);Check(spawnCalls==0&&applyCalls==0&&removeCalls==0&&selectedLive&&otherLive&&forwardCalls==0,"export without the category nibble is rejected; sphere kept");exportWrongId=false;
 rewardItem=0x20000fa1;rewardQty=2;Reset(1);RequestHook(manager.data(),0x102);Check(forwardCalls==1&&spawnCalls==0,"talisman stack forwards unchanged");
 rewardItem=0x10000001;rewardQty=1;Reset(1);RequestHook(manager.data(),0x102);Check(forwardCalls==1&&spawnCalls==0,"other categories forward unchanged");
 rewardItem=6670002;rewardQty=1;
 Reset(0);RequestHook(manager.data(),0x102);Check(spawnCalls==1&&applyCalls==0&&removeCalls==0&&selectedLive&&otherLive,"native early return retains both choices");mode=1;RequestHook(manager.data(),0x102);Check(!selectedLive&&spawnCalls==2,"real subsequent retry after rejected producer succeeds");
 Reset(3);RequestHook(manager.data(),0x102);RequestHook(manager.data(),0x122);Check(spawnCalls==1&&applyCalls==0&&selectedLive&&otherLive,"unmatched native queue cannot consume or duplicate");
 Reset(1);Put(P(selected)+0xca,U16(0x58c3));RequestHook(manager.data(),0x102);Check(forwardCalls==1&&spawnCalls==0,"ordinary native-owned rewards forward unchanged");
 // Host public placement: weapon, talisman, goods stack.
 for(auto item:{std::pair<U32,U16>{U32(6670002),U16(1)},std::pair<U32,U16>{U32(0x20000fa1),U16(1)},std::pair<U32,U16>{U32(0x401e9039),U16(2)}}){rewardItem=item.first;rewardQty=item.second;
  PublicReset(2,3);const unsigned placed0=LogCount("|PUBLIC_PLACE_RESULT|id=00000112|placed=1|");PublicPlaceCall();
  Check(publicOriginalCalls==1&&spawnCalls==1&&wrapperCalls==1&&releaseCalls==1&&recordRemoveCalls==1&&removeBroadcastCalls==1&&!selectedLive,"host: one public drop, converted record removed and broadcast");
  Check(PublicPacketAtOrb(),"queued drop moved to the orb's map and position before it is sent");
  Check(applyCalls==0&&removeCalls==0&&forwardCalls==0,"no extra choice cleanup or request");
  Check(LogCount("|PUBLIC_PLACE_RESULT|id=00000112|placed=1|")==placed0+1,"result logged once");
 }
 rewardItem=6670002;rewardQty=1;
 for(int netMode:{0,6}){PublicReset(2,netMode);PublicPlaceCall();Check(publicOriginalCalls==1&&spawnCalls==0&&recordRemoveCalls==0&&selectedLive,"not the host: native path only");}
 PublicReset(2,3);Put(P(selected)+0xca,U16(0x08c0));PublicPlaceCall();Check(publicOriginalCalls==1&&spawnCalls==0&&recordRemoveCalls==0&&selectedLive,"owner bits still set: kept");
 for(U32 handle:{U32(0x102),U32(0x111),U32(0x114)}){PublicReset(2,3);Put(P(selected)+0x78,handle);PublicPlaceCall();Check(spawnCalls==0&&recordRemoveCalls==0&&selectedLive,"local-only, ground or other record types: kept");}
 PublicReset(2,3);Put(P(selected)+0x10,P(other));otherLive=true;PublicPlaceCall();Check(spawnCalls==0&&recordRemoveCalls==0&&selectedLive&&otherLive,"still grouped: kept");
 PublicReset(2,3);Put(P(selected)+0x20,uint8_t(2));PublicPlaceCall();Check(spawnCalls==0&&recordRemoveCalls==0,"several entries: kept");
 rewardItem=0x10000001;PublicReset(2,3);PublicPlaceCall();Check(spawnCalls==0&&recordRemoveCalls==0,"other categories: kept");
 rewardItem=0x20000fa1;rewardQty=2;PublicReset(2,3);PublicPlaceCall();Check(spawnCalls==0&&recordRemoveCalls==0,"talisman stack: kept");
 rewardItem=6670002;rewardQty=1;
 PublicReset(0,3);PublicPlaceCall();Check(spawnCalls==1&&recordRemoveCalls==0&&removeBroadcastCalls==0&&selectedLive,"nothing queued: in-place record kept");
 PublicReset(3,3);PublicPlaceCall();Check(spawnCalls==1&&recordRemoveCalls==0&&selectedLive,"unmatched queue: kept, never a second item");
 PublicReset(1,3);PublicPlaceCall();Check(spawnCalls==1&&recordRemoveCalls==1&&removeBroadcastCalls==1&&!selectedLive,"sent at once: record still removed, no duplicate");
 PublicReset(2,3);recordRemoveResult=0;PublicPlaceCall();Check(recordRemoveCalls==1&&removeBroadcastCalls==0&&selectedLive,"failed removal: no 0x03");
 PublicReset(2,3);publicBusy=true;PublicPlaceCall();Check(publicOriginalCalls==1&&spawnCalls==0&&recordRemoveCalls==0,"reentrant call: native path only");
 PublicReset(2,0);publicBusy=false;
 Reset(2);std::array<uint8_t,0x50> observedEntry{};Check(InventoryEntry(P(manager),P(selected),P(observedEntry)),"production inventory roundtrip");SingleDrop(P(manager),P(observedEntry),0,0);std::array<uint8_t,16> reader{};
 originalParse=&ParseObserved;originalValidatePacket=&PayloadObserved;originalValidateIncoming=&IncomingObserved;originalCreateGround=&GroundObserved;originalDispatch=originalBroadcast=&DispatchObserved;originalRemove=&RemoveObserved;
 ParseHook(P(queue),P(reader));Check(ValidatePacketHook(P(queue))==0x123401&&ValidateIncomingHook(P(manager),P(queue))==0x567800,"receiver observers preserve complete original validation returns");
 Check(CreateGroundHook(P(manager),P(queue))==P(ground),"creation observer preserves native node");DispatchHook(P(manager),P(queue));BroadcastHook(P(manager),P(queue));Check(observerCalls==6,"all observers forward exactly once");
 // Ground record cap: a full list (30) logs the tracked oldest record before native eviction; 29 does not.
 Put(P(ground)+0x20,uint8_t(1));Put(P(ground)+0x28,U32(6670002));Put(P(ground)+0x78,U32(0x211));Put(P(ground)+0x7c,U32(0x20000123));Put(P(ground)+0xca,U16(0x0848));Put(P(manager)+0x40,P(ground));
 const unsigned evict0=LogCount("|GROUND_EVICT|");Put(P(manager)+0x30,int(29));CreateGroundHook(P(manager),P(queue));Check(LogCount("|GROUND_EVICT|")==evict0,"29 records: no eviction line");
 Put(P(manager)+0x30,int(30));Check(CreateGroundHook(P(manager),P(queue))==P(ground)&&LogCount("|GROUND_EVICT|")==evict0+1&&LogCount("evict_net=20000123|evict_item=6670002")>=1,"30 records: tracked oldest record logged once, node still returned");
 Put(P(ground)+0x28,U32(0x10000001));CreateGroundHook(P(manager),P(queue));Check(LogCount("|GROUND_EVICT|")==evict0+1,"untracked oldest category is not logged");Put(P(ground)+0x28,U32(6670002));
 // Removal observer: whole return value passed through; only tracked type-1 records are logged.
 const unsigned remove0=LogCount("|GROUND_REMOVE|");Check(RemoveHook(P(manager),0x211,1)==0xabcd01&&LogCount("|GROUND_REMOVE|")==remove0+1,"tracked ground record removal logged and return preserved");
 Check(RemoveHook(P(manager),0x102,1)==0xabcd00&&LogCount("|GROUND_REMOVE|")==remove0+1,"type-2 sphere removal forwarded without a ground line");
 Check(RemoveHook(P(manager),0x311,1)==0xabcd00&&LogCount("|GROUND_REMOVE|")==remove0+1,"unknown type-1 id forwarded without a line");Check(observerCalls==12,"every observer call forwarded exactly once");
 // Background writer (DropLog.hpp): append-only, FIFO, nothing duplicated, not mixed into the synchronous file.
 {
  wchar_t asyncPath[32768];Check(SiblingPath(L"DropLogAsyncTest.log",asyncPath),"async test path");DeleteFileW(asyncPath);
  {FILE* f{};Check(!_wfopen_s(&f,asyncPath,L"wb")&&f,"seed earlier launch");std::fputs("OLD_LINE\n",f);std::fclose(f);}
  const unsigned syncBefore=LogCount("ASYNC_TEST");
  Check(drop_log::StartPath(asyncPath)&&drop_log::state.load()==drop_log::Running,"writer starts on an existing file");
  Check(!drop_log::StartPath(asyncPath),"second start is refused");
  for(int i=0;i<100;++i)Log("ASYNC_TEST|i=%d",i);
  drop_log::StopForTests();
  const std::string text=ReadAll(asyncPath);size_t at=0;bool ordered=true;
  for(int i=0;i<100&&ordered;++i){char needle[48];sprintf_s(needle,"|ASYNC_TEST|i=%d\n",i);const size_t next=text.find(needle,at);ordered=next!=std::string::npos&&text.find(needle,next+1)==std::string::npos;at=next;}
  Check(text.rfind("OLD_LINE\n",0)==0,"earlier launches kept: file is appended, not replaced");
  Check(ordered,"100 async lines written exactly once each, in order");
  Check(LogCount("ASYNC_TEST")==syncBefore,"async lines never go through the synchronous path");
  const unsigned afterStop0=LogCount("ASYNC_AFTER_STOP");Log("ASYNC_AFTER_STOP|x=1");Check(LogCount("ASYNC_AFTER_STOP")==afterStop0+1,"after the writer stops, logging falls back to the synchronous file");
  DeleteFileW(asyncPath);
 }
 // A full queue rejects at once (game thread never waits); slots are reused after a pop.
 {
  auto* q=new drop_log::Queue<drop_log::QueueCapacity>();unsigned accepted=0;
  for(unsigned i=0;i<drop_log::QueueCapacity+1;++i)accepted+=q->Push("x\n",2)?1u:0u;
  char line[drop_log::LineBytes];size_t length{};
  Check(accepted==drop_log::QueueCapacity,"full queue rejects the extra line instead of waiting");
  Check(q->Pop(line,length)&&length==2&&line[0]=='x',"FIFO pop");Check(q->Push("y\n",2),"popped slot reusable");delete q;
 }
 // Per-launch cap: never more than the limit, ends with the stop marker, appends after older content.
 {
  wchar_t capPath[32768];Check(SiblingPath(L"DropLogCapTest.log",capPath),"cap test path");DeleteFileW(capPath);
  {FILE* f{};Check(!_wfopen_s(&f,capPath,L"wb")&&f,"seed cap file");std::fputs("OLD\n",f);std::fclose(f);}
  auto* s=new drop_log::Sink();Check(s->Open(capPath,300),"sink opens with a small limit");
  unsigned appended=0;for(int i=0;i<50;++i)appended+=s->Append("0123456789012345678901234567890123456789\n",41)?1u:0u;
  const bool capped=s->capped;s->Close();delete s;const std::string text=ReadAll(capPath);
  const std::string marker(drop_log::LimitMessage);
  Check(capped&&appended<50&&text.rfind("OLD\n",0)==0&&text.size()-4<=300&&text.size()>=marker.size()&&text.compare(text.size()-marker.size(),marker.size(),marker)==0,"launch cap honoured with the stop marker last");
  DeleteFileW(capPath);
 }
 VirtualFree(reinterpret_cast<void*>(game),0,MEM_RELEASE);std::printf("DROP_RUNTIME_PASS checks=%u production_request_and_memory_adapter=1 async_log=1 NOT_GAMEPLAY\n",checks);
}

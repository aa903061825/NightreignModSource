#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <algorithm>
#include <intrin.h>
#include "MinHook.h"
#include "DropTransaction.hpp"
#include "GameAbi.hpp"
#include "DropLog.hpp"
#include "RevenantCompatibility.h"
using namespace weapon_drop;
namespace {
HMODULE self{};Ptr game{};State state{};SRWLOCK lock=SRWLOCK_INIT;
using Request=void(__fastcall*)(void*,U32);Request forwardRequest{};
template<class T>T Read(Ptr p){__try{return p?*reinterpret_cast<const T*>(p):T{};}__except(EXCEPTION_EXECUTE_HANDLER){return T{};}}
// Once the module is active, lines go to the background writer (DropLog.hpp);
// before that (and in selftests) they are written synchronously as before.
void Log(const char* format,...){char line[1024];va_list args;va_start(args,format);vsnprintf_s(line,sizeof(line),_TRUNCATE,format,args);va_end(args);if(drop_log::Enqueue(line))return;wchar_t path[32768];if(!GetModuleFileNameW(self,path,32768))return;auto* slash=wcsrchr(path,L'\\');if(!slash)return;wcscpy_s(slash+1,32768-static_cast<size_t>(slash+1-path),L"WeaponDropRepair.log");FILE* file{};if(!_wfopen_s(&file,path,L"ab")&&file){std::fprintf(file,"%llu|%s\n",GetTickCount64(),line);std::fclose(file);}}
int NetMode(){return Read<int>(Read<Ptr>(game+0x3c21ec8)+0xc);}
int Slot(){return Read<int>(Read<Ptr>(Read<Ptr>(game+0x3c078d0)+8)+8);}
uint64_t ItemSignature(Ptr list){uint64_t h=14695981039346656037ull;for(unsigned i=0;i<0x48;++i){h^=Read<uint8_t>(list+8+i);h*=1099511628211ull;}return h;}
bool GroundPacket(Ptr p){return p&&Read<uint8_t>(p)==1&&(Read<U32>(p+0x58)&31)==17&&PlaceableCategory(Read<U32>(p+8)>>28);}
void PacketLog(const char* phase,Ptr p,Ptr caller=0){
 if(!GroundPacket(p))return;
 // map/pos: packet +0x74 map id and +0x78 position written by native 5710c0.
 Log("%s|slot=%d|mode=%d|handle=%08x|net=%08x|item=%u|sig=%016llx|qty=%u|aux=%04x|flags=%04x|source=%016llx|map=%08x|pos=%.2f,%.2f,%.2f|caller=%llx",phase,Slot(),NetMode(),Read<U32>(p+0x58),Read<U32>(p+0x5c),Read<U32>(p+8),static_cast<unsigned long long>(ItemSignature(p)),Read<U16>(p+0x50),Read<U16>(p+0x52),Read<U16>(p+0xaa),static_cast<unsigned long long>(Read<uint64_t>(p+0x60)),Read<U32>(p+0x74),double(Read<float>(p+0x78)),double(Read<float>(p+0x7c)),double(Read<float>(p+0x80)),static_cast<unsigned long long>(caller));
}
// A ground node holds its packet at +0x20 (item +0x28, handle +0x78, net +0x7c, flags +0xca).
bool TrackedNode(Ptr node){return node&&GroundPacket(node+0x20);}
// Observers preserve every original call and return value. Parse is before the
// receiver's validation; create is after it, on both host and client.
using Parse=void(__fastcall*)(Ptr,Ptr);Parse originalParse{};
using ValidatePacket=uint64_t(__fastcall*)(Ptr);ValidatePacket originalValidatePacket{};
using ValidateIncoming=uint64_t(__fastcall*)(Ptr,Ptr);ValidateIncoming originalValidateIncoming{};
using CreateGround=Ptr(__fastcall*)(Ptr,Ptr);CreateGround originalCreateGround{};
using Dispatch=void(__fastcall*)(Ptr,Ptr);Dispatch originalDispatch{},originalBroadcast{};
// One line per drop since  (GROUND_CREATE_RESULT carries the packet); the receive steps are logged only when they fail.
void __fastcall ParseHook(Ptr packet,Ptr reader){originalParse(packet,reader);if(GroundPacket(packet)&&(Read<int>(reader+8)||Read<uint8_t>(reader+0xc)))Log("NET_DECODE_STATE|net=%08x|remaining=%d|error=%u",Read<U32>(packet+0x5c),Read<int>(reader+8),Read<uint8_t>(reader+0xc));}
uint64_t __fastcall ValidatePacketHook(Ptr packet){const auto result=originalValidatePacket(packet);if(!(result&255)&&GroundPacket(packet))Log("NET_PAYLOAD_VALIDATION|net=%08x|ok=%u",Read<U32>(packet+0x5c),unsigned(result&255));return result;}
uint64_t __fastcall ValidateIncomingHook(Ptr manager,Ptr packet){const auto result=originalValidateIncoming(manager,packet);if(!(result&255)&&GroundPacket(packet))Log("NET_RECEIVE_VALIDATION|net=%08x|ok=%u",Read<U32>(packet+0x5c),unsigned(result&255));return result;}
Ptr __fastcall CreateGroundHook(Ptr manager,Ptr packet){
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress())-game;
 const bool tracked=GroundPacket(packet);const U32 net=Read<U32>(packet+0x5c);
 // Native 5808a0 keeps at most 30 type-1 records (count m+0x30) and first
 // removes the oldest one (m+0x40) through 57d400(m,id,1). Log it when that
 // oldest record is a weapon/talisman/goods drop: it vanishes for this peer.
 const int records=Read<int>(manager+0x30);const Ptr oldest=records>=30?Read<Ptr>(manager+0x40):0;
 if(TrackedNode(oldest))Log("GROUND_EVICT|slot=%d|mode=%d|records=%d|evict_handle=%08x|evict_net=%08x|evict_item=%u|evict_flags=%04x|incoming_net=%08x|incoming_item=%u|cap=30",Slot(),NetMode(),records,Read<U32>(oldest+0x78),Read<U32>(oldest+0x7c),Read<U32>(oldest+0x28),Read<U16>(oldest+0xca),net,Read<U32>(packet+8));
 const Ptr node=originalCreateGround(manager,packet);
 if(tracked){char head[128];sprintf_s(head,"GROUND_CREATE_RESULT|created=%d|record=%08x|record_flags=%04x|records=%d->%d",node?1:0,Read<U32>(node+0x78),Read<U16>(node+0xca),records,Read<int>(manager+0x30));PacketLog(head,packet,caller);}
 return node;
}
void __fastcall DispatchHook(Ptr manager,Ptr packet){originalDispatch(manager,packet);}
void __fastcall BroadcastHook(Ptr manager,Ptr packet){if(GroundPacket(packet))Log("HOST_BROADCAST|net=%08x|item=%u",Read<U32>(packet+0x5c),Read<U32>(packet+8));originalBroadcast(manager,packet);}
// 57d400(m,id,notify) removes one map-item record (pickup, eviction at 58098d,
// remote removal in the receive loop 57d8aa/57d9ad, ...). The caller tells which.
using RemoveRecord=uint64_t(__fastcall*)(Ptr,U32,uint8_t);RemoveRecord originalRemove{};
uint64_t __fastcall RemoveHook(Ptr manager,U32 id,uint8_t notify){
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress())-game;Ptr node{};
 if((id&31)==17){__try{node=reinterpret_cast<Ptr(__fastcall*)(Ptr,U32)>(game+0x582680)(manager,id);}__except(EXCEPTION_EXECUTE_HANDLER){node=0;}}
 const bool tracked=TrackedNode(node);U32 net{},item{};U16 flags{};
 if(tracked){net=Read<U32>(node+0x7c);item=Read<U32>(node+0x28);flags=Read<U16>(node+0xca);}
 const uint64_t result=originalRemove(manager,id,notify);
 if(tracked)Log("GROUND_REMOVE|slot=%d|mode=%d|handle=%08x|net=%08x|item=%u|flags=%04x|notify=%u|removed=%u|records_after=%d|caller=%llx",Slot(),NetMode(),id,net,item,flags,unsigned(notify),unsigned(result&255),Read<int>(manager+0x30),static_cast<unsigned long long>(caller));
 return result;
}
bool SameWeapon(Ptr a,Ptr b){
 // Fields exported by native 6c16f0 for weapon items. The other bytes are
 // padding or goods-only slots, initialized by the native constructor.
 return std::memcmp(reinterpret_cast<const void*>(a),reinterpret_cast<const void*>(b),0x1e)==0&&
  (Read<uint8_t>(a+0x1e)&3)==(Read<uint8_t>(b+0x1e)&3)&&Read<uint8_t>(a+0x1f)==Read<uint8_t>(b+0x1f)&&
  std::memcmp(reinterpret_cast<const void*>(a+0x20),reinterpret_cast<const void*>(b+0x20),0x10)==0&&
  Read<uint64_t>(a+0x3c)==Read<uint64_t>(b+0x3c);
}
// Weapons keep the strict field check (affixes, arts, state). For talismans and
// goods 6c16f0 exports only what the item instance holds, i.e. exactly what a
// pick-up followed by a backpack drop would put on the ground; the full id
// (category nibble included) and the count must still match the reward.
bool SameItem(Ptr exported,Ptr reward,U16 qty){
 if(Read<U32>(exported)!=Read<U32>(reward)||Read<U16>(exported+0x48)!=qty)return false;
 return (Read<U32>(reward)>>28)!=CategoryWeapon||SameWeapon(exported,reward);
}
bool InventoryEntry(Ptr manager,Ptr selected,Ptr entry){
 U32 handle{};const U16 qty=Read<U16>(selected+0x70);
 __try {
  // 57b490 is the acquisition's item-info conversion, before the separate
  // 1f0160 inventory insertion. It returns an owned, temporary item handle.
  reinterpret_cast<Ptr(__fastcall*)(Ptr,U32*,Ptr)>(game+0x57b490)(manager,&handle,selected+0x28);
  if(!handle)return false;
  // 578950 is also used by the real inventory discard at 7e91a0: export the
  // canonical item instance and its auxiliary value, with the reward's count.
  reinterpret_cast<void(__fastcall*)(Ptr,U32*,U16)>(game+0x578950)(entry,&handle,qty);
 } __finally {
  if(handle)reinterpret_cast<void(__fastcall*)(U32*)>(game+0x6c1c80)(&handle);
 }
 return SameItem(entry,selected+0x28,qty);
}
struct Api {
 template<class T>T read(Ptr p){return Read<T>(p);}
 Ptr manager(){return Read<Ptr>(game+0x3c10b68);}
 Ptr localSource(){return Read<Ptr>(Read<Ptr>(Read<Ptr>(game+0x3c0f0a8)+0x174e8)+8);}
 Ptr seamlessSource(){const Ptr data=Read<Ptr>(Read<Ptr>(game+0x3c078d0)+8);const int slot=Read<int>(data+8);return GetModuleHandleW(L"nrsc.dll")&&data&&slot>=0&&slot<=6?localSource()+Ptr(std::max(1,slot))*100:0;}
 Ptr find(Ptr m,U32 id){return reinterpret_cast<Ptr(__fastcall*)(Ptr,U32)>(game+0x582680)(m,id);}
 // Matches the exported entry handed to 574a60 (id, second dword and count).
 bool payload(Ptr p,Ptr entry){return Read<uint8_t>(p)==1&&Read<uint64_t>(p+8)==Read<uint64_t>(entry)&&Read<U16>(p+0x50)==Read<U16>(entry+0x48);}
 SpawnResult spawn(Ptr m,Ptr selected,Ptr* queued=nullptr){
  std::array<Ptr,4096> before{};unsigned count=0;Ptr cursor=Read<Ptr>(m+0x38);
  while(cursor&&count<before.size()){before[count++]=cursor;cursor=Read<Ptr>(cursor);}
  if(cursor)return SpawnResult::Rejected;
  const Stamp stamp{Read<Ptr>(m+0x90),Read<Ptr>(m+0x98),Read<Ptr>(m+0x38),Read<U32>(m+0x1c)};
  if(stamp.queueEnd<stamp.queueBegin||(stamp.queueEnd-stamp.queueBegin)%0xc8)return SpawnResult::Rejected;
  const Ptr oldCount=(stamp.queueEnd-stamp.queueBegin)/0xc8;
  // Materialize then re-export exactly as acquiring and discarding the item
  // would, but never call the inventory insertion/removal endpoints.
  std::array<uint8_t,0x50> item{};const Ptr entry=reinterpret_cast<Ptr>(item.data());
  if(!InventoryEntry(m,selected,entry)){Log("INVENTORY_ROUNDTRIP_REJECTED|item=%08x|exported=%08x|qty=%u->%u|source_preserved=1|no_ground_spawn=1",Read<U32>(selected+0x28),Read<U32>(entry),Read<U16>(selected+0x70),Read<U16>(entry+0x48));return SpawnResult::Rejected;}
  Log("INVENTORY_ROUNDTRIP|item=%u|category=%u|qty=%u|source_sig=%016llx|aux=%04x->%04x|tail=%08x->%08x|item_fields_preserved=1|no_inventory_slot=1",Read<U32>(entry),Read<U32>(entry)>>28,Read<U16>(entry+0x48),static_cast<unsigned long long>(ItemSignature(selected+0x20)),Read<U16>(selected+0x72),Read<U16>(entry+0x4a),Read<U32>(selected+0x74),Read<U32>(entry+0x4c));
  // Same arguments as the backpack discard 7e91a0 (players' working
  // workaround): param_3=0 picks the menu-drop placement constants in 5710c0
  // (2.5/3.5 instead of 0/1), param_4=0 leaves flag 0x8000 clear.
  reinterpret_cast<void(__fastcall*)(Ptr,Ptr,uint8_t,uint8_t)>(game+0x574a60)(m,entry,0,0);
  const Ptr begin=Read<Ptr>(m+0x90),end=Read<Ptr>(m+0x98);
  if(end>=begin&&end-begin==(oldCount+1)*0xc8&&begin){const Ptr packet=begin+oldCount*0xc8;
   if((Read<U32>(packet+0x58)&31)==17&&payload(packet,entry)){PacketLog("NATIVE_DROP_QUEUED",packet);if(queued)*queued=packet;Log("NATIVE_DROP_ACCEPTED|queue=1|item=%u|not_remote_ack=1",Read<U32>(selected+0x28));return SpawnResult::Accepted;}
  }
  cursor=Read<Ptr>(m+0x38);
  for(unsigned i=0;cursor&&i<4096;++i){
   if(std::find(before.begin(),before.begin()+count,cursor)==before.begin()+count&&
      (Read<U32>(cursor+0x78)&15)==1&&payload(cursor+0x20,entry)){
    Log("NATIVE_DROP_ACCEPTED|local_record=1|id=%u|item=%u",Read<U32>(cursor+0x78),Read<U32>(selected+0x28));return SpawnResult::Accepted;
   }
   cursor=Read<Ptr>(cursor);
  }
  const bool unchanged=stamp.sequence==Read<U32>(m+0x1c)&&stamp.queueBegin==begin&&stamp.queueEnd==end&&stamp.head==Read<Ptr>(m+0x38);
  Log("NATIVE_DROP_UNCONFIRMED|unchanged=%d|source_preserved=1",unchanged?1:0);
  return unchanged?SpawnResult::Rejected:SpawnResult::Uncertain;
 }
 void apply(Ptr m,Ptr selected){reinterpret_cast<void(__fastcall*)(Ptr,Ptr)>(game+0x57cf30)(m,selected);}
 void remove(Ptr m,U32 id){reinterpret_cast<void(__fastcall*)(Ptr,U32)>(game+0x580f70)(m,id);}
};
void __fastcall RequestHook(void* manager,U32 id){
 Api scopeApi;Choice scopeChoice{};Scope scope=Scope::NoNode;Ptr node{};
 __try{scope=Classify(scopeApi,reinterpret_cast<Ptr>(manager),id,scopeChoice);node=scopeApi.find(reinterpret_cast<Ptr>(manager),id);}
 __except(EXCEPTION_EXECUTE_HANDLER){scope=Scope::NoNode;node=0;}
 if(scope!=Scope::Ours){
  // One line per player choice: shows which placements kept the RF/native path.
  Log("FORWARD_NATIVE|id=%u|reason=%s|type=%u|flags=%04x|entries=%u|item=%08x|qty=%u|options=%u",id,ScopeName(scope),Read<U32>(node+0x78)&31,Read<U16>(node+0xca),Read<uint8_t>(node+0x20),Read<U32>(node+0x28),Read<U16>(node+0x70),scopeChoice.count);
  forwardRequest(manager,id);return;
 }
 Log("PRIVATE_PLACE_ENTER|id=%u|choices=%u|flags=%04x|lot=%u|item=%u",id,scopeChoice.count,Read<U16>(scopeChoice.selected.address+0xca),scopeChoice.selected.lot,Read<U32>(scopeChoice.selected.address+0x28));
 // Native reward callbacks are on the game thread. The lock only rejects
 // unexpected concurrent/reentrant access; it never waits inside game code.
 if(!TryAcquireSRWLockExclusive(&lock)){Log("PRIVATE_PLACE_BUSY|id=%u",id);return;}
 Result result=Result::Blocked;
 __try{Api api;result=Place(api,state,reinterpret_cast<Ptr>(manager),id);}
 __except(EXCEPTION_EXECUTE_HANDLER){state.busy=false;Log("PRIVATE_PLACE_EXCEPTION|id=%u|code=%08lx|no_auto_retry",id,GetExceptionCode());}
 ReleaseSRWLockExclusive(&lock);
 if(result==Result::Native){Log("FORWARD_NATIVE|id=%u|reason=revalidate_failed",id);forwardRequest(manager,id);return;}
 Log("PRIVATE_PLACE_RESULT|id=%u|result=%u|placed=%d|native_spawn_and_cleanup=1",id,static_cast<unsigned>(result),result==Result::Placed?1:0);
}
// Host only. 57f930(m,&id) is the 0x2C/0x0C broadcast after native 57cf30 has
// turned one reward choice into an in-place item (callers 5759a9 the host's own
// choice, 5825d1/57dc81 a client's 0x0B, 574260 a deferred 0x0B). 0x0C carries
// only the id, and a client holds only its own share of a host-made orb (nrsc
// ORB lines: 495+311 single-owner drops on clients, no full set), so the other
// clients find nothing: the item exists for the host and the placer only.
// After the native broadcast, put the item down the way a backpack drop does
// (type-1 ground item, full packet to every peer) at the orb's spot, then remove
// the converted record the way the host completes a pickup (57d400(m,id,1),
// then 0x03 to every peer through 57fb50). Anything else keeps the native path.
using PublicBroadcast=void(__fastcall*)(Ptr,U32*);PublicBroadcast originalPublicBroadcast{};
bool publicBusy{};
template<class T>void Write(Ptr p,T value){std::memcpy(reinterpret_cast<void*>(p),&value,sizeof(value));}
const char* PublicScope(Api& api,Ptr m,U32 id,Ptr& node){
 node=api.find(m,id);
 if(!node||m!=api.manager())return "no_node_or_manager";
 const U32 handle=Read<U32>(node+0x78);
 // Networked enemy (0x12) or object (0x13) reward record; private ones never get here.
 if((handle&31)!=0x12&&(handle&31)!=0x13)return "node_type";
 if(Read<U16>(node+0xca)&0x180)return "still_owned";
 // 57cf30 has released the other choices; 57d400 below removes a whole group.
 if(Read<Ptr>(node+0x10)||Read<Ptr>(node+0x18))return "grouped";
 if(Read<uint8_t>(node+0x20)!=1)return "not_single_entry";
 const unsigned category=Read<U32>(node+0x28)>>28;
 if(!PlaceableCategory(category))return "unsupported_category";
 if(!PlaceableQuantity(category,Read<U16>(node+0x70)))return "quantity";
 return nullptr;
}
void PublicPlace(Ptr m,U32 id,Ptr caller){
 Api api;Ptr node{};
 if(const char* skip=PublicScope(api,m,id,node)){Log("PUBLIC_PLACE_SKIP|id=%08x|reason=%s|type=%u|flags=%04x|entries=%u|item=%08x|qty=%u|caller=%llx",id,skip,Read<U32>(node+0x78)&31,Read<U16>(node+0xca),Read<uint8_t>(node+0x20),Read<U32>(node+0x28),Read<U16>(node+0x70),static_cast<unsigned long long>(caller));return;}
 // The node keeps its packet at +0x20: map +0x94 and position +0x98 are the
 // packet's +0x74 and +0x78. Read them before any native call.
 const U32 item=Read<U32>(node+0x28),map=Read<U32>(node+0x94);float pos[3];
 for(unsigned i=0;i<3;++i)pos[i]=Read<float>(node+0x98+4*i);
 Log("PUBLIC_PLACE_ENTER|id=%08x|item=%u|qty=%u|flags=%04x|map=%08x|pos=%.2f,%.2f,%.2f|caller=%llx",id,item,Read<U16>(node+0x70),Read<U16>(node+0xca),map,double(pos[0]),double(pos[1]),double(pos[2]),static_cast<unsigned long long>(caller));
 Ptr packet{};const SpawnResult spawned=api.spawn(m,node,&packet);
 if(spawned!=SpawnResult::Accepted){Log("PUBLIC_PLACE_RESULT|id=%08x|placed=0|spawn=%s|in_place_record_kept=1",id,spawned==SpawnResult::Rejected?"rejected":"uncertain");return;}
 // Queued packets are sent later as they are (578b80), so moving the queued copy
 // moves the item on every machine. The start point (+0x84, set by 5710c0 from
 // the player) is the same spot: the item is already lying there.
 if(packet){Write<U32>(packet+0x74,map);for(unsigned i=0;i<3;++i){Write<float>(packet+0x78+4*i,pos[i]);Write<float>(packet+0x84+4*i,pos[i]);}PacketLog("PUBLIC_PLACE_QUEUED",packet);}
 const unsigned removed=unsigned(reinterpret_cast<RemoveRecord>(game+0x57d400)(m,id,1)&255);
 if(removed)reinterpret_cast<void(__fastcall*)(Ptr,U32)>(game+0x57fb50)(m,id);
 Log("PUBLIC_PLACE_RESULT|id=%08x|placed=1|item=%u|at_orb=%d|removed=%u|record_left=%d",id,item,packet?1:0,removed,api.find(m,id)?1:0);
}
void __fastcall PublicBroadcastHook(Ptr manager,U32* id){
 const Ptr caller=reinterpret_cast<Ptr>(_ReturnAddress())-game;const U32 value=Read<U32>(reinterpret_cast<Ptr>(id));
 originalPublicBroadcast(manager,id);
 if(NetMode()!=3||!id||publicBusy)return;
 publicBusy=true;
 __try{PublicPlace(manager,value,caller);}
 __except(EXCEPTION_EXECUTE_HANDLER){Log("PUBLIC_PLACE_EXCEPTION|id=%08x|code=%08lx|in_place_record_kept_unless_logged",value,GetExceptionCode());}
 publicBusy=false;
}
bool Guard(Ptr base,Ptr rva,const uint8_t* bytes,size_t count){__try{return std::memcmp(reinterpret_cast<void*>(base+rva),bytes,count)==0;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
void InstallObservers(){
 const auto initialized=MH_Initialize();if(initialized!=MH_OK&&initialized!=MH_ERROR_ALREADY_INITIALIZED){Log("DIAGNOSTICS_DISABLED|init=%d",int(initialized));return;}
 struct Observer {Ptr rva;void* detour;void** original;};
 const Observer observers[]={
  {0x571580,reinterpret_cast<void*>(&ParseHook),reinterpret_cast<void**>(&originalParse)},
  {0x573100,reinterpret_cast<void*>(&ValidatePacketHook),reinterpret_cast<void**>(&originalValidatePacket)},
  {0x57c8f0,reinterpret_cast<void*>(&ValidateIncomingHook),reinterpret_cast<void**>(&originalValidateIncoming)},
  {0x5808a0,reinterpret_cast<void*>(&CreateGroundHook),reinterpret_cast<void**>(&originalCreateGround)},
  {0x5759e0,reinterpret_cast<void*>(&DispatchHook),reinterpret_cast<void**>(&originalDispatch)},
  {0x57fa30,reinterpret_cast<void*>(&BroadcastHook),reinterpret_cast<void**>(&originalBroadcast)},
  {0x57d400,reinterpret_cast<void*>(&RemoveHook),reinterpret_cast<void**>(&originalRemove)}
 };
 static_assert(sizeof(observers)/sizeof(observers[0])==sizeof(drop_abi::observerGuards)/sizeof(drop_abi::observerGuards[0]),"one ABI guard per observer, same order");
 for(unsigned i=0;i<sizeof(observers)/sizeof(observers[0]);++i){const auto& o=observers[i];const auto& guard=drop_abi::observerGuards[i];
  if(!Guard(game,guard.rva,guard.bytes,guard.size)){Log("DIAGNOSTIC_HOOK_SKIPPED|rva=%llx|abi_or_owner",static_cast<unsigned long long>(o.rva));continue;}
  void* target=reinterpret_cast<void*>(game+o.rva);const auto created=MH_CreateHook(target,o.detour,o.original);
  const auto enabled=created==MH_OK?MH_EnableHook(target):created;
  Log("DIAGNOSTIC_HOOK|rva=%llx|create=%d|enable=%d",static_cast<unsigned long long>(o.rva),int(created),int(enabled));
 }
}
void InstallPublicPlace(){
 for(const auto& guard:drop_abi::publicPlaceGuards)if(!Guard(game,guard.rva,guard.bytes,guard.size)){Log("PUBLIC_PLACE_DISABLED|rva=%llx|abi_or_owner",static_cast<unsigned long long>(guard.rva));return;}
 void* target=reinterpret_cast<void*>(game+0x57f930);const auto created=MH_CreateHook(target,reinterpret_cast<void*>(&PublicBroadcastHook),reinterpret_cast<void**>(&originalPublicBroadcast));
 const auto enabled=created==MH_OK?MH_EnableHook(target):created;
 Log("PUBLIC_PLACE_HOOK|rva=57f930|create=%d|enable=%d",int(created),int(enabled));
}
DWORD WINAPI Initialize(void*){
 game=reinterpret_cast<Ptr>(GetModuleHandleW(nullptr));
 for(const auto& guard:drop_abi::guards)if(!Guard(game,guard.rva,guard.bytes,guard.size)){Log("DISABLED|native_abi_mismatch|rva=%llx",static_cast<unsigned long long>(guard.rva));return 0;}
 const uint8_t indirect[]={0xff,0x25,0,0,0,0};
 for(unsigned attempt=0;attempt<600;++attempt){
  const Ptr rf=reinterpret_cast<Ptr>(GetModuleHandleW(L"RevenantFix.dll"));
  // Ownership, not RF file identity: any RF build whose discard hook owns
  // 575810 is chained, so an RF rebuild cannot silently disable this module.
  if(rf&&Guard(game,0x575810,indirect,6)){
   const Ptr target=Read<Ptr>(game+0x575816);
   const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(rf);const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(rf+dos->e_lfanew);
   if(target<rf||target>=rf+nt->OptionalHeader.SizeOfImage){Log("DISABLED|discard_hook_not_owned_by_expected_RF");return 0;}
   forwardRequest=reinterpret_cast<Request>(target);
   // Only an active module starts the writer; disabled paths log once, synchronously.
   const bool asyncLog=drop_log::Start(self);
   // Keep RF's existing hook chain; only its indirect jump destination changes.
   DWORD oldProtect{};auto* location=reinterpret_cast<void*>(game+0x575816);
   if(!VirtualProtect(location,sizeof(Ptr),PAGE_EXECUTE_READWRITE,&oldProtect)){Log("DISABLED|hook_protection");return 0;}
   const Ptr replacement=reinterpret_cast<Ptr>(&RequestHook);std::memcpy(location,&replacement,sizeof(replacement));FlushInstructionCache(GetCurrentProcess(),location,sizeof(Ptr));DWORD ignored{};VirtualProtect(location,sizeof(Ptr),oldProtect,&ignored);
   InstallObservers();InstallPublicPlace();
   const char* build=revenant_compat::IdentifySupportedBuild(reinterpret_cast<HMODULE>(rf));
   Log("ACTIVE|build=place-visible-items|weapon_talisman_goods|host_public_place|native_item_instance_roundtrip_and_single_drop|menu_discard_args_0_0|native_sphere_removal|ground_evict_remove_diag|log=%s|ordinary_requests_forward_to_RF|rf_build=%s",asyncLog?"async":"sync",build?build:"unlisted");return 0;
  }
  Sleep(50);
 }
 Log("DISABLED|RF_discard_hook_timeout");return 0;
}
}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){self=instance;DisableThreadLibraryCalls(instance);HANDLE worker=CreateThread(nullptr,0,Initialize,nullptr,0,nullptr);if(worker)CloseHandle(worker);}return TRUE;}

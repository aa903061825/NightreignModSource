#pragma once
#include "AbilityStackBridge.generated.h"
// Snapshot the SAME installed-effect list used by the guarded native hasEffect
// routine. No inventory guess, selection counter, save write, or remote actor scan.
namespace ability_stacks {
struct Snapshot {std::array<unsigned,5> counts{};bool request{},response{};};
template<class T>bool ReadExact(UP address,T& value) noexcept {
 if(address<0x10000||address>0x00007FFFFFFFFFFFull-sizeof(T))return false;
 __try{value=*reinterpret_cast<const T*>(address);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool ReadList(UP head,Snapshot& out) noexcept {
 Snapshot value{};std::array<UP,4096> visited{};unsigned used=0;
 for(UP node=head;node;){
  if(used==visited.size())return false;
  for(unsigned n=0;n<used;++n)if(visited[n]==node)return false;
  visited[used++]=node;int id{};UP next{};
  if(!ReadExact(node+8,id)||!ReadExact(node+0x38,next))return false;
  for(unsigned i=0;i<stack_contract::roots.size();++i)
   if(static_cast<U32>(id)==stack_contract::roots[i]&&value.counts[i]<stack_contract::maxStacks)++value.counts[i];
  if(static_cast<U32>(id)==stack_contract::request)value.request=true;
  if(static_cast<U32>(id)==stack_contract::response)value.response=true;
  node=next;
 }
 out=value;return true;
}
bool AddMarker(UP player,U32 id) noexcept {
 if(!player||player!=LocalPlayer())return false;
 __try{Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),static_cast<int>(id),false);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Only handshaking state is cached. Every published quantity is reread from the
// current actor. HKS clears consumed bit markers and waits for a clear barrier.
void Tick(UP data,UP player) noexcept {
 static std::atomic_flag busy=ATOMIC_FLAG_INIT;
 if(busy.test_and_set(std::memory_order_acquire))return;
 struct Exit {std::atomic_flag& f;~Exit(){f.clear(std::memory_order_release);}} exit{busy};
 static UP previousData{},previousPlayer{};static bool waiting{},disabled{};
 static std::array<unsigned,5> logged{};static bool didLog{};
 if(data!=previousData||player!=previousPlayer){previousData=data;previousPlayer=player;waiting=false;disabled=false;didLog=false;}
 if(disabled||data!=LocalData()||player!=LocalPlayer()||!data||!player)return;
 UP state{},head{};Snapshot s;
 if(!ReadExact(player+0x190,state)||!state||!ReadExact(state+8,head)||!ReadList(head,s))return;
 if(waiting){if(!s.request&&!s.response)waiting=false;return;}
 if(!s.request||s.response)return;
 // No expired/old snapshot can be mixed into the next one: the requester checks
 // all 35 bits absent before raising request, and never reuses an open request.
 for(unsigned i=0;i<s.counts.size();++i)for(unsigned bit=0;bit<7;++bit)
  if(s.counts[i]&(1u<<bit))if(!AddMarker(player,stack_contract::markerBase+i*7+bit)){disabled=true;return;}
 if(!AddMarker(player,stack_contract::response)){disabled=true;return;}
 waiting=true;
 if(!didLog||logged!=s.counts){logged=s.counts;didLog=true;Log("ABILITY_STACK_SNAPSHOT|arrow=%u|serpent=%u|snow=%u|nebula=%u|gold=%u|source=current_local_installed_effects|no_selection_counter",s.counts[0],s.counts[1],s.counts[2],s.counts[3],s.counts[4]);}
}
#ifdef NATIVE_SELFTEST
int Fixtures() {
 struct alignas(8) Node {std::array<U8,0x70> bytes{};};
 std::vector<Node> nodes(505);unsigned checks=0;
 auto put=[&](unsigned n,int id,UP next){memcpy(nodes[n].bytes.data()+8,&id,4);memcpy(nodes[n].bytes.data()+0x38,&next,8);};
 auto headOf=[&](unsigned n){return reinterpret_cast<UP>(nodes[n].bytes.data());};
 // Execute the exact guarded native predicate as an independent membership
 // comparison. It does not invoke the game or accept fake PlayerIns instances.
 auto machine=static_cast<U8*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));if(!machine)return 1;
 memcpy(machine,selection_abi::hasEffectBytes.data(),selection_abi::hasEffectBytes.size());FlushInstructionCache(GetCurrentProcess(),machine,4096);
 using Has=bool(__fastcall*)(void*,int);auto nativeHas=reinterpret_cast<Has>(machine);
 std::array<UP,2> list{};
 for(unsigned quantity=0;quantity<=stack_contract::maxStacks;++quantity){
  unsigned n=0;for(unsigned kind=0;kind<5;++kind)for(unsigned k=0;k<quantity;++k){put(n,static_cast<int>(stack_contract::roots[kind]),headOf(n+1));++n;}
  put(n,static_cast<int>(stack_contract::request),headOf(n+1));++n;put(n,1234,0);
  list[1]=headOf(0);Snapshot s;if(!ReadList(list[1],s)||!s.request||s.response){VirtualFree(machine,0,MEM_RELEASE);return 2;}
  for(unsigned kind=0;kind<5;++kind){if(s.counts[kind]!=quantity||nativeHas(list.data(),static_cast<int>(stack_contract::roots[kind]))!=(quantity>0)){VirtualFree(machine,0,MEM_RELEASE);return 3;}checks+=2;}
 }
 Snapshot out{};out.counts.fill(17);const auto sentinel=out.counts;
 put(0,static_cast<int>(stack_contract::roots[0]),headOf(0));if(ReadList(headOf(0),out)||out.counts!=sentinel){VirtualFree(machine,0,MEM_RELEASE);return 4;}++checks;
 put(0,static_cast<int>(stack_contract::roots[1]),1);if(ReadList(headOf(0),out)||out.counts!=sentinel){VirtualFree(machine,0,MEM_RELEASE);return 5;}++checks;
 if(!ReadList(0,out)||out.counts!=std::array<unsigned,5>{}){VirtualFree(machine,0,MEM_RELEASE);return 6;}++checks;
 put(0,static_cast<int>(stack_contract::roots[0]),0);Snapshot first,second;
 if(!ReadList(headOf(0),first)||!ReadList(0,second)||first.counts[0]!=1||second.counts[0]!=0){VirtualFree(machine,0,MEM_RELEASE);return 7;}++checks;
 VirtualFree(machine,0,MEM_RELEASE);printf("ABILITY_STACK_NATIVE_FIXTURES_PASS|checks=%u|counts0_to99|five_channels|actual_native_membership_predicate|invalid_list_rejected|independent_snapshots|not_gameplay\n",checks);return 0;
}
#endif
}

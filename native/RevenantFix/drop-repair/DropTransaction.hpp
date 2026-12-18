#pragma once
#include <array>
#include <cstdint>
#include <cstring>
namespace weapon_drop {
using Ptr=uintptr_t;using U32=uint32_t;using U16=uint16_t;
struct Node {Ptr address{},source{};U32 id{},lot{};};
struct Choice {std::array<Node,32> nodes{};unsigned count{};Node selected{};};
struct Stamp {Ptr queueBegin{},queueEnd{},head{};U32 sequence{};};
enum class SpawnResult {Rejected,Accepted,Uncertain};
enum class Result {Native,Placed,Retryable,Blocked};
// Only local-source type-2 weapon choices which native 575810 cannot sync:
// owner==0 returns early; network bit clear performs local conversion only.
// Owned AND networked choices retain the original route (no second spawn).
template<class Api> bool Validate(Api& api,Ptr manager,U32 id,Choice& choice){
 const Ptr selected=api.find(manager,id),source=api.localSource();
 if(!selected||!source||manager!=api.manager())return false;
 const Ptr selectedSource=api.template read<Ptr>(selected+0x80);
 if(selectedSource!=source&&selectedSource!=api.seamlessSource())return false;
 Ptr root=selected;
 for(unsigned i=0;;++i){const Ptr prev=api.template read<Ptr>(root+0x18);if(!prev)break;if(i>=31)return false;root=prev;}
 const U32 lot=api.template read<U32>(root+0xd8);Ptr previous=0;bool found=false;
 for(Ptr node=root;node;node=api.template read<Ptr>(node+0x10)){
  if(choice.count>=choice.nodes.size())return false;
  const U32 nodeId=api.template read<U32>(node+0x78);
  const U16 flags=api.template read<U16>(node+0xca);
  if((nodeId&15)!=2||((flags&0x180)!=0&&(nodeId&0x10)!=0)||
     api.template read<Ptr>(node+0x18)!=previous||api.template read<Ptr>(node+0x80)!=selectedSource||
     api.template read<U32>(node+0xd8)!=lot||api.find(manager,nodeId)!=node)return false;
  const Node identity{node,selectedSource,nodeId,lot};choice.nodes[choice.count++]=identity;
  if(node==selected){choice.selected=identity;found=true;}
  previous=node;
 }
 return found&&api.template read<uint8_t>(selected+0x20)==1&&
        (api.template read<U32>(selected+0x28)>>28)==0&&
        api.template read<U16>(selected+0x70)==1;
}
struct Receipt {Ptr manager{};Node node{};};
struct State {
 std::array<Receipt,512> receipts{};unsigned used{};bool busy{};
 bool contains(Ptr manager,const Node& n)const{
  for(unsigned i=0;i<used;++i){const auto& r=receipts[i];if(r.manager==manager&&r.node.address==n.address&&r.node.source==n.source&&r.node.id==n.id&&r.node.lot==n.lot)return true;}
  return false;
 }
};
template<class Api> Result Place(Api& api,State& state,Ptr manager,U32 id){
 Choice choice{};
 if(!Validate(api,manager,id,choice))return Result::Native;
 if(state.busy)return Result::Blocked;
 unsigned retained=0;
 for(unsigned i=0;i<state.used;++i){const auto& r=state.receipts[i];if(r.manager!=manager)continue;const Ptr live=api.find(r.manager,r.node.id);
  if(live==r.node.address&&api.template read<Ptr>(live+0x80)==r.node.source&&api.template read<U32>(live+0xd8)==r.node.lot)state.receipts[retained++]=r;
 }
 state.used=retained;
 for(unsigned i=0;i<choice.count;++i)if(state.contains(manager,choice.nodes[i]))return Result::Blocked;
 if(state.used+choice.count>state.receipts.size())return Result::Blocked;
 state.busy=true;
 // Reserve every option before entering native code; reentry cannot mint a copy.
 const unsigned start=state.used;
 for(unsigned i=0;i<choice.count;++i)state.receipts[state.used++]={manager,choice.nodes[i]};
 const SpawnResult accepted=api.spawn(manager,choice.selected.address);
 if(accepted==SpawnResult::Rejected){state.used=start;state.busy=false;return Result::Retryable;}
 if(accepted==SpawnResult::Uncertain){state.busy=false;return Result::Blocked;}
 // Native apply performs choice bookkeeping and sibling cleanup. Then native
 // removal releases the selected private sphere. No manual flag/mesh hiding.
 api.apply(manager,choice.selected.address);
 for(unsigned i=0;i<choice.count;++i){const auto& n=choice.nodes[i];
  const Ptr live=api.find(manager,n.id);
  if(live==n.address&&api.template read<Ptr>(live+0x80)==n.source&&api.template read<U32>(live+0xd8)==n.lot)api.remove(manager,n.id);
 }
 for(unsigned i=0;i<choice.count;++i){const auto& n=choice.nodes[i];const Ptr live=api.find(manager,n.id);
  if(live==n.address&&api.template read<Ptr>(live+0x80)==n.source&&api.template read<U32>(live+0xd8)==n.lot){state.busy=false;return Result::Blocked;}
 }
 state.busy=false;return Result::Placed;
}
}

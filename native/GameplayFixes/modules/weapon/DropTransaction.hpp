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
// This transaction owns only local, non-networked type-2 reward choices.
// Normal synchronized choices always retain the existing native request path.
// Why a request is not ours (logged; the request then keeps the native/RF path).
enum class Scope:unsigned {Ours,NoNode,ForeignSource,ChainTooLong,ChainFull,NodeType,NotPrivate,ChainMismatch,NotInChain,NotSingleEntry,Category,Quantity};
inline const char* ScopeName(Scope s){
 static const char* names[]={"ours","no_node_or_manager","foreign_source","chain_too_long","chain_full","node_type","not_private_owner_zero","chain_mismatch","selected_not_in_chain","not_single_entry","unsupported_category","quantity"};
 return unsigned(s)<sizeof(names)/sizeof(names[0])?names[unsigned(s)]:"?";
}
// Item id high nibble. Native 575810 returns early for every owner-zero private
// choice (flags&0x180==0), so weapons, talismans and goods all need this route;
// backpack drops of all three use the same 578950 export and 574a60 producer.
enum : unsigned {CategoryWeapon=0,CategoryTalisman=2,CategoryGoods=4};
inline bool PlaceableCategory(unsigned c){return c==CategoryWeapon||c==CategoryTalisman||c==CategoryGoods;}
// Weapons and talismans are single items; goods stacks keep their count (native
// menu drops clamp to 999).
inline bool PlaceableQuantity(unsigned c,U16 qty){return c==CategoryGoods?qty>=1&&qty<=999:qty==1;}
template<class Api> Scope Classify(Api& api,Ptr manager,U32 id,Choice& choice){
 const Ptr selected=api.find(manager,id),source=api.localSource();
 if(!selected||!source||manager!=api.manager())return Scope::NoNode;
 const Ptr selectedSource=api.template read<Ptr>(selected+0x80);
 if(selectedSource!=source&&selectedSource!=api.seamlessSource())return Scope::ForeignSource;
 Ptr root=selected;
 for(unsigned i=0;;++i){const Ptr prev=api.template read<Ptr>(root+0x18);if(!prev)break;if(i>=31)return Scope::ChainTooLong;root=prev;}
 const U32 lot=api.template read<U32>(root+0xd8);Ptr previous=0;bool found=false;
 for(Ptr node=root;node;node=api.template read<Ptr>(node+0x10)){
  if(choice.count>=choice.nodes.size())return Scope::ChainFull;
  const U32 nodeId=api.template read<U32>(node+0x78);
  if((nodeId&31)!=2)return Scope::NodeType;
  if((api.template read<U16>(node+0xca)&0x47c0)!=0x4040)return Scope::NotPrivate;
  if(api.template read<Ptr>(node+0x18)!=previous||api.template read<Ptr>(node+0x80)!=selectedSource||
     api.template read<U32>(node+0xd8)!=lot||api.find(manager,nodeId)!=node)return Scope::ChainMismatch;
  const Node identity{node,selectedSource,nodeId,lot};choice.nodes[choice.count++]=identity;
  if(node==selected){choice.selected=identity;found=true;}
  previous=node;
 }
 if(!found)return Scope::NotInChain;
 if(api.template read<uint8_t>(selected+0x20)!=1)return Scope::NotSingleEntry;
 const unsigned category=api.template read<U32>(selected+0x28)>>28;
 if(!PlaceableCategory(category))return Scope::Category;
 if(!PlaceableQuantity(category,api.template read<U16>(selected+0x70)))return Scope::Quantity;
 return Scope::Ours;
}
template<class Api> bool Validate(Api& api,Ptr manager,U32 id,Choice& choice){return Classify(api,manager,id,choice)==Scope::Ours;}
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

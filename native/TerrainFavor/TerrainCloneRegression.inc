#pragma once
// Execute the actual hooks against one simulated native owner/inventory.
// Clone edges mirror 210927/21095A -> 804C90 -> 804CCB. This is NOT an in-game test.
namespace terrain {
namespace clone_regression {
using Item=std::array<U8,0x108>;
struct Environment {
 std::array<U8,0x17600> world{};
 std::array<U8,0x10> dataManager{};
 std::array<U8,0x500> data{};
 std::array<U8,0xb0> menuManager{};
 std::array<U8,0x200> menuTask{};
 std::array<U8,0x700> player{}; // PlayerIns: +0x630 WepSpEffectEquipCtrl
 std::array<U8,0x100> otherPlayer{},instance{};
 std::array<U8,0x40> ctrl{};std::array<U32,6> ctrlCache{},equipped{};
 unsigned removes{},applies{},removeAfterRebuild{},applyBeforeRebuild{};
 std::array<U8,20*512> inventory{};
 std::array<Item,4> items{};
 Item initial{},upgraded{};
 std::array<U8,0x110> anvil{}; // native anvil callback: UiItem at +8
 unsigned upgrades{},changes{},rewrittenAtRefresh{},cleanups{};
 U32 oldWeapon{41750000u},newWeapon{41750015u},slot{392u},handle{2155874683u};
 Raw preimage{};
};
Environment* env{};
template<class T>void Put(UP address,T value){memcpy(reinterpret_cast<void*>(address),&value,sizeof value);}
UP Address(const void* p){return reinterpret_cast<UP>(p);}
UP __fastcall NativeCopy(void* out,const void* input){memcpy(out,input,0x108);return Address(out);}
UP __fastcall NativeCleanup(void* member){++env->cleanups;return Address(member);}
void __fastcall NativeChange(void* wrapper,const U32* newId){
 ++env->changes;const UP object=Read<UP>(Address(wrapper)+8);
 if(Read<U32>(object+0x20)!=8760050u&&Read<U32>(object+0x24)!=8770050u&&Read<U32>(object+0x28)!=8762050u
  &&(Read<U8>(object+0x36)&3u)==0)++env->rewrittenAtRefresh;
 Put(object+0xc,*newId); // Actual native ID update/rebuild stands outside our affix writer.
}
// WepSpEffectEquipCtrl remove/apply/current with the native contract: remove reads the derived list, so it must run before the rebuild.
void __fastcall NativeCtrlRemove(void*,U32 slot,bool keep){++env->removes;if(env->changes||keep)++env->removeAfterRebuild;if(slot<6)env->ctrlCache[slot]=0;}
void __fastcall NativeCtrlApply(void*,U32 slot,U32 handle,bool){++env->applies;if(!env->changes)++env->applyBeforeRebuild;if(slot<6)env->ctrlCache[slot]=handle;}
U32 __fastcall NativeCtrlCurrent(void*,U32 slot){return slot<6?env->equipped[slot]:0;}
void WireCtrl(){
 Put(image+WepCtrlVtable+0x30,Address(&NativeCtrlApply));Put(image+WepCtrlVtable+0x38,Address(&NativeCtrlRemove));Put(image+WepCtrlVtable+0x58,Address(&NativeCtrlCurrent));
 Put(Address(env->ctrl.data()),image+WepCtrlVtable);Put(Address(env->ctrl.data())+0x18,Address(env->ctrlCache.data()));Put(Address(env->ctrl.data())+0x20,U32(6));
 Put(Address(env->player.data())+WepCtrlOffset,Address(env->ctrl.data()));
}
void Equip(U32 slot,U32 handle){env->ctrlCache[slot]=handle;env->equipped[slot]=handle;}
void __fastcall NativeCommit(void* oldItem,void* newItem){
 ++env->upgrades;U32 selectedHandle{};
 if(!SelectedHandle(Address(env->data.data()),Read<U32>(Address(oldItem)+0x50),selectedHandle))return;
 struct Wrapper {U32 handle,pad;UP object;} wrapper{selectedHandle,0,Address(env->instance.data())};
 const U32 newId=Read<U32>(Address(newItem)+0x54);
 ChangeHook(&wrapper,&newId);
}
// 807C70: next-level item from the callback's UiItem, then the (unhooked) 8093B0 commit.
UP __fastcall NativeAnvil(void* callback,void*,void*,void*){NativeCommit(reinterpret_cast<U8*>(callback)+8,env->upgraded.data());return 0;}
void Anvil(){memcpy(env->anvil.data()+8,env->initial.data(),env->initial.size());AnvilInvokeHook(env->anvil.data(),nullptr,nullptr,nullptr);}
UP __fastcall NativeRequest(void* out,const void* input){CopyHook(env->items[0].data(),input);return Address(out);}
void Clone(unsigned from,unsigned to){
#ifdef TERRAIN_LEGACY_REPRO
 NativeCopy(env->items[to].data(),env->items[from].data()); // Cover this native call site explicitly.
#else
 CloneHook(env->items[to].data(),env->items[from].data());
#endif
}
void Destroy(unsigned n){
#ifdef TERRAIN_LEGACY_REPRO
 NativeCleanup(env->items[n].data()+0x78);
#else
 CleanupHook(env->items[n].data()+0x78);
#endif
}
void Reset(bool tagged=true){
 *env=Environment{};bindings={};source={};selected=nullptr;creating=nullptr;
 active.store(true);sequence.store(1);
#ifndef TERRAIN_LEGACY_REPRO
 requestSequence.store(0);
 originalCleanup=&NativeCleanup;
#endif
 originalCopy=&NativeCopy;originalRequest=&NativeRequest;originalCommit=&NativeCommit;originalChange=&NativeChange;
#ifndef TERRAIN_LEGACY_REPRO
 originalAnvil=&NativeAnvil;
#endif
 Put(image+0x3c0f0a8,Address(env->world.data()));Put(Address(env->world.data())+0x174e8,Address(env->player.data()));
 Put(image+0x3c078d0,Address(env->dataManager.data()));Put(Address(env->dataManager.data())+8,Address(env->data.data()));
 Put(image+0x3c149d8,Address(env->menuManager.data()));Put(Address(env->menuManager.data())+0xa0,Address(env->menuTask.data()));
 Put(Address(env->menuTask.data())+0x100,UP(0x12000u));Put(Address(env->menuTask.data())+0x180,UP(57u));
 if(tagged)source={0x12000u,57u,Address(env->player.data()),Address(env->data.data()),1u};
 const UP container=Address(env->data.data())+0x1d8+0x1c8;
 Put(container+8,U32(512));Put(container+0x1c,U32(512));Put(container+0x40,Address(env->inventory.data()));
 Put(Address(env->inventory.data())+env->slot*20u,env->handle);
 Put(Address(env->initial.data())+0x50,env->slot);Put(Address(env->initial.data())+0x54,env->oldWeapon);
 env->upgraded=env->initial;Put(Address(env->upgraded.data())+0x54,env->newWeapon);
 for(std::size_t n=0;n<env->preimage.size();++n)env->preimage[n]=static_cast<U8>((n*13u+7u)&255u);
 // a red weapon carrying only curses (normal and deep), so the volcano rolls all three slots as before.
 Put(Address(env->preimage.data())+8,U32(8760050u));Put(Address(env->preimage.data())+12,U32(8770050u));Put(Address(env->preimage.data())+16,U32(8762050u));
 Put(Address(env->preimage.data())+DeepSlots,U32(8760050u));Put(Address(env->preimage.data())+DeepSlots+4,U32(8831250u));Put(Address(env->preimage.data())+DeepSlots+8,U32(0xffffffffu));
 env->preimage[0x1e]=0xa7u;
 memcpy(env->instance.data()+0x18,env->preimage.data(),env->preimage.size());Put(Address(env->instance.data())+0xc,env->oldWeapon);
 WireCtrl();
}
void MakeChain(){
 RequestHook(nullptr,env->initial.data());
 // No CreationScope remains. Legitimate asynchronous copies must still inherit.
 Clone(0,1);Destroy(0);Clone(1,2);Destroy(1);
 // Completion can outlive its menu. Authentication is now the copied request.
 Put(Address(env->menuTask.data())+0x100,UP(0));Put(Address(env->menuTask.data())+0x180,UP(0));source={};
}
bool Unchanged(){return memcmp(env->instance.data()+0x18,env->preimage.data(),env->preimage.size())==0;}
bool PositiveAndPreserved(){
 const U32 a=Read<U32>(Address(env->instance.data())+0x20),b=Read<U32>(Address(env->instance.data())+0x24),c=Read<U32>(Address(env->instance.data())+0x28);
 if(a==b||b==c||a==c||(env->instance[0x36]&3u))return false;
 for(U32 id:{a,b,c}){bool gold=false;for(const auto& g:terrain_catalog::Golds)if(GoldTier(static_cast<U32>(g.effect.id))==id)gold=true;if(!gold)return false;}
 for(std::size_t n=0;n<env->preimage.size();++n)if(!(n>=8&&n<20)&&!(n>=DeepSlots&&n<DeepSlots+12)&&n!=0x1e&&env->instance[0x18+n]!=env->preimage[n])return false;
 for(std::size_t n=DeepSlots;n<DeepSlots+12;++n)if(env->instance[0x18+n]!=0xffu)return false; // red curse and old deep pair gone
 return (env->instance[0x36]&0xfcu)==(env->preimage[0x1e]&0xfcu);
}
int Run(){
 Reset();MakeChain();CommitHook(env->items[2].data(),env->upgraded.data());
#ifdef TERRAIN_LEGACY_REPRO
 if(env->upgrades!=1||env->changes!=1||env->rewrittenAtRefresh||!Unchanged())return 1;
 printf("TERRAIN_LEGACY_CLONE_LOSS_REPRODUCED|compiled_actual_v1_source=1|initial_binding=1|native_clones=2|upgrade_forwarded=1|affix_writes=0|NOT_GAMEPLAY\n");return 0;
#else
 if(env->upgrades!=1||env->changes!=1||env->rewrittenAtRefresh!=1||!PositiveAndPreserved())return 1;
 if(Read<U32>(Address(env->instance.data())+0xc)!=env->newWeapon)return 2;
 unsigned cases=1;
 Reset(false);MakeChain();CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->upgrades!=1||env->rewrittenAtRefresh||!Unchanged())return 3;++cases;
 Reset();MakeChain();Destroy(2);CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->upgrades!=1||env->rewrittenAtRefresh||!Unchanged())return 4;++cases;
 Reset();MakeChain();Put(Address(env->world.data())+0x174e8,Address(env->otherPlayer.data()));CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->upgrades!=1||env->rewrittenAtRefresh||!Unchanged())return 5;++cases;
 Reset();MakeChain();Put(Address(env->inventory.data())+env->slot*20u,env->handle+1u);CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->upgrades!=1||env->rewrittenAtRefresh||!Unchanged())return 6;++cases;
 // A sibling copy cannot grant a second reroll after the first consumes the request.
 Reset();RequestHook(nullptr,env->initial.data());Clone(0,1);Clone(0,2);Destroy(0);
 CommitHook(env->items[1].data(),env->upgraded.data());if(env->rewrittenAtRefresh!=1||!PositiveAndPreserved())return 7;
 memcpy(env->instance.data()+0x18,env->preimage.data(),env->preimage.size());Put(Address(env->instance.data())+0xc,env->oldWeapon);env->rewrittenAtRefresh=0;
 CommitHook(env->items[2].data(),env->upgraded.data());if(env->upgrades!=2||env->rewrittenAtRefresh||!Unchanged())return 8;++cases;
 // Reuse of a previously authorized allocation by an unannotated request is not authorization.
 Reset();MakeChain();CopyHook(env->items[2].data(),env->initial.data());Clone(2,3);CommitHook(env->items[3].data(),env->upgraded.data());
 if(env->upgrades!=1||env->rewrittenAtRefresh||!Unchanged())return 9;++cases;
 // Modified source contents cannot transfer the old authenticated lease to a new callback.
 Reset();RequestHook(nullptr,env->initial.data());Put(Address(env->items[0].data())+0x50,env->slot+1u);Clone(0,2);CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->rewrittenAtRefresh||!Unchanged())return 10;++cases;
 // A clone's destruction never invalidates its surviving sibling.
 Reset();RequestHook(nullptr,env->initial.data());Clone(0,1);Clone(0,2);Destroy(0);Destroy(1);CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->upgrades!=1||env->rewrittenAtRefresh!=1||!PositiveAndPreserved())return 11;++cases;
 // Merchant anvil +1: laddered affixes climb one tier before refresh, curse slot/bits and payload stay.
 Reset(false);env->newWeapon=env->oldWeapon+1u;Put(Address(env->upgraded.data())+0x54,env->newWeapon);
 {const U32 ids[3]={8100101u,8760000u,8320410u};memcpy(env->instance.data()+0x20,ids,12);memcpy(env->preimage.data()+8,ids,12);}
 {const U32 ids[3]={8100201u,8760000u,0xffffffffu};memcpy(env->instance.data()+0x48,ids,12);memcpy(env->preimage.data()+DeepSlots,ids,12);}
 Anvil();
 if(Read<U32>(Address(env->instance.data())+0x48)!=8100202u||Read<U32>(Address(env->instance.data())+0x4c)!=8760000u||Read<U32>(Address(env->instance.data())+0x50)!=0xffffffffu)return 15;
 if(env->upgrades!=1||Read<U32>(Address(env->instance.data())+0x20)!=8100102u||Read<U32>(Address(env->instance.data())+0x24)!=8760000u
  ||Read<U32>(Address(env->instance.data())+0x28)!=8320420u||Read<U32>(Address(env->instance.data())+0xc)!=env->newWeapon)return 12;
 for(std::size_t n=0;n<env->preimage.size();++n)if(!(n>=8&&n<20)&&!(n>=DeepSlots&&n<DeepSlots+12)&&env->instance[0x18+n]!=env->preimage[n])return 13;
 ++cases;
 // Affinity/other-family changes are not reinforcement: nothing moves.
 Reset(false);Put(Address(env->upgraded.data())+0x54,env->oldWeapon+100u);
 {const U32 ids[3]={8100101u,8760000u,8320410u};memcpy(env->instance.data()+0x20,ids,12);memcpy(env->preimage.data()+8,ids,12);}
 Anvil();if(env->upgrades!=1||!Unchanged())return 14;++cases;
 printf("TERRAIN_CLONE_REGRESSION_PASS|cases=%u|actual_hooks=1|two_native_clone_edges=1|post_menu_completion=1|write_before_refresh=1|negative_sources_cancel_owner_handle_reuse_and_duplicate_guarded=1|NOT_GAMEPLAY\n",cases);return 0;
#endif
}
}
int CloneRegressionFixtures(){
 using namespace clone_regression;
 const UP savedImage=image;
 auto* memory=VirtualAlloc(nullptr,0x3c16000u,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
 if(!memory){printf("TERRAIN_CLONE_REGRESSION_FAIL|allocation\n");return 70;}
 image=reinterpret_cast<UP>(memory);auto* owner=new Environment;env=owner;
 const int result=Run();if(result)printf("TERRAIN_CLONE_REGRESSION_FAIL|case=%d\n",result);
 active.store(false);selected=nullptr;creating=nullptr;source={};bindings={};env=nullptr;delete owner;
 VirtualFree(memory,0,MEM_RELEASE);image=savedImage;return result?70+result:0;
}
}

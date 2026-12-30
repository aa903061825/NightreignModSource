// Runs the production transaction functions against in-process fake native endpoints.
// This is NOT game evidence, and never loads or executes nightreign.exe.
namespace fixture {
 alignas(16) std::array<U8,0x2000> data{},player{},remote{};
 alignas(16) std::array<U8,0x17520> world{};
 alignas(16) std::array<U8,64> gameData{},menuData{};
 alignas(16) std::array<U8,0x200> menuManager{},menuTask{},menuRecord{},otherMenuRecord{};
 bool foreignMenu{},quotaValue{};unsigned quotaWrites{};UP flagArgs[6]{};
 void __fastcall writeFlag(void* m,const U32* id,bool value,const void* detail,bool a,bool b){++quotaWrites;flagArgs[0]=reinterpret_cast<UP>(m);flagArgs[1]=*id;flagArgs[2]=value;flagArgs[3]=reinterpret_cast<UP>(detail);flagArgs[4]=a;flagArgs[5]=b;if(*id==9194)quotaValue=value;}
 alignas(16) std::array<U8,0x100> itemManager{};
 std::array<int,3> counts{};std::array<int,7> orbs{};
 int debits{},openRequests{},closeRequests{},factoryCalls{},remoteWrites{},debitCalls{};
 bool menuOpened{},result{},accepted{true},nested{true},effectApplied{true},debitSuppressed{};
 int passiveCalls{};
 std::vector<U32> ownedTierEffects;
 std::array<std::array<U8,0x100>,3> simulatedRewardNodes{};
 bool __fastcall hasEffect(void*,int effect){return effectApplied&&(effect==Forge||effect==Energy||std::find(ownedTierEffects.begin(),ownedTierEffects.end(),static_cast<U32>(effect))!=ownedTierEffects.end());}
 UP __fastcall applyEffect(void* who,int effect,bool){++passiveCalls;if(who!=player.data())++remoteWrites;return static_cast<UP>(effect);}
 U32 dataId(U32 packed){return packed&0x0FFFFFFFu;}
 int& quantity(U32 id){if(id==Stone)return counts[0];if(id==Forge)return counts[1];return counts[2];}
 UP __fastcall list(void* inventory){return reinterpret_cast<UP>(inventory);}
 int __fastcall count(void*,const U32* id){return quantity(dataId(*id));}
 void __fastcall delta(int category,int id,int amount){++debitCalls;if(static_cast<U32>(category)!=0x40000000u||amount!=-1||quantity(id)<1)std::abort();if(!debitSuppressed){quantity(id)+=amount;++debits;}}
 void __fastcall open(void* state){++openRequests;menuOpened=false;result=false;auto m=static_cast<MenuState*>(state);m->handle[0]=reinterpret_cast<UP>(menuRecord.data());m->handle[1]=0xABC;m->type=44;*reinterpret_cast<UP*>(menuTask.data()+0x180)=0xABC;}
 bool __fastcall status(void*,int kind){*reinterpret_cast<UP*>(menuTask.data()+0x100)=menuOpened?reinterpret_cast<UP>(foreignMenu?otherMenuRecord.data():menuRecord.data()):0;return (kind==44||kind==-1)&&menuOpened;}
 bool __fastcall success(int kind){return kind==8&&result;}
 void __fastcall close(void* state){++closeRequests;menuOpened=false;*static_cast<MenuState*>(state)={};*reinterpret_cast<UP*>(menuTask.data()+0x100)=0;}
 U32 rejectedTrainingLot{};
 bool __fastcall reward(void* manager,void* source,int lot,bool mode,bool a,bool bypass,bool position,const void*){
  ++factoryCalls;if(source!=player.data()||mode||!a||!bypass||position||recipientScope.thread!=static_cast<LONG>(GetCurrentThreadId())||recipientScope.lot!=static_cast<U32>(lot)||recipientScope.recipient!=LocalSlot(reinterpret_cast<UP>(data.data())))std::abort();
  if(accepted && static_cast<U32>(lot)!=rejectedTrainingLot){
   ++orbs[recipientScope.recipient];simulatedRewardNodes={};
   for(unsigned index=0;index<PrivateRewardCount(static_cast<U32>(lot));++index){
    auto& node=simulatedRewardNodes[index];
    std::array<U8,0xC0> packet{};*reinterpret_cast<U32*>(packet.data()+0x58)=2;
    *reinterpret_cast<UP*>(packet.data()+0x60)=Read<UP>(reinterpret_cast<UP>(source)+8);
    *reinterpret_cast<U32*>(packet.data()+0xB8)=static_cast<U32>(lot);
    *reinterpret_cast<std::uint16_t*>(packet.data()+0xAA)=0x4040;
    memcpy(node.data()+0x20,packet.data(),packet.size());
    privateInsert.packet=reinterpret_cast<UP>(packet.data());privateInsert.manager=reinterpret_cast<UP>(manager);privateInsert.thread=static_cast<LONG>(GetCurrentThreadId());
    PrivateRewardGroupHook(manager,node.data(),node.data());
   }
   privateInsert.thread=0;privateInsert.packet=0;privateInsert.manager=0;privateInsert.created=PrivateRewardCount(static_cast<U32>(lot));
  }return accepted && static_cast<U32>(lot)!=rejectedTrainingLot;
 }
 UP __fastcall change(void* inventory,int id,int amount,bool){if(inventory==data.data()+0x1D8)quantity(id)+=amount;else ++remoteWrites;return 1;}
 UP __fastcall add(void* inventory,void* item,int amount,bool a,bool,bool){int id=*static_cast<int*>(item);if(nested)return ChangeHook(inventory,id,amount,a);return change(inventory,id,amount,a);}
 void endpoint(UP rva,UP function){Code c;c.absolute(function);auto p=reinterpret_cast<void*>(imageBase+rva);memcpy(p,c.b.data(),c.b.size());DWORD old;if(!VirtualProtect(p,0x20,PAGE_EXECUTE_READWRITE,&old))std::abort();}
 void reset(U32 role){ownedTierEffects.clear();foreignMenu=false;quotaValue=false;quotaWrites=0;*reinterpret_cast<UP*>(menuTask.data()+0x100)=0;counts={2,0,0};orbs={};debits=openRequests=closeRequests=factoryCalls=remoteWrites=0;menuOpened=result=false;accepted=nested=true;queueHead=queueSize=0;stone={};stoneRequests=0;stoneRequestData=0;stoneRequestPlayer=0;stoneRequestRole=0;stoneRequestAt=0;debitCalls=0;inventoryDepth=0;faulted=false;stoneFaulted=false;passiveChoiceActive=false;passiveCalls=0;effectApplied=true;debitSuppressed=false;installed=true;ready=true;readyData=reinterpret_cast<UP>(data.data());*reinterpret_cast<int*>(data.data()+8)=role;}
 void award(U32 id,int amount=1){AddHook(data.data()+0x1D8,&id,amount,true,true,false);}
}
#include "PrivateRewardTransactionFixtures.inc"
#include "PersonalTierTransactionFixtures.inc"
#include "FiniteTierEligibilityFixtures.inc"
#include "RootPoolGenerationFixtures.inc"
#include "AbilityRootRecoveryFixtures.inc"
#include "ResolveHitRecoveryFixtures.inc"
#include "ResolveHoarahSkillFixtures.inc"
#include "ResolveMohgBloodTradeFixtures.inc"
#include "PrivateRewardGroupingFixtures.inc"
#include "PrivateRewardMenuFixtures.inc"
#include "OnceFixtures.inc"
#include "TalismanPouchFixtures.inc"
#include "UsableItemOverflowFixtures.inc"
// small linked list like the one Walk sees after applying a local SpEffect.
namespace training_reward_test {
alignas(16) std::array<UP,4> state{};
alignas(16) std::array<std::array<UP,8>,4> nodes{};
unsigned used{};
UP __fastcall Add(void* who,int effect,bool) {
    if (who!=fixture::player.data() || used==nodes.size()) return 0;
    auto& node=nodes[used++];
    node[1]=U32(effect); node[7]=state[1]; state[1]=reinterpret_cast<UP>(node.data());
    return state[1];
}
template<class Require> void Check(Require& require,UP d,UP p) {
    namespace tg=training_ground;
    tg::undoPracticeEffect=[](UP actor,U32 effect) noexcept {
        if (actor!=reinterpret_cast<UP>(fixture::player.data()) || !state[1]) return false;
        const auto node=reinterpret_cast<UP*>(state[1]);
        if (node[1]!=effect) return false;
        state[1]=node[7];return true;
    };
    const auto oldHead=Read<UP>(p+0x190),oldOwner=Read<UP>(p+8);
    *reinterpret_cast<UP*>(p+8)=0xFFFFFFFF10C00000ULL;
    *reinterpret_cast<UP*>(p+0x190)=reinterpret_cast<UP>(state.data());
    fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&Add));
    auto ask=[&](U32 id){tg::Request q{};q.kind=tg::KAbilityAdd;q.id=id;return tg::Run(d,p,q,1000);};
    for(U32 slot:{1u,6u}) {
        fixture::reset(slot); used=0;state={};state[2]=p;
        tg::st={};tg::st.inside=true;tg::st.player=p;tg::st.data=d;tg::st.map=lottery::kHubMap;
        require(ask(ReedsFate)==tg::ROk && tg::CountOn(p,ReedsFate)==1 && fixture::factoryCalls==1 && recipientScope.lot==ReedsFateRewardLot,"training_reeds_gives_blade");
        require(ask(ReedsFate)==tg::ROk && fixture::factoryCalls==1 && tg::CountOn(p,ReedsFate)==1,"training_no_second_blade");
        require(ask(TalismanScarab)==tg::ROk && fixture::factoryCalls==3 && recipientScope.lot==89762210u,"training_scarab_gives_pouch_and_choice");
        require(ask(TalismanScarab)==tg::ROk && fixture::factoryCalls==5 && tg::CountOn(p,TalismanScarabSecond)==1,"training_scarab_second");
        require(ask(TalismanScarab)==tg::ROk && fixture::factoryCalls==5 && fixture::orbs[slot]==5 && !fixture::debits && !queueSize,"training_scarab_cap_local_only");
        fixture::reset(slot);used=0;state[1]=0;fixture::accepted=false;
        tg::st.effectN=0;
        require(ask(ReedsFate)==tg::RFailed && fixture::factoryCalls==1 && !queueSize,"training_failed_lot_no_success");
        const auto afterReject=tg::CountOn(p,ReedsFate);
        fixture::accepted=true;
        const auto retry=ask(ReedsFate);
        printf("TRAINING_RETRY|slot=%u|retained=%u|calls=%d|orbs=%d|result=%u\n",slot,afterReject,fixture::factoryCalls,fixture::orbs[slot],unsigned(retry));
        require(!afterReject && retry==tg::ROk && fixture::factoryCalls==2 && fixture::orbs[slot]==1 && tg::CountOn(p,ReedsFate)==1,"training_retry_after_empty_rejection");
        fixture::accepted=false;
        require(ask(TalismanScarab)==tg::RFailed && !tg::CountOn(p,TalismanScarab) && tg::st.effectN==1,"training_no_lost_scarab_tier");
        fixture::accepted=true;
        require(ask(TalismanScarab)==tg::ROk && tg::CountOn(p,TalismanScarab)==1 && !tg::CountOn(p,TalismanScarabSecond) && fixture::orbs[slot]==3,"training_retry_same_tier");
        fixture::reset(slot);used=0;state[1]=0;tg::st.effectN=0;
        fixture::rejectedTrainingLot=89762210u;
        require(ask(TalismanScarab)==tg::RFailed && fixture::orbs[slot]==1 && tg::CountOn(p,TalismanScarab)==1 && tg::st.effectN==1 && !queueSize,"training_keep_partial_pouch_no_replay");
        fixture::rejectedTrainingLot=0;
    }
    fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&fixture::applyEffect));
    *reinterpret_cast<UP*>(p+0x190)=oldHead;
    *reinterpret_cast<UP*>(p+8)=oldOwner;
    tg::undoPracticeEffect=tg::TakeOne;
    tg::st={};tg::listChanged=false;fixture::reset(1);
}
}

unsigned TransactionFixtures() {
 using namespace fixture;
 const auto previousLimit=localSlotLimit.load();localSlotLimit=6;UP previousBase=imageBase;auto memory=VirtualAlloc(nullptr,0x5000000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);if(!memory)std::abort();imageBase=reinterpret_cast<UP>(memory);
 *reinterpret_cast<UP*>(imageBase+0x3C078D0)=reinterpret_cast<UP>(gameData.data());*reinterpret_cast<UP*>(gameData.data()+8)=reinterpret_cast<UP>(data.data());
 *reinterpret_cast<UP*>(imageBase+0x3C0F0A8)=reinterpret_cast<UP>(world.data());*reinterpret_cast<UP*>(world.data()+0x174E8)=reinterpret_cast<UP>(player.data());
 *reinterpret_cast<UP*>(imageBase+0x3C149D8)=reinterpret_cast<UP>(menuManager.data());*reinterpret_cast<UP*>(menuManager.data()+8)=reinterpret_cast<UP>(menuData.data());*reinterpret_cast<UP*>(menuManager.data()+0xA0)=reinterpret_cast<UP>(menuTask.data());
 *reinterpret_cast<UP*>(imageBase+0x3C10B68)=reinterpret_cast<UP>(itemManager.data());
 endpoint(abi::inventoryListRva,reinterpret_cast<UP>(&list));endpoint(abi::inventoryCountRva,reinterpret_cast<UP>(&count));endpoint(abi::itemQuantityChangeRva,reinterpret_cast<UP>(&delta));
 endpoint(abi::menuOpenRva,reinterpret_cast<UP>(&open));endpoint(abi::menuStatusRva,reinterpret_cast<UP>(&status));endpoint(abi::menuSuccessRva,reinterpret_cast<UP>(&success));endpoint(abi::menuCloseRva,reinterpret_cast<UP>(&close));endpoint(abi::rewardFactoryRva,reinterpret_cast<UP>(&reward));
 endpoint(forge_quota_abi::setterRva,reinterpret_cast<UP>(&writeFlag));
 originalAdd=&add;originalChange=&change;unsigned checks=0;unsigned quotaChecks=0;
 endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(&hasEffect));endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&applyEffect));*reinterpret_cast<UP*>(player.data()+0x190)=reinterpret_cast<UP>(player.data());
 auto require=[&](bool condition,const char* label){++checks;if(!condition){printf("TRANSACTION_FAIL|%s|check=%u\n",label,checks);std::abort();}};
 UP d=reinterpret_cast<UP>(data.data()),p=reinterpret_cast<UP>(player.data());
 // Both RF-first observer callbacks and Core-first inline entry use these
 // exact production functions. The native effect endpoint is simulated here.
 const auto previousApply=grant_bridge::original;grant_bridge::original=&applyEffect;
 for(U32 role=1;role<=6;++role)for(bool observer:{false,true})for(bool direct:{false,true})for(bool completed:{false,true}){
  reset(role);ownedTierEffects={8972050};passiveChoiceActive=direct;grant_bridge::depth=0;
  if(observer){const U32 token=BeginNativeAppliedEffect(player.data(),Forge,0);if(completed)applyEffect(player.data(),Forge,false);EndNativeAppliedEffect(player.data(),Forge,0,token,completed?1u:0u);}
  else if(completed){(void)NativeAppliedEffectHook(player.data(),Forge,false);}
  else {const U32 token=BeginNativeAppliedEffect(player.data(),Forge,0);EndNativeAppliedEffect(player.data(),Forge,0,token,0);}
  require(grant_bridge::depth==0,"observer_and_inline_depth_restored");
  require(queueSize==static_cast<unsigned>(completed&&!direct),"observer_inline_commit_equivalent_no_double_direct_choice");
 }
 reset(6);ownedTierEffects={8972050};grant_bridge::depth=0;
 const U32 outer=BeginNativeAppliedEffect(player.data(),Forge,0),inner=BeginNativeAppliedEffect(player.data(),Forge,0);
 EndNativeAppliedEffect(player.data(),Forge,0,inner,1);EndNativeAppliedEffect(player.data(),Forge,0,outer,1);
 require(queueSize==1&&grant_bridge::depth==0,"nested_effect_application_one_commit");
 reset(6);const U32 unowned=BeginNativeAppliedEffect(player.data(),Forge,0);EndNativeAppliedEffect(player.data(),Forge,0,unowned,1);require(queueSize==0,"saved_or_unowned_refresh_not_an_award");
 grant_bridge::original=previousApply;reset(1);

 // Validate the exact accepted Count-only trampoline, including every branch destination.
 const UP legacyStub=imageBase+0x2100000;Code legacy;
 legacy.bytes({0x81,0x7C,0x24,0x48});legacy.u32(PackedStone);legacy.bytes({0x0F,0x84});legacy.u32(static_cast<U32>(imageBase+0x1F1376-(legacyStub+14)));
 legacy.bytes({0x40,0x38,0x71,0x48,0x0F,0x8D});legacy.u32(static_cast<U32>(imageBase+0x1F1376-(legacyStub+24)));legacy.bytes({0xE9});legacy.u32(static_cast<U32>(imageBase+0x1F1344-(legacyStub+29)));
 memcpy(reinterpret_cast<void*>(legacyStub),legacy.b.data(),legacy.b.size());auto acceptedPatch=JumpPatch(imageBase+abi::stoneUseRva,abi::stoneUseBytes.data(),6,legacyStub);memcpy(reinterpret_cast<void*>(acceptedPatch.address),acceptedPatch.after.data(),6);
 std::array<U8,6> saved{};require(ExistingStoneProtection(saved)&&std::equal(saved.begin(),saved.end(),acceptedPatch.after.begin()),"accepted_count_provider_recognized");
 for(auto offset:{7,10,20,25}){auto byte=reinterpret_cast<U8*>(legacyStub+offset);*byte^=1;require(!ExistingStoneProtection(saved),"modified_count_provider_rejected_without_patch");*byte^=1;}
 // Execute the original game's six-byte packed-category decoder in owned test memory.
 const UP decoder=imageBase+0x2200000;memcpy(reinterpret_cast<void*>(decoder),selection_abi::categoryDecodeBytes.data(),6);DWORD dp;VirtualProtect(reinterpret_cast<void*>(decoder),0x1000,PAGE_EXECUTE_READWRITE,&dp);FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(decoder),6);
 auto decode=reinterpret_cast<U32(__fastcall*)(U32)>(decoder);
 require(decode(3)==0&&decode(0x40000000u)==4,"native_machine_decoder_proves_old_goods_argument_wrong");
 for(U32 role=1;role<=6;++role) {
  const auto quotaStart=checks;U32 quota=9194;void* manager=itemManager.data();const void* detail=menuData.data();
  reset(role);writeFlag(manager,&quota,true,detail,true,false);require(quotaValue&&quotaWrites==1,"original_legendary_completion_consumes_volcano_flag");
  reset(role);StoneUseNotification();TickStone(d,role,1000);menuOpened=true;TickStone(d,role,1001);
  require(stone.stage==StoneStage::Open&&stone.menuInstance==reinterpret_cast<UP>(menuRecord.data()),"portable_menu_actual_instance_captured");
  ForgeQuotaFlagHook(manager,&quota,true,detail,true,false);require(!quotaValue&&quotaWrites==0&&counts[0]==2,"portable_completion_does_not_consume_volcano_quota");
  result=true;TickStone(d,role,1002);TickStone(d,role,1003);require(counts[0]==1&&debits==1&&stone.stage==StoneStage::Idle,"quota_isolation_retains_success_only_stone_cost");
  ForgeQuotaFlagHook(manager,&quota,true,detail,true,false);require(quotaValue&&quotaWrites==1,"real_forge_still_consumes_its_one_quota");
  require(flagArgs[0]==reinterpret_cast<UP>(manager)&&flagArgs[1]==9194&&flagArgs[2]==1&&flagArgs[3]==reinterpret_cast<UP>(detail)&&flagArgs[4]==1&&flagArgs[5]==0,"all_six_native_flag_arguments_forwarded");
  reset(role);quotaValue=true;StoneUseNotification();TickStone(d,role,1100);menuOpened=true;TickStone(d,role,1101);ForgeQuotaFlagHook(manager,&quota,true,detail,true,false);
  require(quotaValue&&quotaWrites==0,"portable_stone_never_restores_already_used_real_forge");
  U32 unrelated=12345;ForgeQuotaFlagHook(manager,&unrelated,true,detail,false,true);require(quotaWrites==1&&flagArgs[1]==12345&&flagArgs[4]==0&&flagArgs[5]==1,"unrelated_flag_not_intercepted");
  ForgeQuotaFlagHook(manager,&quota,false,detail,true,false);require(!quotaValue&&quotaWrites==2,"native_quota_reset_passthrough_unchanged");
  for(unsigned mismatch=0;mismatch<7;++mismatch){
   reset(role);StoneUseNotification();TickStone(d,role,1200);menuOpened=true;TickStone(d,role,1201);
   if(mismatch==0)stone.ownerThread=0;if(mismatch==1)stone.owner=reinterpret_cast<UP>(remote.data());if(mismatch==2)stone.role=0;
   if(mismatch==3)foreignMenu=true;if(mismatch==4)stone.ownerPlayer=reinterpret_cast<UP>(remote.data());if(mismatch==5)stoneFaulted=true;if(mismatch==6)menuOpened=false;
   ForgeQuotaFlagHook(manager,&quota,true,detail,true,false);require(quotaValue&&quotaWrites==1,"foreign_or_unowned_completion_uses_original_setter");
  }
  reset(role);menuOpened=true;StoneUseNotification();TickStone(d,role,1300);require(openRequests==0&&debits==0&&stone.stage==StoneStage::Idle,"portable_request_does_not_steal_existing_menu");
  menuOpened=false;TickStone(d,role,1301);require(openRequests==1,"real_stone_request_waits_until_menu_is_available");menuOpened=true;TickStone(d,role,1302);
  foreignMenu=true;result=true;TickStone(d,role,1303);require(debits==0&&closeRequests==0&&stone.stage==StoneStage::Idle,"changed_global_menu_not_closed_or_debited");
  quotaChecks+=checks-quotaStart;

  reset(role);counts[1]=counts[2]=1;TickReward(d,p,role);require(factoryCalls==0&&debits==0,"existing_goods_never_replayed");
  U32 id=Forge;AddHook(remote.data()+0x1D8,&id,1,true,true,false);require(queueSize==0&&factoryCalls==0&&remoteWrites==1,"remote_inventory_not_local_choice");
  // inventory deltas are no longer choices (the token path was removed); only the real pick enqueues.
  reset(role);award(Forge);award(Energy);require(queueSize==0&&counts[1]==1&&counts[2]==1&&factoryCalls==0,"inventory_add_is_not_a_choice");
  reset(role);EnqueuePassive(p,Forge,0x40000000u|Forge,1);TickReward(d,p,role);TickReward(d,p,role);require(orbs[role]==1&&debits==0&&factoryCalls==1&&recipientScope.thread==0,"forge_one_orb_no_replay_scope_cleared");for(U32 other=1;other<=6;++other)if(other!=role)require(orbs[other]==0,"nonchooser_no_orb");
  reset(role);EnqueuePassive(p,Forge,0x40000000u|Forge,1);accepted=false;TickReward(d,p,role);require(orbs[role]==0&&debits==0&&factoryCalls==1&&recipientScope.thread==0,"factory_rejection_no_award_no_debit");
  reset(role);EnqueuePassive(p,Forge,0x40000000u|Forge,1);*reinterpret_cast<int*>(data.data()+8)=role==6?1:role+1;TickReward(d,p,LocalSlot(d));require(factoryCalls==0&&debits==0,"changed_owner_not_reassigned");
  reset(role);stoneRequests=1;TickStone(d,role,100);require(openRequests==1&&debits==0,"stone_use_no_automatic_debit");TickStone(d,role,30101);require(stone.stage==StoneStage::Idle&&debits==0,"failed_open_no_debit");
  reset(role);stoneRequests=1;TickStone(d,role,100);menuOpened=true;TickStone(d,role,101);menuOpened=false;TickStone(d,role,102);require(stone.stage==StoneStage::Idle&&counts[0]==2&&debits==0,"cancel_no_debit");
  reset(role);stoneRequests=1;TickStone(d,role,100);menuOpened=true;result=true;TickStone(d,role,101);menuOpened=false;TickStone(d,role,102);require(stone.stage==StoneStage::Idle&&debits==0,"stale_success_not_debited");
  reset(role);StoneUseNotification();StoneUseNotification();TickStone(d,role,100);menuOpened=true;TickStone(d,role,101);StoneUseNotification();result=true;TickStone(d,role,102);require(debits==1&&counts[0]==1&&closeRequests==1,"success_one_debit_one_close");TickStone(d,role,103);TickStone(d,role,104);require(debits==1&&openRequests==1&&stoneRequests==0,"duplicate_use_success_no_double_debit");
  StoneUseNotification();TickStone(d,role,200);menuOpened=true;TickStone(d,role,201);result=true;TickStone(d,role,202);TickStone(d,role,203);require(debits==2&&counts[0]==0&&openRequests==2,"second_actual_use_can_succeed_independently");
  StoneUseNotification();TickStone(d,role,300);require(openRequests==2&&debits==2,"empty_stack_no_menu_no_debit");
  reset(role);stoneRequests=1;TickStone(d,role,100);menuOpened=true;TickStone(d,role,101);TickStone(d,role==6?1:role+1,102);require(debits==0&&stone.stage==StoneStage::Idle,"menu_owner_change_no_other_player_debit");
  // Real passive branch shape: applies SpEffect but adds NO ordinary inventory item.
  for(U32 passiveId:{Forge,Energy}){
   reset(role);std::array<U8,0x50> chosen{};*reinterpret_cast<U32*>(chosen.data())=0x40000000u|passiveId;*reinterpret_cast<std::uint16_t*>(chosen.data()+0x48)=1;
   auto returned=PassiveChoiceHook(player.data(),static_cast<int>(passiveId),false,chosen.data());
   require(returned==passiveId&&passiveCalls==1&&counts[1]==0&&counts[2]==0&&queueSize==1,"passive_commit_preserves_callee_without_inventory_delta");
   TickReward(d,p,role);TickReward(d,p,role);require(orbs[role]==1&&debits==0&&factoryCalls==1,"passive_choice_exactly_one_local_orb_no_fake_token_debit");
   reset(role);effectApplied=false;PassiveChoiceHook(player.data(),static_cast<int>(passiveId),false,chosen.data());TickReward(d,p,role);require(queueSize==1&&factoryCalls==0,"pending_effect_waits_without_award");effectApplied=true;TickReward(d,p,role);TickReward(d,p,role);require(factoryCalls==1&&orbs[role]==1,"deferred_effect_commit_exactly_one_award");
   reset(role);effectApplied=false;PassiveChoiceHook(player.data(),static_cast<int>(passiveId),false,chosen.data());requests[queueHead].chosenAt=GetTickCount64()-6000;TickReward(d,p,role);require(queueSize==0&&factoryCalls==0,"unapplied_effect_expires_without_award");
   reset(role);PassiveChoiceHook(remote.data(),static_cast<int>(passiveId),false,chosen.data());require(queueSize==0,"remote_passive_not_rewarded_locally");
   reset(role);*reinterpret_cast<U32*>(chosen.data())=0x40000000u|1234;PassiveChoiceHook(player.data(),static_cast<int>(passiveId),false,chosen.data());require(queueSize==0,"different_selected_goods_not_authorized");
   reset(role);TickReward(d,p,role);require(factoryCalls==0,"existing_effect_is_not_a_choice");
  }
  reset(role);StoneUseNotification();TickStone(d,role,400);menuOpened=true;TickStone(d,role,401);debitSuppressed=true;result=true;TickStone(d,role,402);
  require(!stoneFaulted&&!faulted&&stone.stage==StoneStage::DebitPending&&counts[0]==2&&debitCalls==1,"delayed_debit_waits_without_permanent_fault_or_reissue");
  debitSuppressed=false;EnqueuePassive(p,Forge,0x40000000u|Forge,1);TickReward(d,p,role);require(orbs[role]==1,"pending_stone_debit_does_not_block_separate_reward");
  TickStone(d,role,10000);require(debitCalls==1&&stone.stage==StoneStage::DebitPending,"poll_does_not_resubmit_debit");
  counts[0]=1;TickStone(d,role,10001);require(stone.stage==StoneStage::Idle&&!stoneFaulted&&debitCalls==1,"late_inventory_ack_reenables_stone_without_restart");
  StoneUseNotification();TickStone(d,role,11000);menuOpened=true;TickStone(d,role,11001);result=true;TickStone(d,role,11002);TickStone(d,role,11003);
  require(counts[0]==0&&debitCalls==2&&stone.stage==StoneStage::Idle,"subsequent_use_after_delayed_ack_consumes_once");

 }
 // A completion callback can precede the next poll, and its native flag can already be reset.
 for(U32 role=1;role<=6;++role){
  reset(role);StoneUseNotification();TickStone(d,role,1000);menuOpened=true;result=true;TickStone(d,role,1001);
  require(!stone.sawFalse&&stone.stage==StoneStage::Open,"stale_success_not_consumed_without_commit");
  U32 flag=9194;ForgeQuotaFlagHook(menuManager.data(),&flag,true,nullptr,true,false);
  ForgeQuotaFlagHook(menuManager.data(),&flag,true,nullptr,true,false);
  require(stone.completionSeen&&!quotaValue,"exact_completion_latched_without_world_quota");
  result=false;menuOpened=false;TickStone(d,role,1002);TickStone(d,role,1003);
  require(counts[0]==1&&debits==1&&stone.stage==StoneStage::Idle,"transient_success_and_closed_menu_debit_exactly_one");
  reset(role);StoneUseNotification();TickStone(d,role,1100);menuOpened=true;TickStone(d,role,1101);menuOpened=false;TickStone(d,role,1102);
  require(counts[0]==2&&debits==0,"cancel_without_commit_never_debits");
 }
 printf("STONE_COMPLETION_LATCH_PASS|slots=1..6|transient_flag_and_stale_flag|exactly_once|cancel_unchanged\n");
 // New timing cases execute the production notification, completion and debit
 // functions. These are owned-memory endpoint fixtures, NOT network gameplay.
 for(U32 role=1;role<=6;++role){
  U32 flag=9194;
  reset(role);ready=false;StoneUseNotification();require(stoneRequests==1&&stoneRequestData==d&&stoneRequestPlayer==p,"actual_use_survives_temporary_not_ready");ready=true;TickStone(d,role,100);
  menuOpened=true;TickStone(d,role,101);result=true;TickStone(d,role,102);TickStone(d,role,103);require(debitCalls==1&&counts[0]==1,"retained_request_is_one_real_use");
  reset(role);StoneUseNotification();stoneRequestPlayer=p+8;TickStone(d,role,100);require(openRequests==0&&debitCalls==0&&stoneRequests==0,"old_player_pending_request_not_reassigned");
  reset(role);StoneUseNotification();TickStone(d,role,100);TickStone(d,role,8500);require(stone.stage==StoneStage::Opening,"old_eight_second_timeout_no_longer_drops_request");
  menuOpened=true;TickStone(d,role,8501);require(stone.stage==StoneStage::Open,"late_open_ack_accepts_original_token");
  reset(role);StoneUseNotification();TickStone(d,role,100);menuOpened=true;
  ForgeQuotaFlagHook(menuManager.data(),&flag,true,nullptr,true,false);
  require(stone.stage==StoneStage::Opening&&stone.completionSeen&&quotaWrites==0,"completion_before_first_open_poll_latched");
  menuOpened=false;result=false;TickStone(d,role,101);TickStone(d,role,102);require(debitCalls==1&&counts[0]==1&&stone.stage==StoneStage::Idle,"early_completion_then_closed_view_still_commits_once");
  reset(role);StoneUseNotification();TickStone(d,role,100);menuOpened=true;TickStone(d,role,101);
  *reinterpret_cast<UP*>(menuTask.data()+0x180)=0xDEF;
  ForgeQuotaFlagHook(menuManager.data(),&flag,true,nullptr,true,false);
  require(!stone.completionSeen&&quotaWrites==1,"same_pointer_different_native_cookie_is_not_owned");
  TickStone(d,role,102);require(closeRequests==0&&debitCalls==0&&stone.stage==StoneStage::Idle,"foreign_cookie_not_closed_or_charged");
  reset(role);StoneUseNotification();TickStone(d,role,100);menuOpened=true;foreignMenu=true;TickStone(d,role,101);
  require(closeRequests==0&&debitCalls==0&&stone.stage==StoneStage::Idle,"replaced_menu_during_opening_never_closed");
  reset(role);StoneUseNotification();stoneRequestAt=1;menuOpened=true;TickStone(d,role,40000);
  require(stoneRequests==0&&debitCalls==0&&openRequests==0&&closeRequests==0,"blocked_request_expires_without_closing_other_menu");
 }
 printf("STONE_TIMING_REGRESSION_PASS|slots=1..6|temporary_not_ready|opening_completion|exact_cookie|delayed_debit_one_submission|foreign_menu_preserved|NOT_GAMEPLAY\n");

 PrivateRewardTransactionFixtures(require,d,p);
 PrivateRewardGroupingFixtures(require,d,p);
 PrivateRewardMenuFixtures(require,d,p);
 UsableItemOverflowTransactions(require);
 TalismanPouchTransactions(require,d,p);
 training_reward_test::Check(require,d,p);
 PersonalTierTransactionFixtures(require,d,p);
 FiniteTierEligibilityFixtures(require);
 RootPoolGenerationFixtures(require,d,p);
 once_fixture::Run(require,d,p);
 AbilityRootRecoveryFixtures(require,d,p);
 ResolveHitRecoveryFixtures(require,d,p,&resolve_malenia::Tick);
 ResolveHoarahSkillFixtures(require,p);
 ResolveMohgBloodTradeFixtures(require,p);
 PrivateAbilityOriginFixtures(require);
 printf("FORGE_QUOTA_FIXTURES_PASS|checks=%u|slots=1..6|world_quota_preserved_only_for_owned_portable_menu|foreign_menus_untouched|not_live_gameplay\n",quotaChecks);
 ready=false;installed=false;localSlotLimit=previousLimit;imageBase=previousBase;VirtualFree(memory,0,MEM_RELEASE);printf("TRANSACTION_FIXTURES_PASS|checks=%u|roles=1,2,3,4,5,6|fake_native_endpoints_not_gameplay\n",checks);return checks;
}

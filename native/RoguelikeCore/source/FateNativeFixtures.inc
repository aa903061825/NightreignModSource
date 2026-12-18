// Independent fixture endpoints. Production reader, observer, queue, origin
// claim and native machine relay execute unchanged. No game process is used.
namespace fate_fixture {
unsigned fxCalls{},generateCalls{};U32 lastWritten{},predicateFlag{};
U32 __fastcall ReadFlag(void*,U32 flag){return flag?1u:0u;}
UP __fastcall WriteFlag(void* manager,const U32* id,bool enabled,const void* detail,bool a,bool b){lastWritten=*id;return reinterpret_cast<UP>(manager)^reinterpret_cast<UP>(detail)^static_cast<UP>(*id)^static_cast<UP>(enabled)^static_cast<UP>(a)^static_cast<UP>(b);}fate_signals::Position position{0,0,0,1},enemyPosition{1,0,0,1};UP enemyActor{},effectController{},markerNode{};std::array<int,32> appliedEffects{};unsigned appliedCount{},syntheticReceipts{};
void* __fastcall GetPosition(void* actor,fate_signals::Position* out){*out=reinterpret_cast<UP>(actor)==enemyActor?enemyPosition:position;return out;}
UP __fastcall ApplyWithoutCycle(void* actor,int effect,bool){if(appliedCount<appliedEffects.size())appliedEffects[appliedCount++]=effect;if(effect==506||effect==1121)syntheticReceipts+=fate_signals::StockReceived(imageBase,reinterpret_cast<UP>(actor),static_cast<U32>(effect));if(effect==8978009){const UP head=*reinterpret_cast<UP*>(effectController+8);*reinterpret_cast<int*>(markerNode+8)=effect;*reinterpret_cast<UP*>(markerNode+0x38)=head;*reinterpret_cast<UP*>(effectController+8)=markerNode;}return 1;}
void __fastcall Flight(void*,int){++fxCalls;}
UP __fastcall Generate(void* context,int mode,bool allow,void* option,int index){++generateCalls;if(predicateFlag)return RewardEligibilityFlagHook(context,predicateFlag);return reinterpret_cast<UP>(context)^reinterpret_cast<UP>(option)^static_cast<UP>(mode)^static_cast<UP>(allow)^static_cast<UP>(static_cast<U32>(index))^reward_eligibility::recipient;}
template<class T>void Put(UP p,T v){memcpy(reinterpret_cast<void*>(p),&v,sizeof v);}
bool CodeAt(UP where,const U8* bytes,std::size_t size){memcpy(reinterpret_cast<void*>(where),bytes,size);DWORD old{};const UP page=where&~UP(0xFFF);if(!VirtualProtect(reinterpret_cast<void*>(page),0x1000,PAGE_EXECUTE_READ,&old))return false;FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(where),size);return true;}
}
int FateNativeRuntimeFixtures(){
 using namespace fate_signals;using namespace fate_fixture;
 unsigned checks=0;auto require=[&](bool ok,const char* label){++checks;if(!ok){printf("FATE_NATIVE_FIXTURE_FAIL|%s\n",label);return false;}return true;};
 for(int signal:{501,506,1121,8920301,7})for(int fx:{-1,524133})for(int attack:{2,89768600}){
  const unsigned expected=fx==-1&&attack==2?(signal==501||signal==8920301?1u:signal==506||signal==1121?2u:0u):0u;
  if(!require(Kind(attack,fx,.5F,7,signal)==expected,"exact source classifier"))return 1;
 }
 for(unsigned kind=0;kind<4;++kind)for(unsigned bits=0;bits<8;++bits)for(float distance:{0.0F,6.9F,7.1F}){
  const bool alive=(bits&1)!=0,blood=(bits&2)!=0,rot=(bits&4)!=0;
  const bool expected=alive&&distance<=7&&((kind==1&&blood)||(kind==2&&rot));
  if(!require(CanReceive(kind,alive,blood,rot,Position{distance,0,0,1},Position{})==expected,"receiver range owner alive"))return 2;
 }
 State pools{};RegisterPool(pools,1,2,Position{0,0,0,1},1000);
 if(!require(InPool(pools,Position{3.4F,0,0,1},2000)&&!InPool(pools,Position{3.6F,0,0,1},2000)&&!InPool(pools,Position{6.9F,0,0,1},2000)&&!InPool(pools,Position{},31000),"default pool contact radius3.5 and finite lifetime"))return 10;
 RegisterPool(pools,3,4,Position{0,0,0,1},1050);unsigned poolCount=0;for(const auto& x:pools.pools)if(x.until)++poolCount;
 if(!require(poolCount==1,"two visual layers are one contact pool"))return 11;
 State q{};Event event{1,2,3,0x3C000000,2,{0,0,0,1},1000};
 if(!require(Enqueue(q,event)&&!Enqueue(q,event),"same source once"))return 3;event.at=1200;if(!require(Enqueue(q,event),"new source refresh"))return 4;
 if(!require(FreshBody(q,3,4,1000)&&!FreshBody(q,3,4,1100)&&FreshBody(q,3,4,1600),"bullet generation dedup"))return 5;
 auto memory=static_cast<U8*>(VirtualAlloc(nullptr,0x3C20000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!memory)return 6;
 const UP base=reinterpret_cast<UP>(memory),world=base+0x3000000,manager=base+0x3001000,player=base+0x3002000,data=base+0x3004000,modules=base+0x3005000,health=base+0x3006000,controller=base+0x3007000,a=base+0x3008000,b=base+0x3009000,pa=base+0x300A000,pb=base+0x300B000,body=base+0x300C000,param=base+0x300D000,phases=base+0x300E000;
 const UP savedBase=imageBase,savedReadyData=readyData.load();const bool savedReady=ready.load(),savedInstalled=installed.load(),savedFault=faulted.load(),savedEnabled=enabled.load();const auto savedLimit=localSlotLimit.load();const auto savedFlight=originalAbilityFlightFx;
 imageBase=base;ready=true;installed=true;faulted=false;enabled=true;readyData=data;localSlotLimit=6;state={};originalAbilityFlightFx=&Flight;
 Put(base+0x3C0F0A8,world);Put(world+0x174E8,player);Put(base+0x3C078D0,manager);Put(manager+8,data);Put(manager+0x164,U32(0x3C000000));Put(data+8,1);
 Put(player+0x60,base+0x300F000);Put(player+0x1B8,modules);Put(modules,health);Put(health+0x140,100);Put(health+0x144,100);Put(player+0x190,controller);Put(controller+0x10,player);Put(controller+8,a);
 Put(a,pa);Put(a+8,8700002);Put(a+0x38,b);Put(b,pb);Put(b+8,8710002);
 Code pos;pos.absolute(reinterpret_cast<UP>(&fate_fixture::GetPosition));Code generator;generator.absolute(reinterpret_cast<UP>(&Generate));
 bool ok=CodeAt(base+fate_native_abi::positionRva,pos.b.data(),pos.b.size())&&CodeAt(base+selection_abi::hasEffectRva,selection_abi::hasEffectBytes.data(),selection_abi::hasEffectBytes.size())&&CodeAt(base+0x1FE1D0,grant_bridge::mapBytes.data(),grant_bridge::mapBytes.size())&&CodeAt(base+0x56ABB0,generator.b.data(),generator.b.size());
 if(ok){
  Put(body+0x88,phases);Put(phases,1);Put(body+0x90,0);Put(body+0x598,param);Put(body+0x10,Position{1,0,0,1});Put(param,2);Put(param+4,-1);Put(param+0x10,.5F);Put(param+fate_native_abi::radiusOffset,7.0F);Put(param+fate_native_abi::signalOffset,506);
  const unsigned beforeFx=fxCalls;FateFlightFxHook(reinterpret_cast<void*>(body),-1);FateFlightFxHook(reinterpret_cast<void*>(body),-1);
  ok=require(state.size==1&&fxCalls==beforeFx+2,"actual birth hook queues once original twice no hit path");
  const auto oldBody=Read<Position>(body+0x10);FateFlightFxHook(reinterpret_cast<void*>(body),631723);ok=ok&&require(state.size==1&&Read<Position>(body+0x10).x==oldBody.x,"public arrow untouched");
  Put(param,-1);Put(param+0x10,30.0F);FateFlightFxHook(reinterpret_cast<void*>(body),635581);
  ok=ok&&require(InPool(state,Position{4.4F,0,0,1},GetTickCount64())&&!InPool(state,Position{4.6F,0,0,1},GetTickCount64()),"actual observed pool layer registers default contact region");
  unsigned mask=99;ok=ok&&require(SelfAilments(player,mask)&&mask==0,"no active ailment baseline");Put(pa+0x156,std::uint16_t(2));ok=ok&&require(SelfAilments(player,mask)&&mask==1,"self poison actual active state");Put(pb+0x156,std::uint16_t(5));ok=ok&&require(SelfAilments(player,mask)&&mask==3,"self rot actual active state");
  Put(param+0x68,89780001);Put(param+0x10,.4F);
  for(unsigned slot=1;slot<=6&&ok;++slot){
   Put(data+8,static_cast<int>(slot));Put(body+0x10,Position{10,20,30,1});state.pending={player,data,3,0x3C000000,1,{1,2,3,1},1000};state.pendingSlot=slot;state.waiting=true;
   ok=require(ClaimOrigin(body,89780010+static_cast<int>(slot)-1,param,1100),"own pool source claim");const auto p=Read<Position>(body+0x10);ok=ok&&require(p.x==1&&std::fabs(p.y-2.08F)<.0001F&&p.z==3&&p.w==1,"source xyz only world vector preserved");ok=ok&&require(!ClaimOrigin(body,89780010+static_cast<int>(slot)-1,param,1100),"pool claim only once");
   state.waiting=true;state.pending.data++;Put(body+0x10,Position{10,20,30,1});ok=ok&&require(!ClaimOrigin(body,89780010+static_cast<int>(slot)-1,param,1100)&&Read<Position>(body+0x10).x==10,"reconnect stale owner not moved");
  }
  // Execute the exact production machine relay, including original arg5 and RSI.
  auto relay=RecipientGenerationRelay(reinterpret_cast<UP>(&RecipientRewardGenerate));const UP code=base+0x2000000;memcpy(reinterpret_cast<void*>(code+0x100),relay.b.data(),relay.b.size());
  Code entry;entry.bytes({0x56,0x48,0x83,0xEC,0x30,0x48,0x8B,0x74,0x24,0x68,0x8B,0x44,0x24,0x60,0x89,0x44,0x24,0x20,0x48,0xB8});entry.u64(code+0x100);entry.bytes({0xFF,0xD0,0x48,0x83,0xC4,0x30,0x5E,0xC3});ok=ok&&CodeAt(code,entry.b.data(),entry.b.size());
  using RelayFn=UP(__fastcall*)(void*,int,bool,void*,int,UP);auto machine=reinterpret_cast<RelayFn>(code);reward_eligibility::recipient=12345;
  for(unsigned slot=1;slot<=6&&ok;++slot)for(int index:{-1,0,100}){
   const UP owner=player+slot*16,ctx=17,opt=28;const auto expected=ctx^opt^UP(3)^UP(1)^UP(static_cast<U32>(index))^owner;
   const auto got=machine(reinterpret_cast<void*>(ctx),3,true,reinterpret_cast<void*>(opt),index,owner);ok=require(got==expected&&reward_eligibility::recipient==12345,"machine relay stack args actual recipient and TLS restore");
  }
  const auto savedReader=reward_eligibility::originalFlag;reward_eligibility::originalFlag=&ReadFlag;
  // Each slot has a distinct actor/controller/list. The real machine relay
  // enters production generation and then production predicate evaluation.
  for(unsigned slot=1;slot<=6&&ok;++slot){
   const UP actor=base+0x3010000+slot*0x1000,ctl=actor+0x400,node=actor+0x500;
   Put(actor+0x190,ctl);Put(ctl+0x10,actor);Put(ctl+8,node);Put(node+0x38,UP(0));
   for(unsigned i=0;i<reward_eligibility::rules.size();++i)if(reward_eligibility::rules[i].item==8460400){
    predicateFlag=reward_eligibility::firstFlag+i;Put(node+8,8460400);
    ok=ok&&require(machine(nullptr,0,true,nullptr,-1,actor)==0u&&reward_eligibility::recipient==12345,"ItemTable inclusion false excludes owned walking stars for actual recipient");
    Put(node+8,123);ok=ok&&require(machine(nullptr,0,true,nullptr,-1,actor)==1u,"ItemTable inclusion true admits cleared walking stars; other player ownership not borrowed");
   }
  }

  // Execute both real new CALL sites in owned code memory. Their original
  // owner-proof instructions select local PGD, never the parent remote actor.
  const UP localCode=base+0x2100000;
  Code lr;lr.absolute(reinterpret_cast<UP>(&LocalRewardGenerate));
  ok=ok&&CodeAt(localCode,lr.b.data(),lr.b.size());
  for(UP site:{UP(local_eligibility_abi::probeRva),UP(local_eligibility_abi::materializeRva)}){
   // Real call target encoding plus a return; original five ABI args remain.
   auto patch=JumpPatch(base+site,site==local_eligibility_abi::probeRva?local_eligibility_abi::probeBytes.data():local_eligibility_abi::materializeBytes.data(),5,localCode);
   if(!patch.address){ok=false;break;}patch.after[0]=0xE8;
   Code entryLocal;entryLocal.bytes({0x48,0x83,0xEC,0x38,0x8B,0x44,0x24,0x60,0x89,0x44,0x24,0x20});
   const auto offset=entryLocal.b.size(); // Position CALL exactly at its native RVA.
   entryLocal.b.insert(entryLocal.b.end(),patch.after.begin(),patch.after.end());entryLocal.bytes({0x48,0x83,0xC4,0x38,0xC3});
   ok=ok&&CodeAt(base+site-offset,entryLocal.b.data(),entryLocal.b.size());
   auto invoke=reinterpret_cast<reward_eligibility::GenerateFn>(base+site-offset);
   for(unsigned slot=1;slot<=6&&ok;++slot){
    const UP actor=base+0x3020000+slot*0x1000,ctl=actor+0x400,node=actor+0x500;
    Put(data+8,static_cast<int>(slot));Put(world+0x174E8,actor);Put(actor+0x190,ctl);Put(ctl+0x10,actor);Put(ctl+8,node);Put(node+0x38,UP(0));
    for(unsigned i=0;i<reward_eligibility::rules.size()&&ok;++i){
     const auto& rule=reward_eligibility::rules[i];predicateFlag=reward_eligibility::firstFlag+i;
     Put(node+8,rule.ownedEffect);if(rule.item==10040u)Put(data+0xC6,U8(2));reward_eligibility::recipient=player;reward_eligibility::generationLot=123;
     const auto before=generateCalls;
     ok=ok&&require(invoke(nullptr,0,true,nullptr,-1)==0&&generateCalls==before+1,"late_local_paths_exclude_every_owned_single_or_cap");
     ok=ok&&require(reward_eligibility::recipient==player&&reward_eligibility::generationLot==123,"late_local_paths_restore_parent_remote_context");
     Put(node+8,U32(42));Put(data+0xC6,U8(0));
     const int family=personal_tier::Family(rule.item);
     const UP expected=family<0||rule.item==personal_tier::families[static_cast<unsigned>(family)][0]?1u:0u;
     ok=ok&&require(invoke(nullptr,0,true,nullptr,-1)==expected,"unowned_root_allowed_higher_tier_not_offered");
    }
    predicateFlag=0;
    const auto got=invoke(reinterpret_cast<void*>(17),3,true,reinterpret_cast<void*>(28),-1);
    const auto expected=UP(17)^UP(28)^UP(3)^UP(1)^UP(0xFFFFFFFFu)^actor;
    ok=ok&&require(got==expected,"late_local_machine_call_preserves_all_five_arguments");
   }
  }
  Put(world+0x174E8,player);
  // Invoke the new receiver with an actual native-shaped local actor/list and
  // execute production Tick. The fixture deliberately supplies NO cycle effect
  // for the instantaneous stamina pulse: the refresh marker must be explicit.
  Put(data+8,1);Put(pa+0x156,std::uint16_t(0));Put(pb+0x156,std::uint16_t(0));Put(a+8,8700002);Put(a+0x38,b);Put(b+8,8710002);Put(b+0x38,UP(0));Put(controller+8,a);
  enemyActor=base+0x3040000;Put(enemyActor,imageBase+fate_enemy_interop::EnemyVtableRva);Put(enemyActor+0x60,base+0x300F000);
  enemyPosition={1,0,0,1};effectController=controller;markerNode=base+0x3041000;appliedCount=0;appliedEffects={};
  Code apply;apply.absolute(reinterpret_cast<UP>(&ApplyWithoutCycle));ok=ok&&CodeAt(base+selection_abi::effectApplyRva,apply.b.data(),apply.b.size());
  TickFateSignals(player);state={};
  ok=ok&&require(EnemyApplied(base+1,enemyActor,9909441)==0&&state.size==0,"wrong game identity rejected");
  ok=ok&&require(EnemyApplied(base,enemyActor,9915041)==0&&state.size==0,"buildup dose does not notify");
  Put(enemyActor,UP(0));ok=ok&&require(EnemyApplied(base,enemyActor,9909441)==0,"unknown actor not enemy");Put(enemyActor,imageBase+fate_enemy_interop::EnemyVtableRva);
  Put(a+8,42);ok=ok&&require(EnemyApplied(base,enemyActor,9909441)==1&&state.size==0&&state.vicinitySize==1,"unowned Fate excluded while common notification remains eligible");state={};Put(a+8,8700002);
  Put(health+0x140,0);ok=ok&&require(EnemyApplied(base,enemyActor,9909441)==0&&state.size==0,"dead receiver excluded");Put(health+0x140,100);
  enemyPosition.x=7.1F;ok=ok&&require(EnemyApplied(base,enemyActor,9909441)==0&&state.size==0,"original seven metre range retained");enemyPosition.x=1;
  ready=false;ok=ok&&require(EnemyApplied(base,enemyActor,9909441)==0&&state.size==0,"unstable world excluded");ready=true;
  const unsigned invaderStart=checks;
  Put(enemyActor,imageBase+fate_enemy_interop::PlayerVtableRva);
  for(U8 team:{U8(0),U8(1),U8(77),U8(6)})for(U32 effect:{9909431u,9909441u}){
   state={};Put(enemyActor+fate_enemy_interop::OriginalTeamOffset,team);
   const auto result=EnemyApplied(base,enemyActor,effect);
   ok=ok&&require(team==6?(result==1&&state.size==1&&state.vicinitySize==1):(result==0&&state.size==0&&state.vicinitySize==0),"hostile PlayerIns poison rot notify; local allies friendly PlayerIns excluded");
   ok=ok&&require(Read<UP>(enemyActor)==imageBase+fate_enemy_interop::PlayerVtableRva,"notification preserves PlayerIns identity");
  }
  printf("HOSTILE_PLAYER_FATE_RECEIVER_PASS|checks=%u|poison_rot_vicinity_and_Fate|player_allies_friendly_excluded|identity_unchanged|NOT_GAMEPLAY\n",checks-invaderStart);
  state={};Put(enemyActor,imageBase+fate_enemy_interop::EnemyVtableRva);
  ok=ok&&require(EnemyApplied(base,enemyActor,9909441)==1&&state.size==1,"successful enemy rot directly queues source");
  ok=ok&&require(EnemyApplied(base,enemyActor,9909431)==1&&state.size==1&&state.vicinitySize==2,"Fate threshold coalesced but common poison and rot remain separate");
  TickFateSignals(player);
  ok=ok&&require(appliedCount==2&&appliedEffects[0]==8978001&&appliedEffects[1]==8978009&&state.size==0&&ActiveEffect(player,8978009),"actual consumer applies stamina once and explicit persistent marker without cycle");
  TickFateSignals(player);ok=ok&&require(appliedCount==2,"continuous DOT has no update-time replay");
  Put(markerNode+0x68,U32(0x80000001));ok=ok&&require(!ActiveEffect(player,8978009),"inactive retained marker not reported active");
  // Execute the real common queue/consumer and native acknowledgement with no
  // Fate card. Fake Apply captures the stock IDs without inventing buff values.
  Put(controller+8,a);Put(a+8,42);Put(b+8,43);state={};appliedCount=0;syntheticReceipts=0;
  const unsigned commonStart=checks;
  for(U32 signal:{506u,1121u}){
   state={};appliedCount=0;Put(param,2);Put(param+4,-1);Put(param+0x10,.5F);Put(param+fate_native_abi::radiusOffset,7.0F);Put(param+fate_native_abi::signalOffset,int(signal));Put(body+0x10,Position{1,0,0,1});
   const auto before=fxCalls;FateFlightFxHook(reinterpret_cast<void*>(body),-1);FateFlightFxHook(reinterpret_cast<void*>(body),-1);
   ok=ok&&require(state.vicinitySize==1&&state.size==0&&fxCalls==before+2,"native birth queues common source without Fate and forwards original twice");
   const auto nativeAt=state.vicinity[state.vicinityHead].source.at;
   TickVicinity(player,nativeAt+500);ok=ok&&require(appliedCount==1&&appliedEffects[0]==int(signal),"native source fallback delivers its exact poison or rot condition");
   FateFlightFxHook(reinterpret_cast<void*>(body),-1);ok=ok&&require(state.vicinitySize==0,"same live native bullet cannot replay common notification");
  }
  for(U32 effect:{9909431u,9909441u}){
   state={};appliedCount=0;const U32 signal=effect==9909431?506u:1121u;
   ok=ok&&require(EnemyApplied(base,enemyActor,effect)==1&&state.vicinitySize==1&&state.size==0,"common notification independent of Fate ownership");
   ok=ok&&require(EnemyApplied(base,enemyActor,effect)==0&&state.vicinitySize==1,"same source same status deduplicated");
   const auto at=state.vicinity[state.vicinityHead].source.at;
   TickVicinity(player,at+499);ok=ok&&require(appliedCount==0&&state.vicinitySize==1,"natural stock bullet lifetime allowed");
   TickVicinity(player,at+500);ok=ok&&require(appliedCount==1&&appliedEffects[0]==int(signal)&&state.vicinitySize==0,"actual common consumer applies correct stock condition once");
   TickVicinity(player,at+600);ok=ok&&require(appliedCount==1&&syntheticReceipts==0,"no continuous replay and own acknowledgement ignored");
   state={};appliedCount=0;ok=ok&&require(EnemyApplied(base,enemyActor,effect)==1,"next admitted event can refresh");
   ok=ok&&require(StockReceived(base+1,player,signal)==0&&StockReceived(base,enemyActor,signal)==0&&StockReceived(base,player,501)==0,"acknowledgement rejects wrong identity actor and unrelated status");
   ok=ok&&require(StockReceived(base,player,signal)==1,"successful local stock receipt acknowledged");
   TickVicinity(player,state.vicinity[state.vicinityHead].source.at+500);ok=ok&&require(appliedCount==0&&state.vicinitySize==0,"naturally delivered stock notification never repeated");
   state={};appliedCount=0;ok=ok&&require(StockReceived(base,player,signal)==1&&EnemyApplied(base,enemyActor,effect)==1,"receipt before admission is retained");
   TickVicinity(player,state.vicinity[state.vicinityHead].source.at+500);ok=ok&&require(appliedCount==0,"same moment natural notification before callback not repeated");
  }
  state={};appliedCount=0;ok=ok&&require(EnemyApplied(base,enemyActor,9909431)==1&&EnemyApplied(base,enemyActor,9909441)==1,"poison and rot share position without losing either stock signal");
  auto at=state.vicinity[0].source.at;TickVicinity(player,at+501);TickVicinity(player,at+502);
  ok=ok&&require(appliedCount==2&&appliedEffects[0]==506&&appliedEffects[1]==1121&&syntheticReceipts==0,"synthetic poison does not suppress simultaneous rot");
  state={};appliedCount=0;EnemyApplied(base,enemyActor,9909431);at=state.vicinity[0].source.at;position.x=9;
  TickVicinity(player,at+500);ok=ok&&require(appliedCount==0&&state.vicinitySize==0,"receiver leaving range before fallback excluded");position.x=0;
  state={};EnemyApplied(base,enemyActor,9909441);at=state.vicinity[0].source.at;Put(health+0x140,0);
  TickVicinity(player,at+500);ok=ok&&require(appliedCount==0,"dead receiver cannot receive pending notification");Put(health+0x140,100);
  state={};EnemyApplied(base,enemyActor,9909441);at=state.vicinity[0].source.at;Put(manager+0x164,U32(0x3D000000));
  TickVicinity(player,at+500);ok=ok&&require(appliedCount==0,"map change discards pending notification");Put(manager+0x164,U32(0x3C000000));
  state={};EnemyApplied(base,enemyActor,9909441);at=state.vicinity[0].source.at;readyData=data+16;
  TickVicinity(player,at+500);ok=ok&&require(appliedCount==0,"reconnect data identity discards pending notification");readyData=data;
  state={};EnemyApplied(base,enemyActor,9909441);at=state.vicinity[0].source.at;
  TickVicinity(player,at+2001);ok=ok&&require(appliedCount==0,"expired queue cannot replay stale proc");
  printf("AILMENT_VICINITY_RECEIVER_PASS|checks=%u|production_admission_queue_tick_receipt|stock506_1121|unowned_Fate|natural_and_synthetic_dedup|map_death_reconnect_range|NOT_GAMEPLAY\n",checks-commonStart);
  Put(controller+8,a);enemyActor=effectController=markerNode=0;state={};
  printf("FATE_ENEMY_ADMISSION_RECEIVER_PASS|checks=12|source_actor_and_owner_range_guard|production_queue_and_Tick|no_cycle_required|no_continuous_refresh|NOT_GAMEPLAY\n");
  printf("LOCAL_ELIGIBILITY_MACHINE_PASS|native_callsites=2|rules=%zu|slots=1..6|owned_unowned|parent_remote_TLS_restored|NOT_GAMEPLAY\n",reward_eligibility::rules.size());
  predicateFlag=0;reward_eligibility::originalFlag=savedReader;
 }
 imageBase=savedBase;readyData=savedReadyData;ready=savedReady;installed=savedInstalled;faulted=savedFault;enabled=savedEnabled;localSlotLimit=savedLimit;originalAbilityFlightFx=savedFlight;state={};reward_eligibility::recipient=0;VirtualFree(memory,0,MEM_RELEASE);
 if(!ok)return 7;
 for(unsigned i=0;i<reward_eligibility::rules.size();++i)for(unsigned bits=0;bits<8;++bits){
  const auto& r=reward_eligibility::rules[i];if(personal_tier::Family(r.item)>=0)continue;const bool valid=(bits&1)!=0,owned=(bits&2)!=0,prerequisite=(bits&4)!=0;const bool expected=(!r.originalFlag||prerequisite)&&!(valid&&owned);
  if(!require(reward_eligibility::Evaluate(reward_eligibility::firstFlag+i,valid,[&](U32 id){return owned&&id==r.ownedEffect;},[&](U32 id){return prerequisite&&id==r.originalFlag;})==expected,"original prerequisites plus correct recipient only"))return 8;
 }
 if(!require(reward_eligibility::Evaluate(99,false,[](U32){return true;},[](U32 flag){return flag==99;}),"unrelated flags passthrough"))return 9;
 const auto oldSetter=reward_eligibility::originalSetter;const auto oldReader=reward_eligibility::originalFlag;reward_eligibility::originalSetter=&WriteFlag;reward_eligibility::originalFlag=&ReadFlag;
 for(unsigned i=0;i<reward_eligibility::rules.size();++i){
  const U32 flag=reward_eligibility::firstFlag+i;const U32 before=flag;const UP value=RewardAcquisitionFlagHook(reinterpret_cast<void*>(17),&flag,true,reinterpret_cast<void*>(28),true,false);
  if(!require(lastWritten==reward_eligibility::rules[i].originalFlag&&flag==before&&value==(UP(17)^UP(28)^UP(lastWritten)),"virtual flags never stored original six arguments forwarded"))return 12;
  const U32 item=reward_eligibility::rules[i].item;const int family=personal_tier::Family(item);
  const U32 expected=family<0||item==personal_tier::families[static_cast<unsigned>(family)][0]?1u:0u;
  if(!require(RewardEligibilityFlagHook(nullptr,flag)==expected,"unknown recipient root_only_original_prerequisites"))return 13;
 }
 reward_eligibility::originalSetter=oldSetter;reward_eligibility::originalFlag=oldReader;
 printf("FATE_NATIVE_RUNTIME_PASS|checks=%u|actual_source_hook_fake_native_endpoints|source_xyz_local1..6|no_recipient_collision|self_active_state|actual_machine_recipient_relay|existing_prerequisites|NO_GAMEPLAY\n",checks);return 0;
}

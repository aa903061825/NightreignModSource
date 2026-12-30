// Executes production gates and the pinned NRSC's extracted branch/remap machine code.
// Owned test memory only. This is NOT a live multiplayer or rendering test.
unsigned SixPlayerRewardFixtures() {
 auto raw=static_cast<U8*>(VirtualAlloc(nullptr,0x8000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!raw)std::abort();
 const UP base=reinterpret_cast<UP>(raw);unsigned checks=0;
 auto require=[&](bool ok,const char* name){++checks;if(!ok){printf("SIXPLAYER_FIXTURE_FAIL|%s|check=%u\n",name,checks);std::abort();}};
 auto prefix=[](){Code c;c.bytes({0x56,0x57,0x89,0xD6,0x4C,0x89,0xC7,0x48,0x89,0xC8,0x49,0xBA});c.u64(0x1122334455667788);c.bytes({0x49,0xBB});c.u64(0x8877665544332211);return c;};
 auto ending=[](bool accepted){Code c;c.bytes({0x4D,0x89,0x11,0x4D,0x89,0x59,0x08,0xB8});c.u32(accepted?1u:0u);c.bytes({0x5F,0x5E,0xC3});return c;};
 const auto yes=ending(true),no=ending(false);memcpy(raw+0x800,yes.b.data(),yes.b.size());memcpy(raw+0x840,no.b.data(),no.b.size());
 auto wrapper=prefix();const auto scoped=ScopedClientRewardGate(base+0x800,base+0x840,{base+0x6000,base+0x6010,base+0x6080});wrapper.b.insert(wrapper.b.end(),scoped.b.begin(),scoped.b.end());memcpy(raw,wrapper.b.data(),wrapper.b.size());
 auto original=prefix();const UP originalGate=base+0x1000+original.b.size();memcpy(raw+0x1000,original.b.data(),original.b.size());
 memcpy(reinterpret_cast<void*>(originalGate),six_abi::gateBytes.data(),six_abi::gateBytes.size());
 // All relative branches below retain their real displacement from NRSC.
 memcpy(reinterpret_cast<void*>(originalGate+0x20),yes.b.data(),yes.b.size());memcpy(reinterpret_cast<void*>(originalGate+0xC8),no.b.data(),no.b.size());
 Code mapEntry;mapEntry.bytes({0x53,0x41,0x56,0x48,0x83,0xEC,0x28,0x41,0x89,0xCE,0x49,0x89,0xD1});
 const UP mapCode=base+0x2000+mapEntry.b.size();memcpy(raw+0x2000,mapEntry.b.data(),mapEntry.b.size());memcpy(reinterpret_cast<void*>(mapCode),six_abi::remapBytes.data(),six_abi::remapBytes.size());
 memcpy(raw+0x2E00,six_abi::moduloBytes.data(),six_abi::moduloBytes.size());
 Code mapReturn;mapReturn.bytes({0x49,0x89,0x19,0x4D,0x89,0x71,0x08,0x48,0x83,0xC4,0x28,0x41,0x5E,0x5B,0xC3});memcpy(raw+0x2800,mapReturn.b.data(),mapReturn.b.size());
 *reinterpret_cast<UP*>(raw+0x5010)=base+0x2800;
 for(const auto& f:six_abi::remapFixups){UP target{};switch(f.target){case 0x17C360:target=base+0x5000;break;case 0x183018:target=base+0x5008;break;case 0x182FC0:target=base+0x5010;break;case 0x7D95B:target=base+0x2E00;break;default:std::abort();}
  const auto delta=static_cast<std::int32_t>(target-(mapCode+f.end));memcpy(reinterpret_cast<void*>(mapCode+f.offset),&delta,4);}
 DWORD old;if(!VirtualProtect(raw,0x3000,PAGE_EXECUTE_READ,&old))std::abort();FlushInstructionCache(GetCurrentProcess(),raw,0x3000);
 using GateFn=unsigned(__fastcall*)(U32,U32,UP,UP*);const auto repaired=reinterpret_cast<GateFn>(base),native=reinterpret_cast<GateFn>(base+0x1000);
 const UP player=0x123456789ABCu;const U32 lots[]={6999580,6999630,6999700,6999710,89762200,89762210,6200000,6210000,12345,0xFFFFFFFFu};
 for(U32 flags=0;flags<64;++flags)for(U32 role=0;role<8;++role)for(U32 lot:lots)for(unsigned mismatch=0;mismatch<7;++mismatch){
  UP baselineRegs[2]{},afterRegs[2]{};const bool baseline=native(flags,lot,player,baselineRegs)!=0;
  require(baseline==(lot!=0xFFFFFFFFu&&(!(flags&1)||(flags&4))),"extracted_original_guard_truth_table");
  recipientScope.thread=static_cast<LONG>(GetCurrentThreadId());recipientScope.player=player;recipientScope.lot=lot;recipientScope.recipient=role;recipientScope.clientPermit=1;recipientScope.clientEntered=0;recipientScope.lotAuthorized=AuthorizedClientRewardLot(lot)?1u:0u;
  if(mismatch==1)recipientScope.thread=0;if(mismatch==2)++recipientScope.player;if(mismatch==3)++recipientScope.lot;if(mismatch==4)recipientScope.clientPermit=0;if(mismatch==5)recipientScope.clientPermit=2;if(mismatch==6)recipientScope.lotAuthorized=0;
  const bool exact=mismatch==0&&role>=1&&role<=6&&IsLocalRewardLot(lot);
  // 0x20 (in an expedition) passes like 0x4: a title-path rejoin has 0x29 all run.
  const bool online=(flags&1)!=0,session=(flags&0x24)!=0;const bool normal=lot!=0xFFFFFFFFu&&(!online||session);
  const bool permitted=online&&!session&&exact;
  const bool got=repaired(flags,lot,player,afterRegs)!=0;
  require(got==(normal||permitted),"only_exact_committed_client_request_added");
  require(!baseline||got,"original_accepts_kept");if((flags&0x25)==0x21)require(got==(lot!=0xFFFFFFFFu),"expedition_without_lobby_bit_passes");require(afterRegs[0]==baselineRegs[0]&&afterRegs[1]==baselineRegs[1],"volatile_scratch_registers_preserved");
  require(recipientScope.clientEntered==(permitted?1u:0u),"scoped_path_reported_only_when_used");
  if(permitted){require(recipientScope.clientPermit==0,"one_shot_permission_consumed");require(repaired(flags,lot,player,afterRegs)==0,"second_nested_attempt_not_authorized");}
 }
 // External capability authority is TLS-scoped to exactly one lot, not a
 // permanent catalog whitelist. Preserve every slot and one-shot machine gate.
 for(U32 lot:{6200000u,6210000u,6999700u,6999710u,6999580u,89762200u})for(U32 role=1;role<=6;++role)for(bool authorized:{false,true}){
  eldennr_services::ChoiceRequest request{};request.lot=lot;request.packetLot=lot%100000000u;
  core_services::activeRequest=authorized?&request:nullptr;
  recipientScope.thread=static_cast<LONG>(GetCurrentThreadId());recipientScope.player=player;recipientScope.lot=lot;recipientScope.recipient=role;
  recipientScope.clientPermit=1;recipientScope.clientEntered=0;recipientScope.lotAuthorized=AuthorizedClientRewardLot(lot)?1u:0u;
  UP regs[2]{};const bool got=repaired(1u,lot,player,regs)!=0;
  require(got==(IsLocalRewardLot(lot)||authorized),"external_lot_requires_exact_synchronous_capability");
  require(!core_services::ActiveLot(lot+1),"capability_does_not_authorize_neighbor_lot");
  core_services::activeRequest=nullptr;
  require(!core_services::ActiveLot(lot),"capability_does_not_survive_request");
 }

 // Clients 4..6 skip native kill rewards only while every machine generates and only outside Core's own request.
 {auto& every=*reinterpret_cast<U8*>(raw+0x6000);auto& sessionSlot=*reinterpret_cast<UP*>(raw+0x6010);auto& state=*reinterpret_cast<int*>(raw+0x6040+0xC);
  auto& gdmSlot=*reinterpret_cast<UP*>(raw+0x6080);auto& pgdSlot=*reinterpret_cast<UP*>(raw+0x60C0+8);auto& id=*reinterpret_cast<int*>(raw+0x6100+8);
  unsigned skipped=0;
  for(U32 flags:{0x00u,0x01u,0x04u,0x05u,0x21u,0x25u,0x29u,0x41u,0x61u})for(U8 e:{U8(0),U8(1)})for(int s:{-1,0,3,5,6})for(int g:{0,1,2})for(int who=-1;who<=8;++who)
  for(bool ownRequest:{false,true})for(U32 l:{6999580u,6210000u,12345u,0xFFFFFFFFu}){
   every=e;sessionSlot=s<0?0:base+0x6040;state=s<0?0:s;gdmSlot=g==0?0:base+0x60C0;pgdSlot=g==2?base+0x6100:0;id=who;
   recipientScope.thread=ownRequest?static_cast<LONG>(GetCurrentThreadId()):0;recipientScope.player=player;recipientScope.lot=l;recipientScope.recipient=4;
   recipientScope.clientPermit=0;recipientScope.clientEntered=0;recipientScope.lotAuthorized=0;
   const LONG before=clientDuplicateRewardSkips;UP baselineRegs[2]{},afterRegs[2]{};(void)native(flags,l,player,baselineRegs);
   const bool online=(flags&1)!=0,session=(flags&0x24)!=0;const bool alone=s==0;const bool normal=l!=0xFFFFFFFFu&&(!online||session||alone);   // FB-66202247: 0x41 with an idle session is a solo run
   const bool skip=normal&&online&&!ownRequest&&e&&s>0&&s!=3&&g==2&&who>=4&&who<=6;
   const bool got=repaired(flags,l,player,afterRegs)!=0;
   require(got==(normal&&!skip),"clients_4_to_6_skip_kill_rewards_only");
   require(clientDuplicateRewardSkips-before==(skip?1:0),"skip_counted_once");
   require(afterRegs[0]==baselineRegs[0]&&afterRegs[1]==baselineRegs[1],"skip_path_preserves_scratch");
   require(recipientScope.clientEntered==0,"skip_path_never_enters_private_scope");if(skip)++skipped;}
  require(skipped==5u*2u*3u*3u,"skip_case_count");every=0;sessionSlot=0;gdmSlot=0;pgdSlot=0;}

 // The unmodified NRSC mapping makes source handles distinct for slots 1..6.
 using MapFn=void(__fastcall*)(U32,UP*);const auto map=reinterpret_cast<MapFn>(base+0x2000);
 const UP source=0x1020304050;*reinterpret_cast<UP*>(raw+0x5000)=source;std::array<UP,6> keys{};
 for(U32 count:{0u,6u}){*reinterpret_cast<U32*>(raw+0x5008)=count;for(U32 role=1;role<=6;++role){UP out[2]{};map(role,out);const U32 rem=role%3;const U32 mapped=role<=3?role:(rem?rem:1u)+1u;
   require(out[0]==source+(count?UP(role)*100:0),"actual_nrsc_source_handle_mapping");require(out[1]==(mapped&3),"actual_nrsc_encoded_owner_mapping");if(count)keys[role-1]=out[0];}}
 for(unsigned a=0;a<6;++a)for(unsigned b=a+1;b<6;++b)require(keys[a]!=keys[b],"all_six_source_handles_distinct");
 const auto previousLimit=localSlotLimit.load();alignas(16) std::array<U8,16> data{};
 for(U32 limit:{3u,6u}){localSlotLimit=limit;for(int id=-1;id<=8;++id){*reinterpret_cast<int*>(data.data()+8)=id;const U32 expected=id>=0&&id<=static_cast<int>(limit)?static_cast<U32>(std::max(1,id)):0;require(LocalSlot(reinterpret_cast<UP>(data.data()))==expected,"local_slot_boundaries");}}
 localSlotLimit=previousLimit;recipientScope.thread=0;recipientScope.clientPermit=0;recipientScope.clientEntered=0;VirtualFree(raw,0,MEM_RELEASE);
 printf("SIXPLAYER_SCOPED_REWARD_PASS|checks=%u|slots=1..6|actual_nrsc_guard_and_handle_mapping|one_shot|ordinary_authority_unchanged|clients_4_6_skip_kill_rewards|not_live_gameplay\n",checks);return checks;
}

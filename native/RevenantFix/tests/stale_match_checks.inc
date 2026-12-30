// All providers are local test doubles. No game code is executed.
namespace fixture {
unsigned checks{},leaves{},readies{},starts{},reads{};
bool present{}, alsoReady=true, unreadable{};
int hole=-1, twin=-1, shrink{}; // a torn list: an empty slot, a repeated one, a count that moves
constexpr uint64_t a=0x18600003ed63e51,b=0x18600003b0cc20f,me=0x11000013d0a0cf1,owner=0x11000010b4db073;
alignas(8) uint8_t s[0x800], t[0xa0], r[0x90], nr[0x200], scan[0x90], ctrl[0x120], ctx[0xb0],
  mm[8],vt[0x120],mgr[0x900],net[0xb00],world[0x17500],actor[0x80],map[0x40],
  loader[0x40],loading[0x180],facade[8],party[0x80],cv[0x58],rows[0x1e0];
P registry[]={P(mgr)};
void Expect(bool ok,const char* key) {
  ++checks;
  if (!ok) { std::fprintf(stderr,"STALE_MATCH_FAIL %s\n",key); std::abort(); }
}
template<class T> void Put(P ptr,size_t offset,T value) {
  std::memcpy(reinterpret_cast<void*>(ptr+offset),&value,sizeof(value));
}
void Map(P rva) {
  auto page=reinterpret_cast<void*>(g_game_base+(rva&~P(4095)));
  Expect(VirtualAlloc(page,4096,MEM_COMMIT,PAGE_EXECUTE_READWRITE)==page,"map");
}
int __fastcall Count(void*,uint64_t room) {
  if (room!=b || unreadable) return 0;
  if (shrink && --shrink==0) return 2;
  return (present || hole>=0 || twin>=0) ? 2 : 1;
}
void __fastcall Member(void*,uint64_t* out,uint64_t,int index) {
  *out=index==hole ? 0 : index==twin ? me : index ? owner : me;
}
void __fastcall Leave(P ss,uint8_t why) {
  Expect(ss==P(s) && why==0 && D(P(t),0)==12,"leave B only");
  ++leaves;
  if (D(ss,12)==4) { s[0x1d]=1; return; }
  Put(ss,12,7u); Put(ss,0x2c,23u);
}
void __fastcall Accept(P req,uint8_t value) {
  Expect(req==P(r),"current ready singleton");
  if (value) ++readies;
}
void __fastcall Start(P req,uint8_t) { Expect(req==P(r),"current submit singleton"); ++starts; }
uint8_t __fastcall All(P) { return uint8_t(alsoReady); }
P __fastcall ResultStub(P out,unsigned n,unsigned value) {
  Put(out,0,n); Put(out,4,value); return out;
}
P __fastcall ReadStub(P,P out) { ++reads; return ResultStub(out,2,0); }
void Once() { round.nextRead=0; AfterUpdate(); }
// Two reads, the second one past absenceMs.
void StepNow() { Once(); if (round.serial && round.absentAt) { round.absentAt-=absenceMs; Once(); } }
void Setup(bool joined=true) {
  Retire("reset");
  std::memset(s,0,sizeof(s)); std::memset(mgr,0,sizeof(mgr));
  leaves=readies=starts=reads=0; present=true; alsoReady=true; unreadable=false; hole=twin=-1; shrink=0;
  Put(g_game_base,kNetModeManagerPtrRva,s); Put(g_game_base,kNativeBTeamSessionStatePtrRva,t);
  Put(g_game_base,request,r); Put(g_game_base,kPartySessionGlobalPtrRva,party);
  Put(g_game_base,kMapFamilyObjectPtrRva,map); Put(g_game_base,kWorldChrManPtrRva,world);
  Put(g_game_base,0x3c17eb0,loader);
  Put(P(world),0x174e8,actor); Put(P(actor),0x38,0x0a000000u); Put(P(map),0x2c,0x0a000000u);
  Put(P(loader),0x10,loading); loading[0x178]=0;
  Put(P(party),0x68,facade); Put(P(facade),0,ctrl); Put(P(ctrl),0,cv);
  Put(P(cv),0x50,g_game_base+0xb4ed30); Put(P(ctrl),0x40,5u); Put(P(ctrl),0x44,bad);
  Put(P(ctrl),0xa8,ctx); ctx[0x89]=0;
  Put(P(t),0,12u); t[0x70]=7; Put(P(t),0x30,rows); Put(P(t),0x38,rows+sizeof(rows));
  Put(P(rows),0x10,owner); Put(P(rows),0x100,me); rows[0xf0+0xe1]=1;
  Put(P(nr),0x120,a); Put(P(nr),0x128,owner); Put(P(nr),8,me); Put(P(scan),0,nr);
  Put(P(mm),0,vt); Put(P(vt),0x88,&Count); Put(P(vt),0x90,&Member);
  PublishNrscLobbySnapshot(a,owner,me,a,scan+0x78,mm);
  Put(P(s),0x60,net); Put(P(net),0x938,registry); Put(P(net),0x940,1u); Put(P(net),0x944,1u);
  Put(P(mgr),0,g_game_base+kNativeSteamLobbyManagerVtableRva);
  Put(P(mgr),0x698,4u); Put(P(mgr),0x69c,2u); Put(P(mgr),0x870,b);
  Put(P(s),12,4u); Put(P(s),0x28,17u);
  StartLog();
  Input in{};
  uint8_t payload[]={0x94,0x13,0x37};
  reading=&in;
  Receive(rows,0x94,payload,sizeof(payload),0xdfe0fd);
  Submitted(0x258506e,b,17,mgr);
  reading=nullptr;
  Arm(false,in);
  Expect(round.serial && round.a==a && round.b==b && round.initiator==owner && round.mid==4,"actual 94 and submit");
  if (joined) { Put(P(s),0x28,0u); Put(P(s),8,4u); Put(P(s),12,6u); }
}
void Cleared() {
  Put(P(s),8,0u); Put(P(s),12,0u); Put(P(s),0x28,0u); Put(P(s),0x2c,0u); s[0x1d]=0;
  StepNow(); StepNow();
}
void Run() {
  g_game_base=P(VirtualAlloc(nullptr,0x7c5d600,MEM_RESERVE,PAGE_NOACCESS));
  Expect(g_game_base!=0,"reserve");
  for (auto& x:sites) { Map(x.rva); Map(x.rva+x.length-1);
    std::memcpy(reinterpret_cast<void*>(g_game_base+x.rva),x.bytes,x.length); }
  for (auto k:{kNetModeManagerPtrRva,kNativeBTeamSessionStatePtrRva,kPartySessionGlobalPtrRva,
      request,kMapFamilyObjectPtrRva,kWorldChrManPtrRva,P(0x3c17eb0)}) Map(k);
  P at{}; int status=-1;
  Put(g_game_base,0xdf1180,uint8_t(0xcc));
  Expect(!Batch(at,status) && at==0xdf1180 && !installed.load() && !originalReady,"mismatch rejects entire batch");
  Put(g_game_base,0xdf1180,uint8_t(0x48));
  Expect(Batch(at,status) && installed.load(),"MinHook batch");
  for (const auto& site:sites) if (site.fn) {
    Expect(*site.trampoline && B(g_game_base,site.rva)==0xe9,"real relay");
    Expect(MH_RemoveHook(reinterpret_cast<void*>(g_game_base+site.rva))==MH_OK,"remove");
  }
  Expect(!Mismatch(),"exact restoration");
  originalReady=Accept; originalSubmit=Start; originalResult=ResultStub; originalReadJob=ReadStub;
  leave=Leave; allReady=All;
  AfterUpdate();
  Setup();
  uint8_t payload=0;
  Packet("tx",P(rows),0x96,&payload,1,0xdfe628);
  Packet("tx",P(rows),0x94,&payload,1,0xdfe5a2);
  Receive(rows,0x96,&payload,1,0xdfe064);
  Ready(P(r),1); StepNow(); Expect(readies==1 && !leaves,"ordinary departure");
  present=false; Removed(4,owner); MemberEvent(b,owner,2); StepNow();
  Expect(!leaves,"loss or menu alone");
  Put(P(ctrl),0x44,14u); Controller(ctrl); Fail("late",0); StepNow();
  Expect(!round.serial && !leaves,"queued hero selection");
  Setup(); present=false; Fail("member_lost_9",0xb4ffb1); StepNow(); StepNow();
  Ready(P(r),1); Cleared();
  Expect(leaves==1 && readies==1,"failure after native handoff and immediate ready");
  for (auto step:{13u,14u,15u,19u,22u,23u}) {
    Setup(); present=false; Fail("lost",0); Put(P(ctrl),0x40,step); StepNow();
    Expect(!round.serial && !leaves,"selection, load, migration or in game");
  }
  Setup(); present=false; Fail("lost",0); loading[0x178]=1; StepNow();
  Expect(!round.serial && !leaves,"loader");
  Setup(); present=false; Fail("lost",0); Put(P(map),0x2c,0x3c000000u); StepNow();
  Expect(!round.serial && !leaves,"field");
  Setup(); Put(P(s),12,7u); Put(P(s),0x2c,3u); StepNow(); Cleared();
  Expect(!leaves && !round.serial,"native end-of-run leave");
  Setup(); present=false; Fail("lost",0); g_bhrc_deferred_reconnect.stage=BhrcDeferredReconnectStage::AwaitingNativeB;
  StepNow(); Expect(!round.serial && !leaves,"reconnect"); g_bhrc_deferred_reconnect={};
  Setup(); present=false; Fail("lost",0); g_bhrc_old_member_handoff.stage=BhrcOldMemberHandoffStage::NativeOwnerSubmitted;
  g_bhrc_old_member_handoff.expedition_lobby_id=b; StepNow();
  Expect(!round.serial && !leaves,"migrated invite / leave guard"); g_bhrc_old_member_handoff={};
  Setup(); present=false; Fail("lost",0); g_bhrc_migrated_master_leave_lease.valid=true;
  g_bhrc_migrated_master_leave_lease.expedition_lobby_id=b; g_bhrc_migrated_master_leave_lease.manager_id=4;
  StepNow(); Expect(!round.serial && !leaves,"migration lease"); g_bhrc_migrated_master_leave_lease={};
  Setup(); present=false; Fail("lost",0); Put(P(t),0,13u); StepNow(); Expect(!round.serial && !leaves,"new A");
  Setup(); present=false; Fail("lost",0); PublishNrscLobbySnapshot(0,0,me); PublishNrscLobbySnapshot(a,owner,me);
  StepNow(); Expect(!round.serial && !leaves,"same A re-entered");
  Setup(); present=false; Fail("lost",0); Put(P(mgr),0x698,5u); Put(P(s),8,5u);
  StepNow(); Expect(!round.serial && !leaves,"same pointer new mid");
  Setup(); present=false; Fail("lost",0); Put(P(mgr),0x870,b+1);
  StepNow(); Expect(!round.serial && !leaves,"same pointer new B");
  Setup(); Put(P(ctrl),0x40,25u); ctx[0x89]=9; Controller(ctrl);
  MemberEvent(b+1,owner,2); StepNow(); Expect(round.failed && !leaves,"host present");
  P key=P(mgr); uint64_t lobby{},local{};
  Expect(Trace(P(s),key,4,lobby,local) && lobby==b && local==me,"pre-authority trace");
  Expect(!Trace(P(s),key,5,lobby,local),"unrelated trace refused");
  present=false; MemberEvent(b,owner,2); Removed(4,owner);
  Put(P(s),12,3u); StepNow(); StepNow();
  Expect(leaves==1 && round.requested,"guest succeeded owner; stale B cleaned exactly once");
  Ready(P(r),1); Submit(P(r),0); Expect(!readies && !starts,"retry held while leaving");
  unsigned result[2]{};
  ReadJob(0,P(result)); Expect(result[0]==1 && !reads,"94 not consumed");
  Cleared(); Expect(readies==1 && starts==1 && !round.serial,"retry resumed once");
  ReadJob(0,P(result)); Expect(result[0]==2 && reads==1,"new invitation released");
  Setup(false); present=false; Fail("lost",0); StepNow(); StepNow();
  Expect(leaves==1 && s[0x1d] && D(P(s),12)==4,"joining uses native deferred leave once");
  Ready(P(r),1); Ready(P(r),0); Cleared(); Expect(!readies,"ready cancellation");
  Setup(false); present=false; Fail("lost",0); s[0x1d]=1; StepNow(); Ready(P(r),1); StepNow();
  Expect(!leaves && !readies,"joining already deferred"); Cleared(); Expect(readies==1,"deferred join retry");
  Setup(false); Fail("lost",0); Put(P(s),0x28,18u); StepNow();
  Expect(!round.serial && !leaves,"new token");
  Setup(); present=false; Fail("lost",0); StepNow(); Expect(leaves==1,"state 6 cleanup");
  Submit(P(r),0); alsoReady=false; Cleared(); Expect(!starts,"unready before resume");
  Setup(); Fail("lost",0); Ready(P(r),1); round.failedAt-=2100; StepNow();
  Expect(readies==1 && !leaves,"owner stayed, no indefinite input hold");
  Setup(); unreadable=true; Fail("lost",0); StepNow(); Expect(!leaves && round.failed,"unknown membership never leaves");
  Ready(P(r),1); unsigned held[2]{}; ReadJob(0,P(held));
  Expect(!readies && held[0]==1 && !reads,"unknown membership holds briefly");
  round.failedAt-=4100; ReadJob(0,P(held)); Expect(held[0]==2 && reads==1,"expired hold releases 94 to native");
  StepNow(); Expect(readies==1 && !leaves && !round.serial,"expired hold releases ready");
  // A torn list, or one read without the initiator, is not a departure.
  Setup(); Fail("lost",0); hole=1; Once(); Expect(!leaves && !round.absentAt,"empty slot is unreadable");
  hole=-1; twin=1; Once(); Expect(!leaves && !round.absentAt,"repeated member is unreadable");
  twin=-1; present=false; shrink=2; Once(); Expect(!leaves && !round.absentAt,"count moved while reading");
  Once(); Expect(!leaves && round.absentAt,"one read without the initiator waits");
  Once(); Expect(!leaves,"a second read right away still waits");
  round.absentAt-=absenceMs; present=true; Once(); Expect(!leaves && !round.absentAt,"initiator back in the list");
  present=false; Once(); Expect(!leaves,"absence starts over");
  round.absentAt-=absenceMs; Once(); Expect(leaves==1,"absence that holds leaves once");
  Setup(); present=false; Fail("lost",0); MemberEvent(b,owner,2); Once(); Expect(leaves==1,"Left and the list agree: at once");
  // Reads slow down once a retry can no longer be held.
  Setup(); Fail("lost",0); Once(); Expect(round.nextRead<=GetTickCount64()+80,"quick at first");
  round.failedAt-=6000; Once(); Expect(round.nextRead>GetTickCount64()+300,"slow later");
  // Only the deferred leave (S+1D) is pending: its input is dropped too.
  Setup(false); present=false; Fail("lost",0); StepNow(); Expect(leaves==1 && s[0x1d] && !D(P(s),0x2c),"deferred leave only");
  Ready(P(r),1); round.failedAt-=25100; Once(); Expect(!round.serial && !readies,"stuck deferred leave drops input");
  Setup(); present=false; Fail("lost",0); StepNow(); Expect(leaves==1,"native leave pending");
  Ready(P(r),1); round.failedAt-=25100; StepNow(); Expect(!round.serial && !readies,"stuck native leave drops input");
  Setup(); Retire("host");
  PublishNrscLobbySnapshot(a,me,me); Put(P(nr),0x128,me); t[0x70]=3;
  Put(P(s),12,1u); Put(P(s),8,0u); Put(P(s),0x24,12u);
  Arm(true,{}); Fail("host_callback",0); s[0x1d]=1; StepNow(); Ready(P(r),1);
  Expect(round.host && !leaves && !readies,"creating host defers to native leave");
  Put(P(s),0x24,0u); Put(P(s),8,4u); Put(P(s),12,3u); s[0x1d]=0;
  StepNow(); Expect(!leaves && round.host,"own B never forced");
  Cleared(); Expect(readies==1,"host ready resumed");
  PublishNrscLobbySnapshot(0,0,me); Arm(true,{}); Ready(P(r),1);
  Expect(!round.serial && !leaves && readies==2,"solo passthrough");
  for (auto site:{0xdfa605,0xdfa63a,0xdfa66d,0xdfa698,0xdf8c25,0xdf8cfa,0xdf8e54,
                 0xdf8f89,0xdfb8cc,0xdfbb43,0xdfbc54}) Expect(Branch(site)!=nullptr,"failure branch");
  Expect(!Branch(0xdf8bec),"success not a failure");
  installed.store(false);
  VirtualFree(reinterpret_cast<void*>(g_game_base),0,MEM_RELEASE); g_game_base=0;
  std::printf("STALE_MATCH_PASS checks=%u hooks=8 offline=1\n",checks);
}
} // namespace fixture
void Test() { fixture::Run(); }

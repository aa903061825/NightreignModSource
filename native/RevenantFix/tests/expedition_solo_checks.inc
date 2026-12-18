// Synthetic memory only. The game and Steam are never loaded.
namespace fixture {
unsigned checks{}, originals{}, steamPolls{};
void Check(bool ok, const char* name) {
  ++checks;
  if (!ok) { std::fprintf(stderr,"RF_SOLO_FAIL %u %s\n",checks,name); std::abort(); }
}
template<class T> void Set(P base, size_t off, T v) {
  std::memcpy(reinterpret_cast<void*>(base+off), &v, sizeof(v));
}
void Page(P rva) {
  const auto addr=reinterpret_cast<void*>(g_game_base+(rva & ~P(4095)));
  Check(VirtualAlloc(addr,4096,MEM_COMMIT,PAGE_EXECUTE_READWRITE)==addr,"synthetic page");
}
void __fastcall Original(P) { ++originals; }
bool __fastcall Branch(P,uint8_t) { ++originals; return false; }
constexpr U local=0x110000100000001, owner=local+1, a=0x186000000000008, b=a+1;
int members=1;
U firstMember=local;
int __fastcall Count(void*,U room) { ++steamPolls; return room==a ? members : -1; }
void __fastcall Member(void*,U* id,U room,int i) { *id=room==a && i==0 ? firstMember : 0; }
alignas(16) uint8_t buf[0x40000]{};
const P addr=reinterpret_cast<P>(buf), ss=addr, w=addr+0x1000, g=addr+0x19000,
  data=g+0x1000, actor=data+0x800, other=actor+0x800, pgd=other+0x800, map=pgd+0x400,
  rows=map+0x100, slots=rows+0x400, provider=slots+0x100, array=provider+0x1000,
  m=array+0x100, master=m+0x1000, ctr=master+0x1000, party=ctr+0x100,
  facade=party+0x100, flow=facade+0x100, loader=flow+0x200, load=loader+0x100,
  flags=load+0x200, head=flags+0x100, node=head+0x100, pool=node+0x100, nr=pool+0x100,
  state=nr+0x100, peers=state+0x200, v=peers+0x100, peer=v+0x100, mm=peer+0x200,
  table=mm+0x100, obj=table+0x100;
U seq{};
void Prepare() {
  Cancel("reset");
  testClock+=20000;
  lastTraffic=lastTitleRequest=0;
  std::memset(buf,0,sizeof(buf));
  Set(g_game_base,kNetModeManagerPtrRva,ss);
  Set(g_game_base,kWorldChrManPtrRva,w);
  Set(g_game_base,kPlayerGameDataManagerGlobalPtrRva,data);
  Set(g_game_base,kGameManPtrRva,g);
  Set(g_game_base,kMapFamilyObjectPtrRva,map);
  Set(g_game_base,kPartySessionGlobalPtrRva,party);
  Set(g_game_base,0x3c17eb0,loader);
  Set(loader,16,load);
  Set(g_game_base,0x3c115a8,flags);
  Set(flags,0x1c,1000u); Set(flags,0x20,125u); Set(flags,0x38,head);
  Set(head,8,node); Set(node,0x20,7u); Set(node,0x28,2u); Set(node,0x30,pool);
  Set(pool,62,uint8_t(8)); // 7500
  Set(w,0x174e8,actor);
  Set(w,0x9a50,6u); Set(w,0x9a58,slots); Set(slots,0,actor); Set(slots,0x10,other);
  Set(actor,0,g_game_base+0x2c307f8); Set(other,0,g_game_base+0x2c307f8);
  Set(actor,8,101ull); Set(other,8,102ull);
  Set(actor,0x5a0,pgd); Set(data,8,pgd); Set(pgd,8,1u);
  Set(data,0xd8,0x202u); Set(data,0xdc,0x202u);
  Set(map,0x2c,0x1e001501u);
  Set(party,0x68,facade); Set(facade,0,ctr);
  Set(ctr,0,g_game_base+0x2c76a48); Set(ctr,0x40,23u); Set(ctr,0x44,unknown);
  Set(flow,0,g_game_base+0x2ca1968); Set(flow,0x40,3u); Set(flow,0x44,unknown);
  Set(g_game_base,0x2c76a98,g_game_base+0xb4ed30);
  Set(g_game_base,0x2ca19b8,g_game_base+0xde6ff0);
  Set(ss,8,9u); Set(ss,12,6u); Set(ss,0x10,6u); Set(ss,0xa0,owner);
  Set(ss,0x78,rows); Set(ss,0x80,rows+0x1e0); Set(ss,0x88,rows+0x3c0);
  Set(rows,16,local); Set(rows,0xe1,uint8_t(1));
  Set(rows,0x100,owner); Set(rows,0x1d0,uint8_t(1));
  Set(ss,0x60,provider);
  Set(provider,0x920,g_game_base+0x12000); Set(provider,0x938,array);
  Set(provider,0x940,6u); Set(provider,0x944,2u); Set(array,0,master); Set(array,8,m);
  Set(m,0,g_game_base+kNativeSteamLobbyManagerVtableRva);
  Set(m,0x698,9u); Set(m,0x69c,2u); Set(m,0x870,b);
  Set(master,0,g_game_base+kNativeSteamLobbyManagerVtableRva);
  Set(master,0x698,8u); Set(master,0x69c,2u); Set(master,0x870,a);
  Set(nr,0,state); Set(nr,8,v); Set(state,8,local); Set(state,0x120,a);
  Set(v,0,peers); Set(v,8,peers+8); Set(peers,0,peer); Set(peer,8,owner);
  Set(mm,0,table); Set(table,0x88,&Count); Set(table,0x90,&Member);
  members=1; firstMember=local;
  g_nrsc_module=reinterpret_cast<HMODULE>(nr);
  g_nrsc_bridge_install_state=2;
  g_bhrc_functional_reconnect_hooks_ready=1;
  g_bhrc_old_member_matching_fence={};
  g_nrsc_steam_control_state={};
  PublishNrscLobbySnapshot(a,owner,local,a,reinterpret_cast<void*>(nr+0x78),reinterpret_cast<void*>(mm));
  PublishNrscExpedition(a,b);
  g_bhrc_native_expedition_authority={true,++seq,testClock,b,a,owner,local,reinterpret_cast<void*>(m),9};
  g_bhrc_native_expedition_authority_candidate={};
  g_bhrc_native_expedition_owner_evidence={};
  g_bhrc_old_member_handoff={}; g_bhrc_expedition_probe={}; g_bhrc_deferred_reconnect={};
  g_bhrc_startup_host_preflight={}; g_bhrc_full_pgd_restore_gate={};
  g_bhrc_host_admission_attempts[0]={}; g_bhrc_quick_match_attempt={};
  g_bhrc_host_blip={}; g_active_nrsc_peer_steam_ids[0]=0;
}
void Tick(unsigned delta=100) {
  testClock+=delta;
  Flow(flow);
  AfterUpdate();
}
void Sweep(unsigned n=32) { for (unsigned i=0;i<n;++i) Tick(); }
void Leave(bool left=true, bool retire=true, bool teardown=true, P caller=0xdf2f2c) {
  void* manager=reinterpret_cast<void*>(m);
  if (left) Left(b,manager,9);
  const U token=BeginClear(ss,caller);
  if (retire) Retired(manager,seq);
  g_bhrc_native_expedition_authority={};
  RetireNrscExpedition(a,b);
  if (teardown) TornDown(manager);
  Set(provider,0x944,1u); Set(array,8,P(0));
  Set(ss,8,0u); Set(ss,12,0u); Set(ss,0x10,0u); Set(ss,0xa0,0ull);
  Set(ss,0x80,rows); Set(slots,0x10,P(0));
  EndClear(token);
}
void Pin() {
  Prepare(); Tick();
  Check(Copy().seq==seq && !active,"valid guest observed");
}
void Ready() {
  Pin(); Leave(); Sweep(31);
  Check(active && OwnNow(obj,0),"stable orphan");
}
void Sites(bool logOnly) {
  g_game_base=reinterpret_cast<P>(VirtualAlloc(nullptr,0x7c5d600,MEM_RESERVE,PAGE_NOACCESS));
  Check(g_game_base!=0,"reserve");
  for (const auto& site:sites) {
    Page(site.rva);
    std::memcpy(reinterpret_cast<void*>(g_game_base+site.rva),site.bytes,site.length);
  }
  for (P rva : {kNetModeManagerPtrRva,kWorldChrManPtrRva,kPlayerGameDataManagerGlobalPtrRva,
       kGameManPtrRva,kMapFamilyObjectPtrRva,kPartySessionGlobalPtrRva,P(0x3c17eb0),P(0x3c115a8),
       P(0x2c76a98),P(0x2ca19b8),P(0x2c24608),P(0x2c24788)}) Page(rva);
  Set(g_game_base,0x2c24608,g_game_base+0x5a4860);
  Set(g_game_base,0x2c24788,g_game_base+0x5a5d00);
  Check(MH_Initialize()==MH_OK,"initialize");
  if (logOnly) {
    for (auto value:{L"1",L"allow_event_override",L"ALLOW_EVENT_OVERRIDE_extra"}) {
      Check(SetEnvironmentVariableW(testVariable,value) && !LocalTest(),"strict local opt-in");
    }
    Check(SetEnvironmentVariableW(testVariable,nullptr) && !LocalTest(),"absent switch");
    P bad{}; int status=-1;
    Check(!InstallMode(false,false,bad,status) && !installed,"shared verification still required");
    Set(g_game_base,0xdf2f27,uint8_t(0));
    Check(!InstallMode(true,false,bad,status) && bad==0xdf2f27 && !installed,"log mode needs type-4 signature");
    Set(g_game_base,0xdf2f27,uint8_t(0xe8));
    Set(g_game_base,0x2c24788,P(0));
    FinishInstall(true,"ready",0,0);
    Check(installed && !testMode && !active,"default log independent of event table");
    Set(g_game_base,0x2c24788,g_game_base+0x5a5d00);
    Check(!Mismatch(),"all site bytes intact");
    for (const auto& site:sites) if (site.hook) {
      Check(!*site.original && MH_RemoveHook(reinterpret_cast<void*>(g_game_base+site.rva))==
          MH_ERROR_NOT_CREATED,"no event hook even in disabled state");
    }
    Check(SetEnvironmentVariableW(testVariable,testValue)!=0,"change after install");
    FinishInstall(true,"ready",0,0);
    Check(!testMode && !Mismatch(),"no hot opt-in");
    SetEnvironmentVariableW(testVariable,nullptr);
    ownCheck=multiCheck=Original;
    ownBranch=multiBranch=Branch;
    return;
  }
  Check(SetEnvironmentVariableW(testVariable,testValue) && LocalTest(),"explicit local opt-in");
  for (const auto& site:sites) {
    Set(g_game_base,site.rva,uint8_t(0));
    P bad{}; int status=-1;
    Check(!Batch(bad,status) && bad==site.rva && !ownCheck,"guard mismatch before batch");
    Set(g_game_base,site.rva,site.bytes[0]);
  }
  Set(g_game_base,0x2c24788,P(0));
  Check(Mismatch()==0x2c24788,"wrong vtable");
  Set(g_game_base,0x2c24788,g_game_base+0x5a5d00);
  FinishInstall(true,"ready",0,0);
  SetEnvironmentVariableW(testVariable,nullptr);
  Check(installed && testMode && !active,"install");
  for (const auto& site:sites) if (site.hook) {
    Check(*site.original && Byte(g_game_base,site.rva)==0xe9,"all hooks");
    Check(MH_RemoveHook(reinterpret_cast<void*>(g_game_base+site.rva))==MH_OK,"remove");
  }
  Check(!Mismatch(),"restored");
  ownCheck=multiCheck=Original;
  ownBranch=multiBranch=Branch;
}
void BoundedWait() {
  // Unverified advisory data must not prevent pinning even before loss.
  Prepare();
  Set(ctr,0x40,0x16u); Set(flow,0x40,6u); Set(party,0x13,uint8_t(1));
  Set(peer,0x128,uint8_t(1)); members=4; g_active_nrsc_peer_steam_ids[0]=owner;
  g_bhrc_old_member_handoff.stage=BhrcOldMemberHandoffStage::WaitingOwnerIdle;
  g_bhrc_old_member_handoff.active_nonce=71;
  g_bhrc_old_member_handoff.held_tick_ms=testClock-kBhrcNativeBOwnerWaitTimeoutMs-1;
  g_bhrc_expedition_probe.stage=BhrcExpeditionProbeStage::HandedOff;
  g_bhrc_deferred_reconnect.stage=BhrcDeferredReconnectStage::AwaitingNativeB;
  g_bhrc_quick_match_attempt.active=true;
  Tick(); Check(Copy().seq==seq,"soft conditions never block guest pin");
  Leave(); g_bhrc_native_expedition_authority.lobby_id=b; Sweep(31);
  const auto start=Copy().softStart;
  Check(!active && start==testClock,"secondary timer starts after hard stability");
  const auto before=Copy();
  for (const char* field:{"quick=22","flow=6","flag13=1","nrscPeers=1","rfPeers=1",
                          "steamMembers=4","handoff=2","probe=11","reconnect=4","quickAttempt=0"})
    Check(std::strstr(before.recent.secondary,field)!=nullptr,field);
  for (unsigned i=0;i<secondaryLimitMs/100-1;++i) {
    Traffic("control_packet");
    members=(i%2) ? 3 : 4;
    if (i==100) Set(flow,0x44,4u);
    if (i==400) Set(peer,0x128,uint8_t(0));
    Tick();
  }
  Check(!active && Copy().softStart==start && Copy().remainingLogged,"one shared deadline");
  Tick(); Check(active && Copy().bypassed && testClock-start==secondaryLimitMs,"bounded release");
  Traffic("lobby_scan"); Tick(); Check(active,"old A traffic cannot reopen wait");
  Set(ss,0x80,rows+0xf0); Tick();
  Check(!active && !Copy().softStart,"stale session row still vetoes");
  Sweep(650); Check(!active,"never bypass a session row");
  Set(ss,0x80,rows); Sweep(31); Check(!active && Copy().softStart>start,"new streak after hard failure");
  Set(ss,0x28,1u); Sweep(650); Check(!active && !Copy().softStart,"join task never times out to solo");
  Set(ss,0x28,0u); Set(slots,16,other); Sweep(650); Check(!active,"remote never times out to solo");
  Set(slots,16,P(0)); Set(ss,0x80,rows+1); Sweep(650); Check(!active,"bad bounds never time out");
  Prepare();
  Set(party,0x68,P(0)); Set(nr,0,g_game_base+0x4000000); Set(flow,0,P(0));
  Tick(); Leave(); Sweep(631); Check(active && Copy().bypassed,"unreadable hints time out");
  Pause("return_probe"); Check(!active && Copy().cleared,"actual return revokes bypass");
  g_bhrc_old_member_handoff.stage=BhrcOldMemberHandoffStage::NativeOwnerSubmitted;
  g_bhrc_old_member_handoff.stage_tick_ms=testClock;
  g_bhrc_old_member_handoff.active_nonce=11;
  Sweep(650); Check(!active && !Copy().softStart,"live handoff longer than grace is hard");
  g_bhrc_old_member_handoff={}; g_bhrc_deferred_reconnect.serial=12;
  g_bhrc_deferred_reconnect.stage=BhrcDeferredReconnectStage::AwaitingNativeB;
  g_bhrc_deferred_reconnect.native_b_wait_started_ms=DWORD(testClock);
  Sweep(40); Check(!active && !Copy().softStart,"real reconnect blocks the timer");
  g_bhrc_deferred_reconnect={};
  g_bhrc_expedition_probe.stage=BhrcExpeditionProbeStage::RequestSent;
  g_bhrc_expedition_probe.request_nonce=5;
  g_bhrc_expedition_probe.armed_ms=DWORD(testClock);
  Sweep(40); Check(!active && !Copy().softStart,"fresh return request");
  g_bhrc_expedition_probe={}; Set(party,0x68,facade); Set(nr,0,state);
  Set(flow,0,g_game_base+0x2ca1968);
  Sweep(31); Check(active,"failed reconnect can resume after settling");
}
void Maps() {
  for (const auto raw:{0x320a1501u,0x33000b34u,0x330a0b33u,0x0c000000u,0x10000000u,0x12000000u}) {
    Prepare(); Set(map,0x2c,raw);
    if (raw==0x0c000000u) {
      Set(pool,62,uint8_t(0)); Set(pool,63,uint8_t(0x40)); // 7505 only
    } else if (raw==0x10000000u || raw==0x12000000u) {
      Set(pool,62,uint8_t(0)); Set(pool,63,uint8_t(0x02)); // 7510 only
    }
    Set(data,0xd9,uint8_t(0)); Set(data,0xdd,uint8_t(0));
    Tick(); Leave(); Sweep(31);
    Check(active && Copy().recent.map==raw,"field/POI/gate/arena without area whitelist");
  }
  Ready(); const U run=Copy().seq;
  Set(load,0x178,uint8_t(1)); Set(g_game_base,kWorldChrManPtrRva,P(0));
  Set(map,0x2c,unknown); Set(pool,62,uint8_t(0)); Tick();
  Check(!active && Copy().seq==run,"loading suspends without discarding run");
  const P w2=addr+0x22000, actor2=other, pgd2=pgd+0x100, map2=map+0x60;
  Set(w2,0x174e8,actor2); Set(w2,0x9a50,6u); Set(w2,0x9a58,slots);
  Set(slots,0,actor2); Set(actor2,0x5a0,pgd2); Set(data,8,pgd2); Set(pgd2,8,1u);
  Set(g_game_base,kWorldChrManPtrRva,w2); Set(g_game_base,kMapFamilyObjectPtrRva,map2);
  Set(map2,0x2c,0x0c000000u); Set(load,0x178,uint8_t(0)); Set(pool,63,uint8_t(0x40));
  Sweep(30); Check(!active,"new world revalidates"); Tick();
  Check(active && Copy().seq==run && Copy().key.world==w2,"new world can resume");
  Set(map2,0x2c,0x10000000u); Set(g,0xb42,uint8_t(1)); Sweep(650);
  Check(!active && Copy().seq==run,"native OwnWorld across warp");
  Set(g,0xb42,uint8_t(0)); Set(data,0xdc,uint8_t(1)); Sweep(650);
  Check(!active && Copy().seq==run,"native singleplayer across warp");
  Set(data,0xdc,uint8_t(2)); Sweep(31); Check(active,"native false requalifies");
  Set(map2,0x2c,0x0a000000u); Set(g_game_base,kWorldChrManPtrRva,P(0)); Tick();
  Check(!active && !Copy().epoch,"roundtable during transition clears proof");
  Set(g_game_base,kWorldChrManPtrRva,w2); Set(map2,0x2c,0x12000000u); Sweep(650);
  Check(!active,"no guest re-use after hub");
  for (uint8_t ended:{uint8_t(8),uint8_t(128)}) {
    Ready(); Set(pool,64,ended); Set(map,0x2c,unknown); Tick();
    Check(!active && !Copy().epoch,"terminal flag takes priority over invalid map");
  }
  Ready(); Set(load,0x178,uint8_t(1)); PublishNrscExpedition(a,b+1); Tick();
  Check(!active && !Copy().epoch,"new B while loading invalidates old eligibility");
  Ready(); TitleRequest(); Tick(); Check(!active && Copy().cleared,"pending title request");
  Cancel("title"); Sweep(650); Check(!active && !Copy().epoch,"actual title clears proof");
}
void CachedPredicates() {
  Ready();
  Set(obj,0x18,uint8_t(0xa2)); Set(obj,0x28,uint8_t(0));
  Set(ss,8,10u);
  const auto reads=sampleReads;
  const auto polls=steamPolls;
  const auto calls=originals;
  for (int i=0;i<1000;++i) {
    Own(obj); Multi(obj);
    if (!OwnNow(obj,0) || !MultiNow(obj,4)) Check(false,"cached result between updates");
  }
  Check(sampleReads==reads && polls==steamPolls && originals==calls && Byte(obj,0x18)==0xa3,
        "four enabled predicates consume only the published bit");
  Tick();
  Check(!active && !Copy().epoch && !OwnNow(obj,0),"next sample revokes");
  const auto disabled=sampleReads;
  Own(obj); Multi(obj);
  Check(!OwnNow(obj,0) && !MultiNow(obj,4) && originals==calls+5 &&
      sampleReads==disabled && polls==steamPolls,"inactive original calls only");
}
void FastPath() {
  Prepare();
  testClock=0; // Include the normal Flow timestamp in this offline estimate.
  LARGE_INTEGER frequency{}, begin{}, end{};
  QueryPerformanceFrequency(&frequency);
  constexpr unsigned frames=500000;
  for (const unsigned role:{0u,3u}) {
    Set(ss,12,role);
    const auto read=sampleReads, copies=proofCopies, states=progressReads;
    const auto polls=steamPolls;
    QueryPerformanceCounter(&begin);
    for (unsigned i=0;i<frames;++i) { Flow(flow); AfterUpdate(); }
    QueryPerformanceCounter(&end);
    Check(!pinned && !active && read==sampleReads && copies==proofCopies &&
        states==progressReads && polls==steamPolls,"no heavy reads or copies for solo/host");
    std::printf("RF_SOLO_COST role=%u frames=%u flow_and_update_ns=%.2f samples=0 copies=0 steam=0\n",
        role,frames,1e9*double(end.QuadPart-begin.QuadPart)/double(frequency.QuadPart)/frames);
  }
  Pin();
  const auto read=sampleReads, copies=proofCopies;
  const auto polls=steamPolls;
  Sweep(128);
  Check(pinned && read==sampleReads && copies==proofCopies && polls==steamPolls,
      "no repeated roster/registry scans while connected");
  Set(pool,64,uint8_t(128)); Tick();
  Check(!pinned,"terminal while connected");
  Pin(); Set(map,0x2c,0x0a000000u); Tick();
  Check(!pinned,"hub while connected");
  Pin(); Set(ss,12,3u); Tick();
  Check(!pinned,"successful host migration");
}

// Run identical 100 ms samples in two separate CTest processes. Compare
// publication, original calls and real log timestamps, including minute edges.
void Timeline(bool logOnly) {
  testClock=100000;
  const auto before=progressReads;
  Pin(); Leave();
  Set(pool,62,uint8_t(10)); // 7500 + 7502
  Sweep(30);
  Check(!Copy().eligible && !active && progressReads==before,"no early stable edge");
  Tick();
  Check(testClock==123200 && Copy().eligible && active.load()==!logOnly &&
        progressReads==before+1,"stable at 3000 ms");
  if (logOnly) {
    const auto calls=originals;
    for (unsigned i=0;i<=5;++i) {
      Set(obj,0x18,uint8_t(0xa2)); Set(obj,0x28,uint8_t(i));
      Own(obj); Multi(obj);
      Check(Byte(obj,0x18)==0xa2 && !OwnNow(obj,uint8_t(i)) && !MultiNow(obj,uint8_t(i)),
          "would_on preserves both condition bits and original branches");
    }
    Check(originals==calls+24 && !Mismatch(),"four original functions only");
  } else {
    Check(OwnNow(obj,0) && MultiNow(obj,4),"test mode actually overrides");
  }
  Sweep(599);
  Check(progressReads==before+1,"no extra snapshot before minute");
  Set(pool,62,uint8_t(9)); Set(pool,63,uint8_t(0x48));
  Set(pool,65,uint8_t(0x80)); Set(pool,74,uint8_t(2));
  Tick();
  Check(testClock==183200 && progressReads==before+2,"first minute");
  Sweep(599);
  Check(progressReads==before+2,"no repeated periodic log");
  Set(pool,63,uint8_t(0x10)); Set(pool,65,uint8_t(0)); Set(pool,74,uint8_t(0));
  Tick();
  Check(testClock==243200 && progressReads==before+3,"second minute");
  Set(g,0xb42,uint8_t(1)); Set(load,0x178,uint8_t(1));
  Set(g_game_base,kWorldChrManPtrRva,P(0)); // Native returns before loading.
  Tick();
  Check(testClock==243300 && !Copy().eligible && !active && progressReads==before+4,
        "early return captures fresh exit state");
  testClock=300000;
  Pin(); Leave(); members=4;
  Set(node,0x28,1u); Set(node,0x30,1u); Set(flags,0x20,128u); Set(flags,0x28,pool-128);
  Set(pool,62,uint8_t(11)); Set(pool,74,uint8_t(2));
  Sweep(630);
  Check(!Copy().eligible && !active && progressReads==before+4,"no early soft edge");
  Tick();
  Check(testClock==383200 && Copy().eligible && Copy().bypassed && active.load()==!logOnly &&
        progressReads==before+5,"soft timeout at 63000 ms");
  Set(map,0x2c,0x12000000u); Set(data,0xdc,uint8_t(1)); Set(pool,65,uint8_t(0x80));
  testClock+=35;
  Cancel("title"); Cancel("title");
  Check(!active && !Copy().eligible && progressReads==before+6,"single title exit between frames");
  Set(node,0x30,0xffffffffu);
  Check(ProgressFlags().f7598==-1,"unreadable flags are not clear");
}
void Run(bool logOnly) {
  Sites(logOnly);
  Timeline(logOnly);
  if (logOnly) {
    FastPath();
    std::printf("RF_SOLO_LOG_PASS checks=%u\n",checks);
    return;
  }
  Prepare();
  Own(obj); Multi(obj);
  Check(!OwnNow(obj,0) && !MultiNow(obj,4) && originals==4,"inactive passthrough");
  Leave(); Sweep(); Check(!active,"no guest history");
  for (unsigned mode : {0u,1u,2u,3u,4u,5u,6u,7u}) {
    Prepare();
    switch(mode) {
      case 0: Set(ss,12,3u); break;
      case 1: Set(data,0xdc,0x101u); break;
      case 2: Set(rows,0xe1,uint8_t(0)); break;
      case 3: Set(ss,0x80,rows+0xf0); break;
      case 4: Set(map,0x2c,0x0a000000u); break;
      case 5: Set(m,0x698,7u); break;
      case 6: Set(pool,62,uint8_t(0)); break;
      case 7: g_bhrc_native_expedition_authority.valid=false; break;
    }
    Tick(); Check(!Copy().epoch,"no guest proof"); Leave(); Sweep(); Check(!active,"ineligible history");
  }
  Pin(); Sweep(); Check(!active,"guest stays guest");
  ExplicitLeave(m); Leave(); Sweep(); Check(!active,"requested leave");
  Pin(); Leave(true,true,true,0xdf2ea4); Sweep(); Check(!active,"task return");
  Pin(); Leave(false); Left(b,reinterpret_cast<void*>(m),8); Sweep(); Check(!active,"wrong leave id");
  Pin(); Leave(true,false); Sweep(); Check(!active,"no retirement");
  Pin(); Leave(true,true,false); Sweep(); Check(!active,"teardown not returned");
  Pin(); Leave(); Set(ss,0x80,rows+1); Sweep(); Check(!active,"bad bounds while pending");
  Set(ss,0x80,rows); Sweep(30); Check(!active,"new streak"); Tick(); Check(active,"clean after pending");
  Pin(); Leave(); Set(provider,0x944,0u); Set(state,0x120,0ull);
  PublishNrscLobbySnapshot(0,0,local); Sweep(); Check(active,"confirmed A gone");
  Pin(); Leave(); Set(g,0xb41,uint8_t(1)); Set(party,0x13,uint8_t(1)); Sweep();
  Check(!active,"pending leave notification"); Set(party,0x13,uint8_t(0)); Sweep();
  Check(active,"pending resolved without leaving");
  Pin(); Leave();
  Set(ss,0x1a,uint8_t(1)); Set(ss,0x80,rows+0xf0);
  Sweep(110); Check(!active,"deferred cleanup");
  Set(ss,0x1a,uint8_t(0)); Sweep(); Check(!active,"one stale row");
  Set(ss,0x80,rows); Set(slots,16,other); Sweep(); Check(!active,"one distant player");
  Set(slots,16,P(0)); Set(pgd,8,2u); Sweep(); Check(!active,"wrong PGD number");
  Set(pgd,8,1u); Set(peer,0x128,uint8_t(1)); Sweep(); Check(!active,"nrsc peer");
  Set(peer,0x128,uint8_t(0)); members=2; Sweep(); Check(!active,"residual A member");
  members=1; firstMember=owner; Sweep(); Check(!active,"not self in A");
  firstMember=local; Sweep(30); Check(!active,"under three seconds");
  Tick(501); Sweep(30); Check(!active,"stall breaks continuity"); Tick();
  Check(active,"now alone");
  Set(map,0x2c,0x3c2a2400u); Tick(); Check(active,"walk back from POI");
  for (unsigned i=0;i<5;++i) {
    const auto value=uint8_t(i);
    Set(obj,0x18,uint8_t(0xae)); Set(obj,0x28,value);
    Multi(obj);
    const bool yes=i==0 || i==4;
    Check(Byte(obj,0x18)==0xae + unsigned(yes) && MultiNow(obj,value)==yes,"multiplayer states");
    if (i<=1) {
      Set(obj,0x18,uint8_t(0xff)); Own(obj);
      Check(Byte(obj,0x18)==0xfe + unsigned(i==0) && OwnNow(obj,value)==(i==0),"both own polarities");
    }
  }
  Check(originals==4,"valid overrides");
  Set(obj,0x28,uint8_t(99)); Own(obj); Multi(obj);
  Check(!OwnNow(obj,99) && !MultiNow(obj,99) && originals==8,"unknown state passthrough");
  Set(ss,8,10u);
  Tick(); Check(!OwnNow(obj,0) && !active && !Copy().epoch,"new session at next tick");
  Set(ss,8,0u); Sweep(); Check(!active,"no inheritance");
  BoundedWait(); Maps(); CachedPredicates();
  auto drop=[](const char* name,auto change) {
    Ready(); change(); Tick();
    Check(!OwnNow(obj,0) && !active,name);
    Sweep(); Check(!active,name);
  };
  drop("role",[]{Set(ss,12,3u);});
  drop("a0",[]{Set(ss,0xa0,owner);});
  drop("phase",[]{Set(ss,0x10,8u);});
  drop("hold",[]{Set(ss,0x1c,uint8_t(1));});
  drop("create",[]{Set(ss,0x24,1u);});
  drop("join",[]{Set(ss,0x28,1u);});
  drop("leave",[]{Set(ss,0x2c,1u);});
  drop("bad record range",[]{Set(ss,0x80,rows+8);});
  drop("null bounds",[]{Set(ss,0x78,P(0));Set(ss,0x80,P(0));});
  drop("overflow",[]{Set(ss,0x88,~P(7));});
  drop("remote row",[]{Set(ss,0x80,rows+0xf0);});
  drop("unresolved actor",[]{Set(slots,16,g_game_base+0x4000000);});
  drop("duplicate local",[]{Set(slots,16,actor);});
  drop("invalid capacity",[]{Set(w,0x9a50,17u);});
  drop("different world",[]{Set(g_game_base,kWorldChrManPtrRva,w+8);});
  Ready(); Set(actor,8,999ull); Tick(); Check(!active,"handle swap revokes");
  Sweep(31); Check(active,"new stable local handle");
  drop("pgd",[]{Set(data,8,pgd+8);});
  drop("mode",[]{Set(data,0xdc,1u);});
  drop("b42",[]{Set(g,0xb42,uint8_t(1));});
  drop("title",[]{Cancel("title");});
  drop("roundtable",[]{Set(map,0x2c,0x0a000000u);});
  Ready(); Set(map,0x2c,0x0c000000u); Tick(); Check(!active,"warp revokes");
  Sweep(31); Check(active,"eligible after warp");
  drop("loading",[]{Set(load,0x178,uint8_t(1));});
  drop("won",[]{Set(pool,64,uint8_t(128));});
  drop("lost",[]{Set(pool,64,uint8_t(8));});
  drop("flags unreadable",[]{Set(node,0x30,g_game_base+0x4000000);});
  drop("quick",[]{Set(ctr,0x40,0x16u);});
  drop("flow pending",[]{Set(flow,0x44,4u);});
  drop("network exit",[]{Set(flow,0x40,6u);});
  drop("online loss",[]{Set(g,0xb41,uint8_t(1)); Set(party,0x13,uint8_t(1));});
  drop("new manager",[]{Set(provider,0x944,2u);Set(array,8,m);});
  drop("registry bounds",[]{Set(provider,0x944,99u);});
  drop("new authority",[]{g_bhrc_native_expedition_authority.valid=true;});
  drop("candidate",[]{g_bhrc_native_expedition_authority_candidate.valid=true;});
  drop("join evidence",[]{g_bhrc_native_expedition_owner_evidence.submit_valid=true;});
  drop("handoff",[]{g_bhrc_old_member_handoff.stage=BhrcOldMemberHandoffStage::WaitingOwnerIdle;});
  drop("probe",[]{g_bhrc_expedition_probe.stage=BhrcExpeditionProbeStage::AuthorizedReturning;});
  drop("reconnect",[]{g_bhrc_deferred_reconnect.stage=BhrcDeferredReconnectStage::AwaitingNativeB;});
  drop("preflight",[]{g_bhrc_startup_host_preflight.stage=BhrcStartupHostPreflightStage::Pending;});
  drop("restore",[]{g_bhrc_full_pgd_restore_gate.valid=true;});
  drop("admission",[]{g_bhrc_host_admission_attempts[0].valid=true;});
  drop("owner hold",[]{g_bhrc_host_blip.handover_held=true;});
  drop("RF unavailable",[]{g_nrsc_bridge_install_state=3;});
  drop("fence",[]{g_bhrc_old_member_matching_fence.valid=true;
      g_bhrc_old_member_matching_fence.kind=BhrcOldMemberMatchingFenceKind::PendingClassification;});
  drop("match",[]{g_bhrc_quick_match_attempt.active=true;});
  drop("new B",[]{PublishNrscExpedition(a,b+1);});
  drop("new A",[]{PublishNrscLobbySnapshot(a+2,local,local);});
  drop("shadow",[]{g_active_nrsc_peer_steam_ids[0]=owner;});
  drop("native peer",[]{Set(peer,0x128,uint8_t(1));});
  drop("peer bounds",[]{Set(v,8,peers-8);});
  drop("bad state",[]{Set(nr,0,g_game_base+0x4000000);});
  Ready(); InterlockedIncrement64(&g_bhrc_quick_match_attempt_counter);
  Tick(); Check(!OwnNow(obj,0) && !active,"new attempt serial");
  Ready(); members=2; Tick(); Check(!active,"Steam member on next update");
  Ready(); Traffic("control_packet"); Tick(); Check(!active,"control ingress"); Sweep(28); Check(!active,"traffic restarts hold");
  Ready(); Tick(unsigned(maxGap+1)); Check(!OwnNow(obj,0) && !active,"stale update");
  Ready(); Set(pool,63,uint8_t(0x40)); Tick(); Check(active,"night two");
  Cancel("done");
  std::printf("RF_SOLO_PASS checks=%u\n",checks);
}
} // namespace fixture
void Test(bool logOnly) { fixture::Run(logOnly); }

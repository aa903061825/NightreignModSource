// Included only by the maintenance executable. The fixture never loads a game
// or Steam DLL. It exercises the real queue, wire decoder and both endpoints.
void Test(bool negative) {
  unsigned checks=0;
  auto check=[&](bool ok,const char* what) {
    ++checks;
    if (!ok) { std::fprintf(stderr,"PAIR_FAIL %u %s\n",checks,what); std::exit(1); }
  };
  constexpr U h=0x0110000135d089b2, b=0x011000013caa35a4, y=0x011000014cf7e3f0;
  constexpr U timeout=0x8000110300000004, silent=0x8000200700000000;
  static uint8_t session[0x700]{},m[0x900]{},net[0xd00]{},host[0x180]{},added[0x180]{};
  static uint8_t records[3*kNetPeerRecordSize]{},pool[0x130]{},provider[0x200]{};
  static void* list[]={host,nullptr};
  static void* free_list[]={added};
  static void* registry[]={m};
  static Entry entry{};
  static int inserted=0;
  auto put=[](uint8_t* p,int off,auto val) { std::memcpy(p+off,&val,sizeof val); };
  auto* image=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x3c23000,MEM_RESERVE,PAGE_NOACCESS));
  check(image && VirtualAlloc(image+0x3c21000,4096,MEM_COMMIT,PAGE_READWRITE) &&
        VirtualAlloc(image+0x3c0f000,4096,MEM_COMMIT,PAGE_READWRITE),"fixture globals");
  g_game_base=reinterpret_cast<uintptr_t>(image);
  put(image,kNetModeManagerPtrRva,session);
  A a{};
  a.valid=true; a.commit_seq=4; a.manager_id=12; a.native_manager=m;
  a.master_lobby_id=0x018600009deb04d1; a.lobby_id=0x018600009dfb884f;
  a.local_steam_id=b; a.owner_steam_id=h;
  g_bhrc_native_expedition_authority=a;
  A other=a; other.local_steam_id=y; other.commit_seq=17; other.manager_id=7;
  put(session,8,a.manager_id); put(session,12,6); put(session,16,7);
  put(session,0x60,net); put(session,0x78,records); put(session,0x80,records+sizeof records);
  put(net,8,net); put(net,0x10,g_game_base+0x3170860);
  auto cs=reinterpret_cast<CRITICAL_SECTION*>(net+0x18);
  InitializeCriticalSection(cs);
  put(net,0xcb0,b); put(net,0x928,net); put(net,0x938,registry);
  put(net,0x940,1); put(net,0x944,1);
  put(m,0,g_game_base+kNativeSteamLobbyManagerVtableRva); put(m,0x698,a.manager_id);
  put(m,0x58,net); put(m,0x69c,2); put(m,0x870,a.lobby_id); put(m,0x8a0,h);
  put(m,0x7c8,list); put(m,0x7d0,list+1); put(m,0x808,free_list); put(m,0x810,free_list+1);
  put(m,0x878,m); put(m,0x880,m); put(m,0x6b0,provider);
  put(provider,0,g_game_base+0x32d4e30); put(provider,0x188,pool); put(provider,0x78,1);
  put(pool,0,g_game_base+0x32d5250); put(pool,0x18,provider);
  put(host,0x60,m); put(host,0x68,2); put(host,0x80,h); put(host,0x144,2);
  put(host,0x130,host); host[0x150]=1;
  put(added,0x60,m); put(added,0x80,y);
  for (int i=0;i<3;++i) {
    auto r=records+i*kNetPeerRecordSize;
    put(r,i==1?0xc0:0,session); put(r,i==1?0xc8:8,session); put(r,16,i==0?h:i==1?b:y);  // the own row has no transport
    put(r,0xd4,1+2*i); put(r,0xd0,i==0?0:i==1?-1:3); r[0xe1]=i==1;
  }
  g_native_lobby_member_event_queue=[](void* q,const void* data)->U {
    if (q!=m+0x878) return 0;
    std::memcpy(&entry,data,sizeof entry);
    return 0xffffffff00000001ull;
  };
  g_native_peer_event_type1=[](void* manager,const U* peer,const U* owner,uint8_t role) {
    if (manager!=m || *peer!=y || *owner!=h || role) return;
    list[1]=added; auto end=list+2; std::memcpy(m+0x7d0,&end,8); ++inserted;
  };
  installed=!negative; // negative control: remove event goes to the unmodified game only
  if (!negative) {
    const auto byHost=CaptureLoss(session,&h,silent);
    const auto leave=CaptureLoss(session,&y,0x8104000500000000ull);
    check(byHost.kind==Kind::Drop && !byHost.generation,"host-only tracing leaves host to full rejoin");
    check(leave.kind==Kind::Cancel && !leave.generation,"teardown still excluded from pair repair");
  }
  auto loss=CaptureLoss(session,&y,silent);
  put(session,0x80,records+2*kNetPeerRecordSize); // native removal completed
  Edge left{},right{};
  check(Begin(left,a,loss,123),"a genuine guest loss must arm the repair after native removal");
  auto away=Event{Kind::Drop,b,loss.tick-10000,17,timeout,0,5,3};
  check(Begin(right,other,away,321),"second client has a different local generation and clock");
  const U now=loss.tick+quiet;
  check(!Eligible(a,h) && !Eligible(a,b) && !Eligible(A{},y),"host and self excluded");
  auto asHost=a; asHost.local_steam_id=h;
  check(!Eligible(asHost,y),"host never repairs");
  for (U reason:{0x8114000100000001ull,0x8104060200000008ull,0x8104000500000000ull,
                0x8104000600000000ull,0x8104060200000002ull,0x8000110300000001ull})
    check(!Loss(reason),"auth, kick, teardown, owner, leave, unsupported");
  check(Loss(0x8000200500000000ull) && Loss(0x8000200900000000ull) && Loss(0x8101000100000000ull),
        "LAN force, orderly FIN and send backlog");
  check(InRun(session,a),"live run");
  put(session,16,8); check(!InRun(session,a),"phase transition"); put(session,16,7);
  auto moved=a; ++moved.commit_seq; check(!Same(moved,a),"same B replacement rejected");
  check(Unique(session,y,5,true),"row removed");
  put(records,0xd4,5); check(!Unique(session,y,5,true),"D4 taken"); put(records,0xd4,1);
  const auto offer=Message(right,Offer,0);
  check(Matches(left,offer),"peer offer");
  auto bad=offer; ++bad.b; check(!Matches(left,bad),"wrong B");
  bad=offer; ++bad.h.lobby_id; check(!Matches(left,bad),"wrong A");
  bad=offer; ++bad.owner; check(!Matches(left,bad),"different host");
  bad=offer; bad.mine=4; check(!Matches(left,bad),"other player's number");
  check(!Valid(offer,h,b) && !Valid(offer,y,h),"actual sender and target checked");
  bad=Message(right,Echo,124); check(!Matches(left,bad),"retired nonce");
  PublishNrscLobbySnapshot(a.master_lobby_id,h,b);
  PublishNrscExpedition(a.master_lobby_id,a.lobby_id);
  g_active_nrsc_peer_steam_ids[0]=y; g_active_nrsc_peer_steam_ids[1]=h;
  g_nrsc_bridge_install_state=2;
  SetEnvironmentVariableW(L"ELDENNR_LAN_MODE",nullptr);
  ProcessRevenantFixSteamControlPacket(y,77,&offer,sizeof offer);
  check(count==1 && inbox[0].kind==Kind::Wire,"real RF SNM demultiplexer");
  Receive(b,&offer,sizeof offer,false);
  Receive(y,&offer,sizeof offer-1,false);
  Receive(y,&offer,sizeof offer,true);
  check(count==1,"spoof, truncation and wrong lane discarded");
  SetEnvironmentVariableW(L"ELDENNR_LAN_MODE",L"esl");
  Receive(y,&offer,sizeof offer,true);
  check(count==2 && inbox[1].peer==y,"gbe accepts legacy control, independent of SNM state");
  count=0;
  SetEnvironmentVariableW(L"ELDENNR_LAN_MODE",nullptr);
  auto consume=[&](unsigned flags,U owner) {
    alignas(16) uint8_t frame[0xc0]{};
    put(frame,0x30,owner); put(frame,0x78,entry.b); put(frame,0x80,flags);
    put(frame,0x84,entry.token); put(frame,0xa8,entry.peer);
    return Consume(m,reinterpret_cast<U*>(frame+0xa8),reinterpret_cast<U*>(frame+0x30),0);
  };
  auto ticketTime=GetTickCount64();
  check(Queue(left,false,ticketTime) && entry.kind==1 && entry.peer==y &&
        entry.b==a.lobby_id && entry.flags==tag && entry.token,"N lock + 32-byte event");
  check(!consume(1,h) && !inserted,"ordinary Entered stays native");
  check(consume(tag,y) && !inserted,"owner changed after submit");
  check(consume(tag,h) && !inserted,"cancelled ticket cannot run later");
  check(Queue(left,false,ticketTime),"re-arm fixture");
  g_bhrc_native_expedition_authority=moved;
  check(consume(tag,h) && !inserted,"generation changed between submit and consume");
  g_bhrc_native_expedition_authority=a;
  check(Queue(left,false,ticketTime) && consume(tag,h) && inserted==1 && list[0]==host,
        "one new native P with the original owner untouched");
  check(consume(tag,h) && inserted==1 && !Queue(left,false,ticketTime),"duplicate dispatch and existing P blocked");
  put(m,0x7d0,list+1);
  struct Holder { CRITICAL_SECTION* cs; HANDLE in; unsigned ms; } holder{cs,CreateEventW(nullptr,TRUE,FALSE,nullptr),0};
  auto hold_lock=[&](unsigned ms) {
    holder.ms=ms; ResetEvent(holder.in);
    auto t=CreateThread(nullptr,0,[](void* p)->DWORD {
      auto& x=*static_cast<Holder*>(p);
      EnterCriticalSection(x.cs); SetEvent(x.in);
      if (x.ms) Sleep(x.ms); else { const auto until=GetTickCount64()+1; while (GetTickCount64()<until) {} }
      LeaveCriticalSection(x.cs); return 0;
    },&holder,0,nullptr);
    WaitForSingleObject(holder.in,INFINITE); return t;
  };
  { // Four other guests in one six-player dispatch, all contending on N+0x18.
    auto t=hold_lock(500);
    LARGE_INTEGER freq{},start{},end{};
    QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&start);
    unsigned failed=0;
    for (unsigned i=0;i<4;++i) {
      Edge guest=left; guest.peer+=i;
      if (!Queue(guest,false,ticketTime)) ++failed;
    }
    QueryPerformanceCounter(&end);
    WaitForSingleObject(t,INFINITE); CloseHandle(t);
    const double ms=(end.QuadPart-start.QuadPart)*1000.0/freq.QuadPart;
    printf("PAIR_FOUR|busy=%u|ms=%.3f\n",failed,ms);
    check(failed==4 && ms<40.0,"four blocked guests must not spin for four lock timeouts on the main thread");
  }
  {
    auto t=hold_lock(100);
    bool busy=false;
    const bool queued=Queue(left,false,ticketTime,&busy);
    WaitForSingleObject(t,INFINITE); CloseHandle(t);
    check(!queued && busy && Queue(left,false,ticketTime,&busy) && !busy, "busy registry defers then accepts without waiting");
    Forget(left.peer);
  }
  { auto t=hold_lock(400); const auto from=GetTickCount64();
    check(!Queue(left,false,ticketTime) && GetTickCount64()-from<300,"registry held for long: gives up, never waits it out");
    WaitForSingleObject(t,INFINITE); CloseHandle(t); }
  CloseHandle(holder.in);
  {
    const auto keep=g_bhrc_expedition_probe;
    auto why=[&](BhrcExpeditionProbeStage stage,bool restoring) {
      g_bhrc_expedition_probe.stage=stage; g_bhrc_expedition_probe.restoring_player_metadata=restoring;
      const char* r=Current(left); return r && !std::strcmp(r,"other_reconnect");
    };
    using S=BhrcExpeditionProbeStage;
    check(why(S::HandedOff,true) && why(S::AuthorizedReturning,false) && why(S::RequestSent,false),"no repair while coming back");
    check(!why(S::Completed,true) && !why(S::Completed,false),"back in the run after a title return: repairs again");
    g_bhrc_expedition_probe=keep;
  }
  host[0x150]=0; check(!Queue(left,false,ticketTime),"owner not ready"); host[0x150]=1;
  put(m,0x810,free_list); check(!Queue(left,false,ticketTime),"no free P"); put(m,0x810,free_list+1);
  m[0x838]=1; check(!Queue(left,false,ticketTime),"leaving"); m[0x838]=0;
  struct Sim {
    Packet last{};
    int add{},data{},sent{};
    const char* blocker{};
    const char* stale{};
    bool enqueue=true,need{};
    Status status{};
    const char* CurrentRun(const Edge&) { return blocker; }
    const char* Empty(const Edge&) { return stale; }
    bool contended{};
    bool Submit(const Edge&,U,bool& busy) { ++add; busy=contended; return enqueue && !busy; }
    bool Transmit(const Edge& e,Op op,U echo,bool missing=false) {
      last=Message(e,op,echo,missing); ++sent; return true;
    }
    Status Read(const Edge&) { return status; }
    bool Data(const Edge& e,const Status&) { ++data; need=e.need27; return true; }
  };
  auto wire=[](Edge& e,U at,Packet p,Sim& io) {
    Event ev{Kind::Wire,p.h.sender_steam_id,at,e.a.commit_seq};
    ev.packet=p; Process(e,at,&ev,io);
  };
  Sim one{},two{};
  Process(right,right.due,nullptr,two); // early side's first offer is lost
  check(!two.add && two.last.h.flags==Offer,"one-sided loss never closes a live peer");
  auto hold=left; Sim lag{}; lag.stale="E4_pending";
  Process(hold,now,nullptr,lag);
  check(!lag.sent && !lag.add && hold.due>now,"old state drains before next offer");
  Process(left,now,nullptr,one);
  wire(right,now+5,one.last,two);
  check(two.last.h.flags==Echo && !two.add,"offer itself never authorizes add");
  auto echo=two.last;
  Sim reject{}; auto temp=left; reject.blocker="migration";
  wire(temp,now+10,echo,reject);
  check(!temp.peer && !reject.add,"migration stops before add");
  temp=left; reject.blocker=nullptr; reject.enqueue=false;
  wire(temp,now+10,echo,reject);
  check(!temp.peer && reject.add==1 && !reject.data,"queue reject stops");
  {
    Sim slow{}; slow.contended=true; temp=left;
    wire(temp,now+10,echo,slow);
    check(temp.peer && !temp.added && temp.due==now+1010 && slow.add==1,"retry only the verified edge");
    wire(temp,now+20,echo,slow);
    wire(temp,now+30,Message(right,Row,left.nonce,true),slow);
    check(slow.add==1 && slow.sent==1 && temp.remote_row && temp.need27 && !slow.data,"busy edge retains the early row once");
    slow.contended=false; Process(temp,temp.due,nullptr,slow);
    check(temp.added && slow.add==2 && slow.sent==1 && !slow.data,"one retry without a second echo");
    slow.status.row=true;
    Event ack{Kind::Sent27,y,now+1200,a.commit_seq,0,0,3};
    Process(temp,now+1200,&ack,slow);
    check(slow.data==1 && slow.need, "peer row retained through submission");
    slow={}; slow.contended=true; temp=left;
    wire(temp,now+10,echo,slow); slow.blocker="migration";
    Process(temp,temp.due,nullptr,slow);
    check(!temp.peer && slow.add==1,"owner change cancels pending submission");
    slow={}; slow.contended=true; temp=left;
    wire(temp,now+10,echo,slow); slow.stale="occupied";
    Process(temp,temp.due,nullptr,slow);
    check(!temp.peer && slow.add==1,"never add over a new native row");
    slow={}; slow.contended=true; temp=left;
    wire(temp,now+10,echo,slow);
    for (unsigned i=0;i<6 && temp.peer;++i) Process(temp,temp.due,nullptr,slow);
    check(!temp.peer && slow.add==5 && slow.sent==1,"bounded retries under continuous contention");
  }
  temp=left; Sim silentPeer{};
  for (unsigned i=0;i<5 && temp.peer;++i) Process(temp,temp.due,nullptr,silentPeer);
  check(!temp.peer && !silentPeer.add && silentPeer.sent==3,"deadline terminates with four offers total");
  wire(left,now+10,echo,one); wire(right,now+15,one.last,two);
  wire(left,now+30,echo,one);
  check(left.added && right.added && one.add==1 && two.add==1,"mutual echo adds once on each side");
  one.status.row=two.status.row=true;
  two.status.d4=3;
  Event newL{Kind::Sent27,y,now+500,a.commit_seq,0,0,3};
  Event newR{Kind::Sent27,b,now+501,other.commit_seq,0,0,5};
  Process(left,now+500,&newL,one);
  auto row=one.last;
  wire(right,now+600,row,two);
  check(!one.data && !two.data,"peer row can arrive first, no premature data request");
  Process(right,now+660,&newR,two);
  wire(left,now+700,two.last,one);
  wire(right,now+700,row,two);
  check(one.data==1 && two.data==1 && two.need && !one.need && !left.bound,
        "exchange native rows, repair missing number, 0A only once");
  one.status.seq=65534; one.status.handle=42;
  Bind(left,one.status,now+800); check(!left.bound,"transport alone does not mean visible");
  one.status.world=two.status.world=true; two.status.seq=9; two.status.handle=45;
  Bind(left,one.status,now+900); Bind(right,two.status,now+920);
  check(left.bound && right.bound && !left.confirmed && one.status.slot==-1,"world identity separate from party slot");
  check(!Advanced(left,one.status),"stalled reliable sequence");
  one.status.seq=65533; check(!Advanced(left,one.status),"backward sequence");
  one.status.seq=2; two.status.seq=11;
  auto proofAt=right.due+50;
  Process(left,left.due,nullptr,one); wire(right,proofAt,one.last,two);
  check(left.confirmed && !left.peer_ok && right.peer_ok && !right.confirmed,"one proof is insufficient");
  Process(right,proofAt,nullptr,two); wire(left,proofAt+50,two.last,one);
  check(!left.peer && !right.peer && one.last.h.flags==Bound && two.last.h.flags==Bound,
        "each side observed native progress, including sequence wrap");
#ifdef ELDENNR_GUARD_SELFTEST
  SetEnvironmentVariableW(L"ELDENNR_RF_PAIR_CUT_ONCE",L"011000014cf7e3f0");
  TestArm();
  Id identities[1]{};
  identities[0].record_key=y; identities[0].record_d4_id=5; identities[0].evidence_mask=complete;
  ScheduleTest(now,asHost,identities,1); check(test_due==never,"host cannot inject");
  ScheduleTest(now,a,identities,1); ScheduleTest(now+1,a,identities,1);
  check(!test_target && test_due==now+45000 && test_edge.peer==y,"one-shot guest only");
  // Hotkey arming: skip self and host rows, take the first other bound guest, cut on the next tick.
  test_due=never; test_edge={}; test_any=true;
  Id rows[3]{};
  rows[0].record_key=a.local_steam_id; rows[0].record_d4_id=2; rows[0].evidence_mask=complete;
  rows[1].record_key=a.owner_steam_id; rows[1].record_d4_id=1; rows[1].evidence_mask=complete;
  rows[2]=identities[0];
  ScheduleTest(now,asHost,rows,3); check(test_any && test_due==never,"hotkey: host cannot inject");
  ScheduleTest(now,a,rows,3); ScheduleTest(now+1,a,rows,3);
  check(!test_any && test_due==now && test_edge.peer==y,"hotkey: other guest, once, no delay");
#endif
  DeleteCriticalSection(cs);
  VirtualFree(image,0,MEM_RELEASE);
  g_game_base=0;
  std::printf("PAIR_PASS checks=%u two_clients=1 insertions=1+1 owner_untouched=1 data=1+1 verified=2\n",checks);
}

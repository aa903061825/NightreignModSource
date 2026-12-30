// Only linked into ReconnectMaintenanceTests. Synthetic pages are never executed.
namespace fixture {
void Require(bool value, const char* what) {
  if (!value) {
    std::fprintf(stderr,"SESSION_LOSS_FAIL %s\n",what);
    std::abort();
  }
}
template<class T> void Set(Addr p, size_t off, T value) {
  std::memcpy(reinterpret_cast<void*>(p+off), &value, sizeof(value));
}
void Map(Addr offset) {
  auto page = reinterpret_cast<void*>(g_game_base + (offset & ~Addr(4095)));
  Require(VirtualAlloc(page,4096,MEM_COMMIT,PAGE_EXECUTE_READWRITE) == page,"map");
}
alignas(8) uint8_t manager[0x900], session[0x800], records[0x1e0], game[0xc00],
  data[0x100], party[0x90], facade[8], controller[0x120], ctx[0x120],
  old_peer[0x160], new_peer[0x160], flow[0x130], dialog[0x200],
  head[0x18], node[0x18], job[0x60], event[0x20], old_tail[0x20];
const Addr m = reinterpret_cast<Addr>(manager), ss = reinterpret_cast<Addr>(session),
  local_row = reinterpret_cast<Addr>(records), remote = local_row + 0xf0,
  f = reinterpret_cast<Addr>(flow), c = reinterpret_cast<Addr>(controller),
  context = reinterpret_cast<Addr>(ctx), ev = reinterpret_cast<Addr>(event),
  p = reinterpret_cast<Addr>(party), dlg = reinterpret_cast<Addr>(dialog),
  x = reinterpret_cast<Addr>(new_peer), h = reinterpret_cast<Addr>(old_peer);
constexpr uint64_t self = 0x110000100000001, old = self+1, candidate = self+2,
 internal = 0x8104000600000000, explicit_reason = 0x8104000500000000;
Addr peers[]{h,x};
unsigned calls{}, valid_posts{};

void Prepare() {
  Set(g_game_base,kNetModeManagerPtrRva,ss);
  Set(g_game_base,kGameManPtrRva,game);
  Set(g_game_base,kPlayerGameDataManagerGlobalPtrRva,data);
  Set(g_game_base,kPartySessionGlobalPtrRva,p);
  Set(p,0x68,facade);
  Set(reinterpret_cast<Addr>(facade),0,c);
  Set(c,0,g_game_base+0x2c76a48);
  Set(c,0x40,23u);
  Set(c,0xa8,context);
  Set(context,0,g_game_base+0x2c75d20);
  Set(f,0,g_game_base+0x2ca1968);
  Set(f,0x40,3u);
  Set(f,0x44,3u);
  Set(dlg,0,g_game_base+0x2c2cff0);
  Set(dlg,0xf0,g_game_base+0x2c2c8e8);
  for (const auto& v : {std::pair<Addr,Addr>{0x2c76a48,0xb4ed30},
      {0x2c75d20,0xb44cd0},{0x2ca1968,0xde6ff0},{0x2c2cff0,0x5f6eb0},{0x2c2c8e8,0x5f6ea0}})
    Set(g_game_base,v.first+0x50,g_game_base+v.second);
  Set(m,0,g_game_base+kNativeSteamLobbyManagerVtableRva);
  Set(m,0x698,8u);
  Set(m,0x69c,2u);
  Set(m,0x870,500ull);
  Set(m,0x8a0,old);
  Set(m,0x828,1000ull);
  Set(m,0x49c,35000u);
  Set(m,0x7c8,peers);
  Set(m,0x7d0,peers+2);
  Set(h,0x80,old);
  Set(x,0x80,candidate);
  Set(h,0x68,2u);
  Set(x,0x68,2u);
  old_peer[0x150] = 1;
  Set(ss,8,8u);
  Set(ss,12,6u);
  Set(ss,0xa0,old);
  Set(ss,0x78,local_row);
  Set(ss,0x80,remote+0xf0);
  Set(local_row,0x10,self);
  Set(remote,0x10,candidate);
  records[0xe1] = 1;
  session[0x1e] = game[0xb41] = 1;
  data[0xd8] = data[0xdc] = 2;
  auto& a = g_bhrc_native_expedition_authority;
  a.valid = true; a.local_steam_id = self; a.lobby_id = 500; a.master_lobby_id = 100;
  a.native_manager = manager; a.manager_id = 8;
}

void Run() {
  g_game_base = reinterpret_cast<Addr>(VirtualAlloc(nullptr,image_size,MEM_RESERVE,PAGE_NOACCESS));
  Require(g_game_base != 0,"reserve");
  for (const auto& site : sites) {
    Map(site.rva);
    std::memcpy(reinterpret_cast<void*>(g_game_base+site.rva),site.bytes,site.size);
  }
  for (auto addr : {flag_manager,kNetModeManagerPtrRva,kGameManPtrRva,kPlayerGameDataManagerGlobalPtrRva,
       kPartySessionGlobalPtrRva,Addr(0x3c21e50),Addr(0x3c21638),Addr(0x2c76a98),Addr(0x2c75d70),Addr(0x2ca19b8),
       Addr(0x2c2d040),Addr(0x2c2c938)}) Map(addr);
  Addr bad{};
  int status = -1;
  Require(!CorrectImage(),"non-game process refused");
  // Core's flag getter redirects through a relay and preserves the original
  // seven bytes in the preceding trampoline. No synthetic code is called.
  constexpr Addr getter=0x60ce40, relay=0x6b2300, saved=relay-0x100;
  Map(relay);
  const auto flagEntry=g_game_base+getter, dst=g_game_base+relay, copy=g_game_base+saved;
  uint8_t native[32]{};
  std::memcpy(native,reinterpret_cast<void*>(flagEntry),sizeof native);
  std::memcpy(reinterpret_cast<void*>(copy),native,7);
  auto indirect=[](Addr where,Addr value){
    Set(where,0,uint32_t(0x25ff)); Set(where,4,uint16_t(0)); Set(where,6,value);
  };
  indirect(copy+7,flagEntry+7);
  indirect(dst,reinterpret_cast<Addr>(&Prepare)); // test executable stands in for Core
  Set(flagEntry,0,uint16_t(0x9090)); Set(flagEntry,2,uint8_t(0xe9));
  Set(flagEntry,3,int32_t(relay-getter-7));
  if (Mismatch()!=0) {
    std::fprintf(stderr,"SESSION_LOSS_FAIL Core getter rejected by read-only guard\n");
    std::exit(1);
  }
  Set(flagEntry,7,uint8_t(0xcc));
  Require(Mismatch()==getter,"native tail still checked"); Set(flagEntry,7,native[7]);
  indirect(dst,dst);
  Require(Mismatch()==getter,"foreign relay rejected");
  indirect(dst,reinterpret_cast<Addr>(&Prepare));
  indirect(copy+7,flagEntry+8);
  Require(Mismatch()==getter,"wrong continuation rejected");
  indirect(copy+7,flagEntry+7);
  Set(copy,1,uint8_t(0xcc));
  Require(Mismatch()==getter,"wrong original rejected");
  Set(copy,1,native[1]);
  Set(flagEntry,3,int32_t(0x4000000));
  Require(Mismatch()==getter,"unreadable relay rejected");
  Set(flagEntry,3,int32_t(relay-getter-7));
  const auto last = sites[site_count-1].rva;
  Set(g_game_base,last,uint8_t(0));
  Require(!InstallBatch(bad,status) && bad == last && !ready && !originalRequest,
          "last guard mismatch skips entire group");
  Set(g_game_base,last,sites[site_count-1].bytes[0]);
  g_config.enable_logging=false;
  Require(InstallBatch(bad,status) && ready,"shared observers with general log off");
  unsigned shared{};
  for (const auto& site:sites) if (site.observer) {
    const bool keep=site.rva==0xdf61e0 || site.rva==0x258dbd0 ||
                    site.rva==0xde8c00 || site.rva==0x614540;
    Require(bool(*site.original)==keep,"only four observers with general log off");
    if (keep) {
      ++shared;
      Require(Byte(g_game_base,site.rva)==0xe9 &&
          MH_RemoveHook(reinterpret_cast<void*>(g_game_base+site.rva))==MH_OK,"shared relay");
      *site.original=nullptr;
    }
  }
  Require(shared==4 && !Mismatch(),"four shared relays restored");
  ready.store(false);
  g_config.enable_logging=true;
  Require(InstallBatch(bad,status) && ready,"MinHook batch on synthetic sites");
  for (const auto& site : sites) if (site.observer) {
    Require(*site.original && Byte(g_game_base,site.rva)==0xe9,"all relays");
    Require(MH_RemoveHook(reinterpret_cast<void*>(g_game_base+site.rva))==MH_OK,"remove fake hook");
  }
  Require(!Mismatch(),"exact restoration");
  Require(Byte(flagEntry,2)==0xe9,"never touch Core relay");
  std::memcpy(reinterpret_cast<void*>(flagEntry),native,sizeof native);
  Require(!Mismatch(),"unmodified getter remains supported");
  Prepare();
  Require(!Trigger(m+8,8) && !Trigger(m,7) && !Active(),"other manager excluded");
  data[0xdc]=1;
  Set(ss,0x80,remote);
  Require(!Trigger(m,8),"solo excluded");
  data[0xdc]=2;
  Set(ss,0x80,remote+0xf0);
  const auto a = Trigger(m,8);
  Require(a && !State(a).own && a.self==self,"guest");
  Require(State(a).flag7598==unknown,"unavailable flags not confused with zero");
  alignas(8) uint8_t store[0x40]{}, sentinel[0x20]{}, group[0x40]{}, pool[250]{};
  const auto table = reinterpret_cast<Addr>(store), row = reinterpret_cast<Addr>(group);
  Set(g_game_base,flag_manager,table);
  Set(table,0x38,sentinel);
  Set(reinterpret_cast<Addr>(sentinel),8,row);
  Set(table,0x1c,1000u); Set(table,0x20,125u); Set(table,0x28,pool);
  Set(row,0x20,7u); Set(row,0x28,1u); Set(row,0x30,1u);
  pool[125+74]=0xfd;
  Require(Read7598()==0,"pooled 7598 with adjacent bits on");
  pool[125+74]=0xff;
  Require(Read7598()==1,"pooled 7598 all bits on");
  Set(row,0x28,2u); Set(row,0x30,pool);
  Set(row,0x20,6u); Set(row,0x10,row);
  Require(Read7598()==unknown,"bounded cycle");
  Set(row,0x20,7u);
  Require(Read7598()==0,"direct 7598 page");
  const auto look=Lookup(m,old,candidate);
  Require(look.count==2 && look.marked==old && look.candidate.state==2,"both peers");
  Set(m,0x7d0,Ptr(m,0x7c8)+520);
  Require(Lookup(m,old,candidate).count==unknown,"oversized table");
  Set(m,0x7d0,peers+2);
  Require(Q(1)==no64 && Byte(1,0)==255 && D(1,0)==unknown,"bad reads stay unknown");

  Set(m,0x7b8,old_tail);
  Set(ev,0,3u); Set(ev,0x10,candidate);
  originalQueue = [](Addr target, Addr e) {
    Require(target==m && e==ev,"queue arguments");
    ++valid_posts; Set(m,0x7b8,e);
  };
  uint8_t callback[0x60]{};
  const auto field = reinterpret_cast<Addr>(callback);
  Set(field,0,old); Set(field,0x40,old); Set(field,0x50,2u);
  originalSelectOwner = [](Addr, Addr) {};
  updating = {m,1000};
  SelectAt(m,field,0x259279e);
  Require(used[static_cast<unsigned>(Kind::Owner)]==1,"unchanged owner on departure captured");
  Set(field,0x50,1u);
  SelectAt(m,field,0x259279e);
  Require(used[static_cast<unsigned>(Kind::Owner)]==1,"routine join suppressed");
  updating = {};
  originalSelectOwner = [](Addr target, Addr id) {
    Require(target==m && Q(id)==candidate && Now(m)==36001,"owner time and ID");
    Set(m,0x8a0,candidate); old_peer[0x150]=0; new_peer[0x150]=1;
    Queue(m,ev);
  };
  originalUpdate = [](Addr target, uint64_t now) {
    Require(target==m && now==36001,"update arguments");
    SelectOwner(m,ev+0x10);
  };
  Update(m,36001);
  Require(valid_posts==1 && Now(m)==no64 && Q(m,0x828)==1000,"update forwarded, no timestamp mutation");
  pool[74]=2;
  Require(Read7598()==1 && !State(a).own,"flag independent of world estimate");
  originalPop = [](Addr provider, Addr out, uint32_t id)->Addr {
    Require(provider==123 && out==ev && id==8,"pop arguments");
    ++calls;
    return out;
  };
  Require(Pop(123,ev,8)==ev && calls==1,"out pointer returned once");
  OnPop(0xdf2eda,ev,8);
  Set(ev,0x10,self);
  originalMigrate = [](Addr s, Addr id) {
    Require(s==ss && Q(id)==self,"migrate arguments");
    Set(ss,12,3u); Set(ss,0xa0,self); records[0xe0]=1; ++calls;
  };
  MigrateAt(ss,ev+0x10,0xdf2f56);
  Require(State(a).own==1 && Records(a,self).self0==1 && calls==2,"6 to 3");
  Set(ss,12,6u); records[0xe0]=0; Set(ss,0xa0,old);
  game[0xb42]=1; Require(State(a).own==1,"world byte"); game[0xb42]=0;
  data[0xdc]=1; Require(State(a).own==1,"single player input"); data[0xdc]=2;

  Addr stack[16]{};
  stack[8] = g_game_base+0xdf128d; stack[14]=g_game_base+0xdf695f;
  const auto entry=BeginExit(m,g_game_base+0x25851a7,reinterpret_cast<Addr>(stack));
  Require(entry.origin==0xdf695f && entry.via==0xdf128d,"verified caller offsets");
  originalError = [](Addr target,uint64_t why) {
    Require(target==m && why==internal,"internal reason unchanged");
    Set(m,0x18,head); Set(m,0x20,1ull);
    Set(reinterpret_cast<Addr>(head),0,node); Set(reinterpret_cast<Addr>(head),8,node);
    Set(reinterpret_cast<Addr>(node),0x10,job);
    Set(reinterpret_cast<Addr>(job),8,g_game_base+0x258fba0);
    Set(reinterpret_cast<Addr>(job),0x28,why);
    manager[0x838]=1; ++calls; SetLastError(234);
  };
  Error(m,internal);
  Require(GetLastError()==234 && calls==3 && first_sent,"error preserved and first recorded");
  originalRequest = [](Addr target,uint64_t reason,uint32_t timeout)->uint32_t {
    Require(target==m && reason==explicit_reason && timeout==91,"explicit arguments");
    ++calls; return 43;
  };
  Require(Request(m,explicit_reason,91)==43 && calls==4,"request token untouched");
  originalRunLeave = [](Addr target) { Require(target==m,"job manager"); ++calls; };
  RunLeave(m);
  Set(ev,0,2u); Set(ev,8,explicit_reason); Set(ev,0x10,candidate);
  OnPop(0xdf3049,ev,8);
  Set(m,0x870,0ull); Set(ev,0,4u); Set(ev,8,internal); Set(ev,0x10,0ull);
  OnPop(0xdf3049,ev,8);
  Set(ss,0x6b8,internal);
  originalClear = [](Addr s,uint8_t flag) {
    Require(s==ss && !flag,"clear arguments");
    Set(ss,8,0u); Set(ss,12,0u); ++calls;
  };
  Clear(ss,0);
  g_bhrc_native_expedition_authority.valid=false;
  Require(calls==6 && Window() && State(a).own==0,"continued observation after teardown");
  Controller(controller);
  check = {context,2,0}; party[0x13]=1;
  AfterLossCheck(controller,reinterpret_cast<void*>(g_game_base+0xb5de80));
  originalFlow = originalOnline = [](Addr step,Addr dt) { Require(step==f && dt==66,"flow arguments"); ++calls; };
  Flow(f,66); Online(f,66);
  Set(dlg,0x40,2u);
  originalTitle = [](Addr d, Addr msg) { Require(d==dlg && msg==77,"title arguments"); ++calls; };
  Title(dlg,77);
  Require(calls==9 && !std::strcmp(Gate(Busy(dlg)),"title_busy"),"busy gate");
  Set(dlg,0x40,0u); Set(dlg,0x130,1u);
  Require(!std::strcmp(Gate(Busy(dlg)),"offline_busy"),"offline gate");
  Set(dlg,0x130,0u);
  Require(!std::strcmp(Gate(Busy(dlg)),"open"),"not busy");
  Set(ss,8,9u);
  Require(!Window() && !Active(),"new manager closes old window");
  until.store(GetTickCount64()-1);
  Require(!Active(),"expiration");
  for (unsigned i=0; i<sizeof(limits)/sizeof(*limits); ++i) {
    while (Admit(static_cast<Kind>(i))) {}
    Require(used[i]==limits[i] && !Admit(static_cast<Kind>(i)),"per-process budget");
  }
  ready.store(false);
  VirtualFree(reinterpret_cast<void*>(g_game_base),0,MEM_RELEASE);
  g_game_base=0;
  std::printf("SESSION_LOSS_SYNTHETIC_PASS sites=13 guards=%zu eventOrder=3,2,4 nativeFixtureOnly=1\n",site_count-13);
}
} // namespace fixture
void TestTrace() { fixture::Run(); }

#pragma once
// 遗物大改 M0 直挂小样 (TEST ONLY).
// A hardcoded test loadout goes straight onto the local player instead of native carrier relics, and every native relic
// is blocked. Each line is one way a relic line can work:
//   7610400  数值轴固定行 maxHpRate 1.10
//   8660000  原生条件 conditionHp 40 -> attack 1.13
//   8450000  附加攻击 (AE isPersistentEffect 0) stateInfo 2051 -> 8450001 -> 8450002 magma behavior
//   7037000  2065 self-buff prayer marker -> 7037001 (60 s phys 1.19); AE-locked to 送葬者, here on any hero
//   89779904 HKS marker: c0000.hks puts 89779912 (attack 1.18) on while the ult gauge is full, clears it otherwise
// (7120100 出击时武器附加 2101 via a 0x6700F7 relay: removed previously. stalled at hero select right after it ran,
//    the only M0 action at that moment; the Abyss StartBeforeCarry route stays the proven way for 2101.)
//   540155/540150 濒死复苏: Core sees a stateInfo 2099 node (near death) and applies 540150, once per day (flags 7592..7594)
//   89779920 10 s row: automatic re-apply / remove probe (renewal, re-send, send on remove)
// Ordinary lines go through 0x3C7FD0(player,id,false), the same apply Core already uses. Native relics: the
// AtqSpEffectEquipCtrl initializer asks for 24 slots at 0x4FF046; 0 makes count-zero controllers.
// Sends are read from the native SpEffect send queue (WorldChrMan+0x17538: count +0xC18, 8-byte entries from +0x810,
// high dword = id; 0x51B920 is its only writer), before and after each apply/remove. Logs RELIC_M0_*.
namespace relic_m0 {
struct Line {U32 id;const char* name;};
inline constexpr Line Lines[]={{7610400,"hp_max"},{8660000,"low_hp_attack"},{8450000,"sprint_magma"},{7037000,"self_prayer_2065"},{89779904,"hks_ult_full"}};
inline constexpr U32 LineCount=sizeof(Lines)/sizeof(Lines[0]);
inline constexpr U32 StartRow=7120100,ReviveReady=540155,ReviveTrigger=540150,NearDeathState=2099,DupRow=89779920,HksPayload=89779912;
inline constexpr U32 Watch[]={7037001,8450001,8450002,7120101,7120102,7120103,7120104,HksPayload,540150,540159,540160,6999500,6999505,ReviveReady,102120};
inline constexpr U32 WatchCount=sizeof(Watch)/sizeof(Watch[0]);
inline constexpr UP GateRva=0x4FF046,StartCallRva=0x6700F4,CarryRva=0x673AF0,AddRva=0x3C8A40,RemoveRva=0x504E80;
inline constexpr U8 GateBytes[]={0xBA,0x18,0,0,0,0x32,0xDB,0xE8,0xFE,0xF8,0,0};              // mov edx,18h ; xor bl,bl ; call 14050E950
inline constexpr U8 StartCallBytes[]={0x48,0x8B,0xCB,0xE8,0xF4,0x39,0,0,0x48,0x8B,0xCB};         // mov rcx,rbx ; call 673AF0 ; mov rcx,rbx
inline constexpr U8 AddBytes[]={0x48,0x8B,0xC4,0x48,0x89,0x58,0x08,0x48,0x89,0x70,0x10,0x57,0x48,0x81,0xEC,0xE0,0,0,0};
inline constexpr UP RelayOffset=0xF800,RelayLimit=0x80;   // Core near page: sinner pages end at 0xF800; checked zero before writing
inline std::atomic<bool> gate{},startHook{},removeOk{},roster{};
inline std::atomic<unsigned> startCalls{},startLogs{},applyLogs{},seenLogs{};

struct Count {U32 n{};UP node{};};
// One walk of the live list (node +8 id, +0x38 next, +0x68 retired bits as AbilityRootRecovery) for a set of ids.
template<U32 N>inline bool Walk(UP chr,const U32 (&ids)[N],Count (&out)[N],bool* nearDeath=nullptr) noexcept {
 for(auto& c:out)c={};if(nearDeath)*nearDeath=false;
 __try {
  const UP m=Read<UP>(chr+0x190);if(!m||Read<UP>(m+0x10)!=chr)return false;
  unsigned guard=0;
  for(UP n=Read<UP>(m+8);n&&guard<4096;n=Read<UP>(n+0x38),++guard){
   if(Read<U32>(n+0x68)&0x80000003u)continue;
   const U32 id=Read<U32>(n+8);
   for(U32 i=0;i<N;++i)if(ids[i]==id){if(!out[i].node)out[i].node=n;++out[i].n;}
   if(nearDeath){const UP row=Read<UP>(n);if(row&&Read<std::uint16_t>(row+0x156)==NearDeathState)*nearDeath=true;}
  }
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline Count Find(UP chr,U32 id) noexcept {const U32 ids[1]={id};Count c[1];Walk(chr,ids,c);return c[0];}
struct Queue {UP q{};std::uint64_t count{};bool ok{};};
inline Queue ReadQueue() noexcept {
 Queue v;const UP w=Read<UP>(imageBase+0x3C0F0A8);v.q=w?Read<UP>(w+0x17538):0;
 if(v.q){v.count=Read<std::uint64_t>(v.q+0xC18,~std::uint64_t{});v.ok=v.count<=0x80;}
 return v;
}
inline U32 QueuedId(UP q,std::uint64_t i) noexcept {UP base=q+0x810;base+=static_cast<UP>((0-base)&3);return Read<U32>(base+i*8+4);}
// 1 = this id went into the send queue, 0 = nothing queued, -1 = unreadable / ambiguous.
inline int Sent(const Queue& a,const Queue& b,U32 id) noexcept {
 if(!a.ok||!b.ok||a.q!=b.q)return -1;
 if(b.count==a.count)return 0;
 const std::uint64_t from=b.count>a.count?a.count:0;
 for(std::uint64_t i=from;i<b.count;++i)if(QueuedId(b.q,i)==id)return 1;
 return b.count>a.count?0:-1;
}
inline int Session() noexcept {const UP s=Read<UP>(imageBase+0x3C21EC8);return s?Read<int>(s+0x10,-1):-1;}
inline int NoSync(UP node) noexcept {const UP row=node?Read<UP>(node):0;return row?((Read<U8>(row+0x259)&0x10)?1:0):-1;}
inline int Hp(UP chr) noexcept {const UP h=Read<UP>(Read<UP>(chr+0x1B8));return h?Read<int>(h+0x140,-1):-1;}
inline bool Live(UP chr) noexcept {   // same HP-block sanity check AbilityRootRecovery uses before its applies
 const UP h=Read<UP>(Read<UP>(chr+0x1B8));if(!h||Read<UP>(h+8)!=chr)return false;
 const int hp=Read<int>(h+0x140,-1),mx=Read<int>(h+0x144,-1);return hp>0&&mx>0&&hp<=mx;
}
inline void LogNode(UP chr,U32 id,const char* tag) noexcept {
 const auto c=Find(chr,id);float f[8]{};U32 flags=0;
 if(c.node){for(int i=0;i<8;++i)f[i]=Read<float>(c.node+0x10+4*i);flags=Read<U32>(c.node+0x68);}
 Log("RELIC_M0_NODE|%s|id=%u|count=%u|node=%p|f10..2c=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f|flags68=%08x",tag,id,c.n,reinterpret_cast<void*>(c.node),f[0],f[1],f[2],f[3],f[4],f[5],f[6],f[7],flags);
}
inline void ApplyLogged(UP chr,U32 id,const char* why) noexcept {
 const auto before=Find(chr,id);const auto qa=ReadQueue();
 __try {Fn<void(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(chr),static_cast<int>(id),false);}
 __except(EXCEPTION_EXECUTE_HANDLER){Log("RELIC_M0_APPLY_EXCEPTION|id=%u|why=%s",id,why);return;}
 const auto qb=ReadQueue();const auto after=Find(chr,id);
 if(applyLogs.fetch_add(1)<600)
  Log("RELIC_M0_APPLY|id=%u|why=%s|count=%u->%u|node=%p->%p|same_node=%u|queued=%d|queue=%llu->%llu|session=%d|nosync=%d|route=3C7FD0_false",
      id,why,before.n,after.n,reinterpret_cast<void*>(before.node),reinterpret_cast<void*>(after.node),unsigned(before.node&&before.node==after.node),
      Sent(qa,qb,id),qa.count,qb.count,Session(),NoSync(after.node?after.node:before.node));
}
inline void RemoveLogged(UP chr,U32 id,const char* why) noexcept {
 if(!removeOk.load()){Log("RELIC_M0_REMOVE_SKIPPED|id=%u|why=%s|remove_abi",id,why);return;}
 const auto before=Find(chr,id);const auto qa=ReadQueue();bool ok=false;
 __try {const UP m=Read<UP>(chr+0x190);ok=m&&Fn<bool(__fastcall*)(void*,int)>(RemoveRva)(reinterpret_cast<void*>(m),static_cast<int>(id));}
 __except(EXCEPTION_EXECUTE_HANDLER){Log("RELIC_M0_REMOVE_EXCEPTION|id=%u|why=%s",id,why);return;}
 const auto qb=ReadQueue();const auto after=Find(chr,id);
 Log("RELIC_M0_REMOVE|id=%u|why=%s|ok=%u|count=%u->%u|queued=%d|queue=%llu->%llu|session=%d|route=504E80",id,why,unsigned(ok),before.n,after.n,Sent(qa,qb,id),qa.count,qb.count,Session());
}
inline int Day() noexcept {
 abyss_flag_abi::Snapshot s{};if(!abyss_core_flags::SnapshotNow(s))return -1;
 if(abyss_flag_abi::Bit(s,7594)==1)return 3;if(abyss_flag_abi::Bit(s,7593)==1)return 2;if(abyss_flag_abi::Bit(s,7592)==1)return 1;return 0;
}

// ---- Native relics off, second layer: unequip every vessel with the game's own setter, original loadout recorded first ----
// Ritual data (PlayerGameData+0x6F8, m0 re/vessel):
// owner+8 shared vessel tree / owner+0x20 hero tree (node +0x20 hero byte, +0x29 preset index, +0x2C active vessel, +0x38 hero vessel tree);
// vessel node +0x1C key, +0x20 vessel id, +0x24[6] handles; presets aligned(owner+0x30)+i*0x50, count owner+0x1F78
// (+0 used, +1 hero, +0x2C vessel, +0x30[6] handles; left as they are: nothing can apply them once the ritual is closed).
// Ritual menu "remove" (0x922B80) = 0x1DFD80(owner,vessel,slot,&0,hero) + 0x1DEF10(owner,hero); preset apply (0x931380) then
// re-copies the active vessel into the equipped six (PlayerGameData+0x2F4) with 0x20D8B0(pg), the same copy the
// expedition setup (0x201040) makes. MSVC map: head+8 root, node +0 left / +0x10 right / +0x19 nil.
inline constexpr UP GdmRva=0x3C078D0,ItemTableRva=0x3C131C8,SetHandleRva=0x1DFD80,PresetMatchRva=0x1DEF10,ProducerRva=0x20D8B0,StatusPagesRva=0xA997CD;
inline constexpr U8 SetHandleBytes[]={0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x20,0x49,0x63,0xF8,0x49,0x8B,0xD9,0x44,0x0F,0xB6,0x44,0x24,0x50,0xE8,0x65,0x06,0,0};
inline constexpr U8 PresetMatchBytes[]={0x40,0x53,0x48,0x83,0xEC,0x20,0x4C,0x8B,0x41,0x20,0x49,0x8B,0xD8,0x49,0x8B,0x40,0x08,0x80,0x78,0x19,0x00};
inline constexpr U8 ProducerBytes[]={0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x6C,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x83,0xEC,0x50,0x33,0xDB,0x48,0x8D,0xA9,0xD8,0x01,0,0};
// MultiPlayerStatusDialog (in-match 状态): 0xA997B0 picks the PageCtrl frame 2+deep (frame N = N page dots; pages
// 15000 基本能力 / 17000 遗物 / 17500 深层的遗物, MenuPropertyLayoutParam). movzx edx,r8b ; add edx,2 -> mov edx,1.
inline constexpr U8 StatusPagesBytes[]={0x41,0x0F,0xB6,0xD0,0x83,0xC2,0x02,0x48,0x8D,0x4B,0x18,0xE8};
// the indicator alone left 左右 paging alive. The ctor 0xA975E0 registers pages with 0x93C4D0(list,functor): 基本 at
// 0xA98318, 遗物 at 0xA98347, 深层 at 0xA98380 only if [this+0x16E90] (else 0xA9D6A0(this+0x103C8,0) hides that view).
// The 遗物 registration block becomes the same hide for this+0x9900 and the deep test always takes the hide branch,
// so the page count (+0x170E8) is 1 and SetPage (0xA98D30) refuses page 1/2. rsi = this in both blocks.
inline constexpr UP RelicPageRva=0xA98329,DeepPageRva=0xA98353,HideViewRva=0xA9D6A0;
inline constexpr U8 RelicPageBytes[]={0x48,0x8D,0x05,0xC8,0x2B,0x1D,0x02,0x48,0x89,0x45,0x00,0x48,0x89,0x75,0x08,0x48,0x8D,0x45,0x00,
 0x48,0x89,0x45,0x38,0x48,0x8D,0x55,0x00,0x49,0x8B,0xCE,0xE8,0x84,0x41,0xEA,0xFF,0x80,0xBE,0x90,0x6E,0x01,0x00,0x00,0x74,0x32};
inline constexpr U8 DeepPageBytes[]={0x74,0x32,0x48,0x8D,0x45};   // je A98387 ; lea rax,[rbp+0] (5 bytes: Core patch minimum)
inline std::atomic<bool> unequipAbi{},statusPages{},statusPageList{};
struct Vessel {U8 hero{};U8 heroTree{};int id{};U32 h[6]{};UP node{};};
struct HeroCfg {U8 hero{};int active{};int preset{};};
struct Loadout {
 UP pg{},owner{};U8 current{};U32 equipped[6]{};U32 equippedAny{},configAny{},presetCount{},presetAny{};bool ok{};
 HeroCfg heroes[24]{};U32 heroCount{};Vessel vessels[160]{};U32 vesselCount{};
};
template<class F> bool ForEachNode(UP head,U32 cap,F&& f) noexcept {
 if(!head)return false;UP stack[64];int sp=0;U32 seen=0;UP n=Read<UP>(head+8);
 auto live=[&](UP x){return x&&x!=head&&!Read<U8>(x+0x19);};
 while(live(n)||sp){
  while(live(n)){if(sp>=64)return false;stack[sp++]=n;n=Read<UP>(n);}
  n=stack[--sp];if(++seen>cap)return false;f(n);n=Read<UP>(n+0x10);
 }
 return true;
}
inline bool AddVessels(Loadout& s,UP head,U8 hero,bool heroTree) noexcept {
 return ForEachNode(head,128,[&](UP n){
  if(s.vesselCount>=std::size(s.vessels))return;
  Vessel v;v.hero=hero;v.heroTree=heroTree?1:0;v.id=Read<int>(n+0x1C);v.node=n;
  if(Read<int>(n+0x20)!=v.id)return;
  for(int i=0;i<6;++i){v.h[i]=Read<U32>(n+0x24+4*i);if(v.h[i])++s.configAny;}
  s.vessels[s.vesselCount++]=v;
 });
}
inline bool TakeLoadout(Loadout& s) noexcept {
 s.ok=false;s.heroCount=s.vesselCount=s.equippedAny=s.configAny=s.presetCount=s.presetAny=0;
 __try {
  const UP g=Read<UP>(imageBase+GdmRva);s.pg=g?Read<UP>(g+8):0;if(!s.pg)return false;
  s.owner=Read<UP>(s.pg+0x6F8);if(!s.owner)return false;
  s.current=Read<U8>(s.pg+0xC7);
  for(int i=0;i<6;++i){s.equipped[i]=Read<U32>(s.pg+0x2F4+4*i);if(s.equipped[i])++s.equippedAny;}
  if(!AddVessels(s,Read<UP>(s.owner+8),s.current,false))return false;
  bool nested=true;
  const bool heroes=ForEachNode(Read<UP>(s.owner+0x20),32,[&](UP n){
   if(s.heroCount>=std::size(s.heroes))return;
   HeroCfg h;h.hero=Read<U8>(n+0x20);h.active=Read<int>(n+0x2C);h.preset=Read<signed char>(n+0x29);s.heroes[s.heroCount++]=h;
   nested&=AddVessels(s,Read<UP>(n+0x38),h.hero,true);
  });
  if(!heroes||!nested)return false;
  const int presets=Read<int>(s.owner+0x1F78);const UP base=s.owner+0x30+((0-(s.owner+0x30))&7);
  for(int i=0;i>=0&&i<presets&&i<128;++i){const UP p=base+UP(i)*0x50;if(!Read<U8>(p))continue;++s.presetCount;for(int k=0;k<6;++k)if(Read<U32>(p+0x30+4*k)){++s.presetAny;break;}}
  s.ok=true;return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool RelicItem(U32 handle,U32& id,int (&ae)[3],int (&curse)[3]) noexcept {
 id=0;for(int i=0;i<3;++i)ae[i]=curse[i]=-1;
 if(!handle||((handle>>28)&7)!=4||!(handle&0x800000u))return false;
 __try {
  const UP t=Read<UP>(imageBase+ItemTableRva);const U32 idx=handle&0xFFFF;if(!t||idx>=0x1400)return false;
  const UP item=Read<UP>(t+8+8*UP(idx));if(!item||Read<U32>(item+8)!=handle)return false;
  const U32 tagged=Read<U32>(item+0xC);if((tagged>>28)!=8)return false;id=tagged&0x0FFFFFFF;
  for(int i=0;i<3;++i){ae[i]=Read<int>(item+0x18+4*i);curse[i]=Read<int>(item+0x40+4*i);}
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Append-only, next to the DLL, one file per Seamless save lane (same lane rule as ExecutorVariantPreference).
inline bool RecordPath(wchar_t (&out)[4096]) noexcept {
 wchar_t dll[4096]{},seamless[4096]{},lane[128]{};
 if(!GetModuleFileNameW(moduleHandle,dll,4096))return false;wchar_t* leaf=wcsrchr(dll,L'\\');if(!leaf)return false;leaf[1]=0;
 const auto coop=GetModuleHandleW(L"nrsc.dll");
 if(coop&&GetModuleFileNameW(coop,seamless,4000)){wchar_t* q=wcsrchr(seamless,L'\\');if(q){q[1]=0;wcscat_s(seamless,L"nrsc_settings.ini");GetPrivateProfileStringW(L"SAVE",L"save_file_extension",L"",lane,128,seamless);}}
 bool safe=lane[0]!=0;for(const wchar_t* p=lane;*p;++p)if(!((*p>=L'a'&&*p<=L'z')||(*p>=L'A'&&*p<=L'Z')||(*p>=L'0'&&*p<=L'9')))safe=false;
 if(!safe)wcscpy_s(lane,L"local");
 return swprintf_s(out,L"%sRelicOriginalLoadout-%s.jsonl",dll,lane)>0;
}
struct Text {
 char* p{};std::size_t n{},cap{};bool ok{true};
 explicit Text(std::size_t c) noexcept:p(new(std::nothrow) char[c]),cap(c){ok=p!=nullptr;}
 ~Text(){delete[] p;}
 void add(const char* s) noexcept {if(!ok)return;const auto k=strlen(s);if(n+k>=cap){ok=false;return;}memcpy(p+n,s,k);n+=k;}
};
inline bool WriteRecord(const Loadout& s,const char* why) noexcept {
 Text j(262144);char b[512];
 SYSTEMTIME t;GetSystemTime(&t);
 sprintf_s(b,"{\"schema\":\"EldenNR.RelicOriginalLoadout.v1\",\"utc\":\"%04u-%02u-%02uT%02u:%02u:%02uZ\",\"why\":\"%s\",\"steam\":%llu,\"hero\":%u,\"equipped\":[",
  t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,why,sinner_native::SteamOf(LocalPlayer()),s.current);j.add(b);
 for(int i=0;i<6;++i){sprintf_s(b,"%s%u",i?",":"",s.equipped[i]);j.add(b);}
 j.add("],\"heroes\":[");
 for(U32 i=0;i<s.heroCount;++i){sprintf_s(b,"%s{\"hero\":%u,\"vessel\":%d,\"preset\":%d}",i?",":"",s.heroes[i].hero,s.heroes[i].active,s.heroes[i].preset);j.add(b);}
 j.add("],\"vessels\":[");
 bool first=true;
 for(U32 i=0;i<s.vesselCount;++i){const auto& v=s.vessels[i];bool any=false;for(U32 h:v.h)any|=h!=0;if(!any)continue;
  sprintf_s(b,"%s{\"vessel\":%d,\"tree\":\"%s\",\"hero\":%u,\"slots\":[",first?"":",",v.id,v.heroTree?"hero":"shared",v.hero);j.add(b);first=false;
  for(int k=0;k<6;++k){U32 id;int ae[3],cu[3];const bool ok=RelicItem(v.h[k],id,ae,cu);
   sprintf_s(b,"%s{\"handle\":%u,\"antique\":%u,\"ok\":%d,\"ae\":[%d,%d,%d],\"curse\":[%d,%d,%d]}",k?",":"",v.h[k],id,ok?1:0,ae[0],ae[1],ae[2],cu[0],cu[1],cu[2]);j.add(b);}
  j.add("]}");
 }
 sprintf_s(b,"],\"presets\":%u,\"presets_with_relics\":%u,\"presets_kept\":1}\r\n",s.presetCount,s.presetAny);j.add(b);
 if(!j.ok)return false;
 wchar_t path[4096]{};if(!RecordPath(path))return false;
 HANDLE h=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_WRITE_THROUGH,nullptr);
 if(h==INVALID_HANDLE_VALUE)return false;
 DWORD n=0;const bool ok=WriteFile(h,j.p,static_cast<DWORD>(j.n),&n,nullptr)&&n==j.n&&FlushFileBuffers(h);CloseHandle(h);
 return ok;
}
inline U32 UnequipAll(const Loadout& s,U32& failed) noexcept {
 U32 cleared=0;failed=0;const int zero=0;
 using SetFn=void(__fastcall*)(UP,int,int,const int*,U32);
 for(U32 i=0;i<s.vesselCount;++i){const auto& v=s.vessels[i];
  for(int k=0;k<6;++k){if(!v.h[k])continue;
   __try {Fn<SetFn>(SetHandleRva)(s.owner,v.id,k,&zero,v.hero);}__except(EXCEPTION_EXECUTE_HANDLER){++failed;continue;}
   if(Read<U32>(v.node+0x24+4*k,~0u)==0)++cleared;else ++failed;
  }
 }
 __try {
  for(U32 i=0;i<s.heroCount;++i)Fn<void(__fastcall*)(UP,U32)>(PresetMatchRva)(s.owner,s.heroes[i].hero);
  Fn<void(__fastcall*)(UP)>(ProducerRva)(s.pg);
 }__except(EXCEPTION_EXECUTE_HANDLER){++failed;}
 return cleared;
}
// why = "hub" (once per hub visit and every 10 s there) or "sortie" (first expedition poll: the six must be empty).
inline void NativeRelicsOff(const char* why) noexcept {
 Loadout* s=new(std::nothrow) Loadout{};if(!s)return;
 if(!TakeLoadout(*s)){Log("RELIC_M0_UNEQUIP|why=%s|read=0",why);delete s;return;}
 const bool sortie=why[0]=='s';
 if(!s->configAny&&!s->equippedAny){
  if(sortie)Log("RELIC_M0_SORTIE_SLOTS|equipped=0|config=0|vessels=%u|heroes=%u",s->vesselCount,s->heroCount);
  delete s;return;
 }
 if(!unequipAbi.load()){Log("RELIC_M0_UNEQUIP|why=%s|abi=0|config=%u|equipped=%u|left_alone",why,s->configAny,s->equippedAny);delete s;return;}
 const bool recorded=WriteRecord(*s,why);
 if(!recorded){Log("RELIC_M0_UNEQUIP|why=%s|record=0|config=%u|equipped=%u|not_cleared",why,s->configAny,s->equippedAny);delete s;return;}
 U32 failed=0;const U32 cleared=UnequipAll(*s,failed);
 const U32 beforeConfig=s->configAny,beforeEquipped=s->equippedAny;
 TakeLoadout(*s);
 Log("RELIC_M0_UNEQUIP|why=%s|record=1|config=%u->%u|equipped=%u->%u|cleared=%u|failed=%u|vessels=%u|heroes=%u|presets=%u(with_relics=%u,kept)|route=1DFD80+1DEF10+20D8B0",
     why,beforeConfig,s->configAny,beforeEquipped,s->equippedAny,cleared,failed,s->vesselCount,s->heroCount,s->presetCount,s->presetAny);
 delete s;
}

bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) noexcept {
 (void)memory;(void)start;   // no relay in the Core near page any more
 const bool gateExact=ExactGuard(GateRva,GateBytes,sizeof GateBytes),gateImm=ExactGuard(GateRva,GateBytes,7);   // mov edx,18h ; xor bl,bl
 {const U8* g=reinterpret_cast<const U8*>(imageBase+GateRva);
  Log("RELIC_M0_GATE_BYTES|exact=%u|imm=%u|%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",unsigned(gateExact),unsigned(gateImm),g[0],g[1],g[2],g[3],g[4],g[5],g[6],g[7],g[8],g[9],g[10],g[11]);}
 // every Core patch must be >=5 bytes with equal before/after, or the whole Core install is rejected (1-byte je->jmp killed 永夜/深渊 sortie)
 if(gateImm){Patch p;p.address=imageBase+GateRva;p.before={0xBA,0x18,0,0,0};p.after={0xBA,0,0,0,0};patches.push_back(p);gate=true;}   // only on the vanilla 18h; the live 30h belongs to someone else
 if(ExactGuard(StatusPagesRva,StatusPagesBytes,sizeof StatusPagesBytes)){Patch p;p.address=imageBase+StatusPagesRva;p.before={0x41,0x0F,0xB6,0xD0,0x83,0xC2,0x02};p.after={0xBA,0x01,0,0,0,0x90,0x90};patches.push_back(p);statusPages=true;}
 if(statusPages&&ExactGuard(RelicPageRva,RelicPageBytes,sizeof RelicPageBytes)&&ExactGuard(DeepPageRva,DeepPageBytes,sizeof DeepPageBytes)){
  const auto rel=static_cast<std::int32_t>(static_cast<std::int64_t>(HideViewRva)-static_cast<std::int64_t>(RelicPageRva+14));
  Patch a;a.address=imageBase+RelicPageRva;a.before.assign(RelicPageBytes,RelicPageBytes+16);
  a.after={0x33,0xD2,0x48,0x8D,0x8E,0x00,0x99,0x00,0x00,0xE8,0,0,0,0,0xEB,0x13};          // xor edx,edx ; lea rcx,[rsi+9900h] ; call A9D6A0 ; jmp A9834C
  memcpy(a.after.data()+10,&rel,4);patches.push_back(a);
  Patch b;b.address=imageBase+DeepPageRva;b.before.assign(DeepPageBytes,DeepPageBytes+sizeof DeepPageBytes);b.after=b.before;b.after[0]=0xEB;patches.push_back(b);   // je -> jmp: 深层 never registered, view hidden
  statusPageList=true;
 }
 unequipAbi=ExactGuard(SetHandleRva,SetHandleBytes,sizeof SetHandleBytes)&&ExactGuard(PresetMatchRva,PresetMatchBytes,sizeof PresetMatchBytes)&&ExactGuard(ProducerRva,ProducerBytes,sizeof ProducerBytes);
 removeOk=sinner_native::Same(sinner_native::RemoveEffectRva,sinner_native::RemoveEffectBytes,sizeof sinner_native::RemoveEffectBytes);
 roster=sinner_native::RosterAbi()&&sinner_native::Abi()==0;
 Log("RELIC_M0_PREPARE|v5|native_relic_gate=%u|unequip=%u|status_relic_pages_off=%u|page_list_one=%u|start_hook=%u|remove=%u|roster=%u|lines=%u|test_only=1",unsigned(gate.load()),unsigned(unequipAbi.load()),unsigned(statusPages.load()),unsigned(statusPageList.load()),unsigned(startHook.load()),unsigned(removeOk.load()),unsigned(roster.load()),LineCount);
 return true;
}

struct State {
 UP player{},data{};bool hub{true},dying{},fired{},charge{},ctrlLogged{},readyRejected{};int day{-1};
 std::uint64_t lastPoll{},firstApply{},lastBeat{},lastPeer{},nearAt{},dupBase{},lastRevive{},lastHubCheck{},liveAt{},lastWait{},nextApply{},sortieAt{};
 U32 failStreak{};bool sortieChecked{};
 U32 want{},have{},missing{},dupStage{},revives{},readyTries{};std::array<U8,WatchCount> seen{};
 std::array<UP,8> peer{};std::array<U32,8> peerHave{};
};
inline State st{};
inline void Peers(std::uint64_t now) noexcept {
 if(!roster.load()||now-st.lastPeer<5000)return;st.lastPeer=now;
 UP mates[8]{};const U32 n=sinner_native::Teammates(sinner_native::World(),mates,8);
 U32 ids[LineCount];for(U32 i=0;i<LineCount;++i)ids[i]=Lines[i].id;
 for(U32 k=0;k<n;++k){
  Count c[LineCount];if(!Walk(mates[k],ids,c))continue;
  U32 have=0,mask=0;for(U32 i=0;i<LineCount;++i)if(c[i].n){++have;mask|=1u<<i;}
  U32 slot=8;for(U32 j=0;j<8;++j)if(st.peer[j]==mates[k]){slot=j;break;}
  if(slot==8)for(U32 j=0;j<8;++j)if(!st.peer[j]){slot=j;st.peer[j]=mates[k];st.peerHave[j]=~0u;break;}
  if(slot<8&&st.peerHave[slot]!=mask){st.peerHave[slot]=mask;
   Log("RELIC_M0_PEER|chr=%p|steam=%llu|want=%u|have=%u|mask=%x|note=want_if_peer_runs_M0",reinterpret_cast<void*>(mates[k]),sinner_native::SteamOf(mates[k]),LineCount,have,mask);}
 }
}
inline void NearDeath(UP chr,std::uint64_t now) noexcept {
 const U32 ids[3]={ReviveReady,6999500,102120};Count c[3];bool dyingNow=false;if(!Walk(chr,ids,c,&dyingNow))return;
 if(dyingNow&&!st.dying){
  st.dying=true;st.nearAt=now;st.revives=0;
  Log("RELIC_M0_NEAR_DEATH|charge=%u|day=%d|hp=%d|ready540155=%u|solo6999500=%u|nightboss102120=%u",unsigned(st.charge),st.day,Hp(chr),c[0].n,c[1].n,c[2].n);
  if(st.charge){st.charge=false;st.fired=true;}
 }else if(!dyingNow&&st.dying){
  st.dying=false;
  Log("RELIC_M0_NEAR_DEATH_END|ms=%llu|hp=%d|fired=%u|applied=%u|solo6999500=%u",now-st.nearAt,Hp(chr),unsigned(st.fired),st.revives,c[1].n);
  st.fired=false;
 }
 // 540150 lasts 0 s and HKS polls it every near-death frame: re-apply a few times in case one is missed.
 if(st.dying&&st.fired&&st.revives<8&&(st.revives==0||now-st.lastRevive>=250)){st.lastRevive=now;++st.revives;ApplyLogged(chr,ReviveTrigger,"near_death");}
}
inline void DupProbe(UP chr,std::uint64_t now) noexcept {
 if(!st.firstApply||now-st.firstApply<30000||st.dupStage>=7)return;
 if(!st.dupStage){st.dupStage=1;st.dupBase=now;ApplyLogged(chr,DupRow,"dup_first");LogNode(chr,DupRow,"dup_first");return;}
 const auto t=now-st.dupBase;
 if(st.dupStage==1&&t>=3000){LogNode(chr,DupRow,"dup_before_again");ApplyLogged(chr,DupRow,"dup_again");LogNode(chr,DupRow,"dup_after_again");st.dupStage=2;}
 else if(st.dupStage==2&&t>=11500){Log("RELIC_M0_DUP_RESULT|t=11.5s|present=%u|meaning=1_renewed_by_second_apply",Find(chr,DupRow).n);st.dupStage=3;}
 else if(st.dupStage==3&&t>=14000){Log("RELIC_M0_DUP_RESULT|t=14s|present=%u|meaning=0_expired_10s_after_second_apply",Find(chr,DupRow).n);st.dupStage=4;}
 else if(st.dupStage==4&&t>=16000){ApplyLogged(chr,Lines[0].id,"dup_permanent");st.dupStage=5;}
 else if(st.dupStage==5&&t>=18000){ApplyLogged(chr,DupRow,"remove_setup");st.dupStage=6;}
 else if(st.dupStage==6&&t>=19000){RemoveLogged(chr,DupRow,"remove_probe");st.dupStage=7;}
}
void Tick(UP data,UP chr,std::uint64_t now) noexcept {
 if(chr!=st.player||data!=st.data){
  Log("RELIC_M0_OWNER|player=%p->%p|data=%p->%p|day=%d|charge=%u",reinterpret_cast<void*>(st.player),reinterpret_cast<void*>(chr),reinterpret_cast<void*>(st.data),reinterpret_cast<void*>(data),st.day,unsigned(st.charge));
  st.player=chr;st.data=data;st.ctrlLogged=false;st.dying=false;st.fired=false;st.seen.fill(0);st.want=st.have=~0u;st.readyRejected=false;st.readyTries=0;
  st.liveAt=0;st.nextApply=0;st.failStreak=0;st.sortieAt=now;   // a rebuilt player waits for the live world again
 }
 if(quest::atHub.load()){
  if(!st.hub){
   U32 removed=0;for(const auto& l:Lines)if(Find(chr,l.id).n){RemoveLogged(chr,l.id,"hub");++removed;}
   for(U32 id:{StartRow,ReviveReady,DupRow})if(Find(chr,id).n){RemoveLogged(chr,id,"hub");++removed;}
   Log("RELIC_M0_HUB|removed=%u",removed);
  }
  if(!st.hub||now-st.lastHubCheck>=10000){st.lastHubCheck=now;NativeRelicsOff("hub");}
  st.hub=true;st.day=-1;st.charge=false;st.firstApply=0;st.dupStage=0;st.liveAt=0;st.sortieChecked=false;return;
 }
 if(st.hub){st.hub=false;st.sortieAt=now;Log("RELIC_M0_EXPEDITION|start_hook_calls=%u",startCalls.load());}
 if(now-st.lastPoll<250)return;st.lastPoll=now;
 // nothing touches the player until the world is live. applied from the first frame of the sortie load
 // (20 calls/s, every one rejected) and the player never finished loading; stalled the same way after one apply
 // at 0x6700F7. Live = a day flag (7592.., mirrored by EMEVD, so the map runs) + a sane HP block, then 3 s settle.
 const int dayNow=Day();
 if(!st.liveAt){
  const int hp=Hp(chr);const bool live=dayNow>=1&&Live(chr);
  if(!live){if(now-st.lastWait>=5000){st.lastWait=now;Log("RELIC_M0_WAIT|day=%d|hp=%d|since_ms=%llu",dayNow,hp,now-st.sortieAt);}return;}
  st.liveAt=now;Log("RELIC_M0_LIVE|day=%d|hp=%d|after_ms=%llu",dayNow,hp,now-st.sortieAt);
 }
 if(now-st.liveAt<3000)return;
 if(!st.sortieChecked){st.sortieChecked=true;NativeRelicsOff("sortie");}
 NearDeath(chr,now);
 if(!st.ctrlLogged){
  st.ctrlLogged=true;const UP ctrl=Read<UP>(chr+0x650),equip=ctrl?Read<UP>(ctrl+0x28):0;U32 h[6]{};
  for(int i=0;i<6;++i)h[i]=equip?Read<U32>(equip+0x84+4*i):0;
  Log("RELIC_M0_NATIVE_CTRL|ctrl=%p|slot_count=%u|gate=%u|equipped_handles=%08x,%08x,%08x,%08x,%08x,%08x",reinterpret_cast<void*>(ctrl),ctrl?Read<U32>(ctrl+0x20):~0u,unsigned(gate.load()),h[0],h[1],h[2],h[3],h[4],h[5]);
 }
 U32 ids[LineCount+2];for(U32 i=0;i<LineCount;++i)ids[i]=Lines[i].id;ids[LineCount]=StartRow;ids[LineCount+1]=ReviveReady;
 Count c[LineCount+2];if(!Walk(chr,ids,c))return;
 if(now>=st.nextApply){
  bool rejected=false;
  for(U32 i=0;i<LineCount;++i)if(!c[i].n){ApplyLogged(chr,Lines[i].id,st.firstApply?"missing":"sortie");c[i]=Find(chr,Lines[i].id);if(!c[i].n)rejected=true;}
  if(rejected){   // the game said no: back off 1,2,4,8 s instead of hammering it every 250 ms
   ++st.failStreak;const U32 s=st.failStreak<4?st.failStreak:4;std::uint64_t d=1000ull<<s>>1;if(d>10000)d=10000;st.nextApply=now+d;
   if(st.failStreak==1||st.failStreak%10==0)Log("RELIC_M0_APPLY_REJECTED|streak=%u|retry_ms=%llu|day=%d|hp=%d",st.failStreak,d,dayNow,Hp(chr));
  }else st.failStreak=0;
 }
 if(!st.firstApply)st.firstApply=now;
 const int day=dayNow;
 if(day>0&&day!=st.day){st.day=day;st.charge=true;st.readyRejected=false;st.readyTries=0;Log("RELIC_M0_REVIVE_DAY|day=%d|charge=1",day);}
 if(st.charge&&!c[LineCount+1].n&&!st.readyRejected){
  ApplyLogged(chr,ReviveReady,"revive_ready");c[LineCount+1]=Find(chr,ReviveReady);
  if(!c[LineCount+1].n&&++st.readyTries>=3){st.readyRejected=true;Log("RELIC_M0_REVIVE_READY_REJECTED|id=%u|targets_pc_deceased_only|core_trigger_still_armed",ReviveReady);}
 }else if(!st.charge&&c[LineCount+1].n&&!st.dying)RemoveLogged(chr,ReviveReady,"revive_spent");
 U32 want=LineCount,have=0,missing=0;
 for(U32 i=0;i<LineCount;++i){if(c[i].n)++have;else missing|=1u<<i;}
 if(want!=st.want||have!=st.have||missing!=st.missing||now-st.lastBeat>=30000){
  st.want=want;st.have=have;st.missing=missing;st.lastBeat=now;
  Log("RELIC_M0_HAVE|want=%u|have=%u|missing=%x|start2101=%u|day=%d|charge=%u|ready540155=%u|session=%d|start_calls=%u",want,have,missing,c[LineCount].n,st.day,unsigned(st.charge),c[LineCount+1].n,Session(),startCalls.load());
 }
 Count w[WatchCount];if(Walk(chr,Watch,w))for(U32 i=0;i<WatchCount;++i){const U8 on=w[i].n?1:0;
  if(on!=st.seen[i]){st.seen[i]=on;if(seenLogs.fetch_add(1)<400)Log("RELIC_M0_SEEN|id=%u|on=%u|count=%u|hp=%d",Watch[i],on,w[i].n,Hp(chr));}}
 Peers(now);
 DupProbe(chr,now);
}
} // namespace relic_m0

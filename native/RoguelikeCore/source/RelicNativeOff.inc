// 遗物大改: native relics off, taken verbatim from M0 (RelicDirectM0.h). Included inside namespace relic_sys.
// ---- Native relics off, second layer: unequip every vessel with the game's own setter, original loadout recorded first ----
// Ritual data (PlayerGameData+0x6F8, m0 re/vessel):
// owner+8 shared vessel tree / owner+0x20 hero tree (node +0x20 hero byte, +0x29 preset index, +0x2C active vessel, +0x38 hero vessel tree);
// vessel node +0x1C key, +0x20 vessel id, +0x24[6] handles; presets aligned(owner+0x30)+i*0x50, count owner+0x1F78
// (+0 used, +1 hero, +0x2C vessel, +0x30[6] handles; deleted with the game's own delete, see DeletePresetRva).
// Ritual menu "remove" (0x922B80) = 0x1DFD80(owner,vessel,slot,&0,hero) + 0x1DEF10(owner,hero); preset apply (0x931380) then
// re-copies the active vessel into the equipped six (PlayerGameData+0x2F4) with 0x20D8B0(pg), the same copy the
// expedition setup (0x201040) makes. MSVC map: head+8 root, node +0 left / +0x10 right / +0x19 nil.
inline constexpr UP ItemTableRva=0x3C131C8,SetHandleRva=0x1DFD80,PresetMatchRva=0x1DEF10,ProducerRva=0x20D8B0,StatusPagesRva=0xA997CD;
inline constexpr U8 SetHandleBytes[]={0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x20,0x49,0x63,0xF8,0x49,0x8B,0xD9,0x44,0x0F,0xB6,0x44,0x24,0x50,0xE8,0x65,0x06,0,0};
inline constexpr U8 PresetMatchBytes[]={0x40,0x53,0x48,0x83,0xEC,0x20,0x4C,0x8B,0x41,0x20,0x49,0x8B,0xD8,0x49,0x8B,0x40,0x08,0x80,0x78,0x19,0x00};
inline constexpr U8 ProducerBytes[]={0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x6C,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x83,0xEC,0x50,0x33,0xDB,0x48,0x8D,0xA9,0xD8,0x01,0,0};
//(the 方案 still showed on the native loading screen): each used preset goes with the ritual's own delete
// 0x1DFEB0(owner,index) -> bool: +0 used/hero word 0, +0x2C vessel -1, +0x30[6] handles 0, +0x48 0, then the re-sort 0x1E17A0
// (the name at +4 stays, as the game leaves it). Recorded first (raw 0x50 bytes + its relics); the save is backed up as well.
inline constexpr UP DeletePresetRva=0x1DFEB0;
inline constexpr U8 DeletePresetBytes[]={0x48,0x83,0xEC,0x48,0x85,0xD2,0x78,0x6A,0x3B,0x91,0x78,0x1F,0x00,0x00,0x7D,0x62,0xE9,0x2A,0xA3,0xC5,0x06};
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
inline std::atomic<bool> unequipAbi{},statusPages{},statusPageList{},presetAbi{};
struct Vessel {U8 hero{};U8 heroTree{};int id{};U32 h[6]{};UP node{};};
struct HeroCfg {U8 hero{};int active{};int preset{};};
struct PresetRec {int index{};U8 hero{};int vessel{};U32 h[6]{};U8 raw[0x50]{};};   // a used preset as it was
struct Loadout {
 UP pg{},owner{};U8 current{};U32 equipped[6]{};U32 equippedAny{},configAny{},presetCount{},presetAny{};bool ok{};
 HeroCfg heroes[24]{};U32 heroCount{};Vessel vessels[160]{};U32 vesselCount{};PresetRec presets[128]{};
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
  for(int i=0;i>=0&&i<presets&&i<128;++i){const UP p=base+UP(i)*0x50;if(!Read<U8>(p))continue;
   auto& r=s.presets[s.presetCount++];r.index=i;r.hero=Read<U8>(p+1);r.vessel=Read<int>(p+0x2C);for(int k=0;k<0x50;++k)r.raw[k]=Read<U8>(p+k);
   bool any=false;for(int k=0;k<6;++k){r.h[k]=Read<U32>(p+0x30+4*k);any|=r.h[k]!=0;}if(any)++s.presetAny;}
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
 Text j(524288);char b[512];   // + the 方案
 SYSTEMTIME t;GetSystemTime(&t);
 sprintf_s(b,"{\"schema\":\"EldenNR.RelicOriginalLoadout.v1\",\"utc\":\"%04u-%02u-%02uT%02u:%02u:%02uZ\",\"why\":\"%s\",\"steam\":%llu,\"hero\":%u,\"equipped\":[",
  t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,why,[]{const auto v=LocalSteam();return v==~0ull?0ull:v;}(),s.current);j.add(b);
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
 j.add("],\"preset_list\":[");   // what the delete below takes
 for(U32 i=0;i<s.presetCount;++i){const auto& r=s.presets[i];
  sprintf_s(b,"%s{\"index\":%d,\"hero\":%u,\"vessel\":%d,\"raw\":\"",i?",":"",r.index,r.hero,r.vessel);j.add(b);
  for(int k=0;k<0x50;++k){sprintf_s(b,"%02x",r.raw[k]);j.add(b);}
  j.add("\",\"slots\":[");
  for(int k=0;k<6;++k){U32 id;int ae[3],cu[3];const bool ok=RelicItem(r.h[k],id,ae,cu);
   sprintf_s(b,"%s{\"handle\":%u,\"antique\":%u,\"ok\":%d,\"ae\":[%d,%d,%d],\"curse\":[%d,%d,%d]}",k?",":"",r.h[k],id,ok?1:0,ae[0],ae[1],ae[2],cu[0],cu[1],cu[2]);j.add(b);}
  j.add("]}");
 }
 sprintf_s(b,"],\"presets\":%u,\"presets_with_relics\":%u,\"presets_deleted\":%u}\r\n",s.presetCount,s.presetAny,presetAbi.load()?1u:0u);j.add(b);
 if(!j.ok)return false;
 auto put=[&](const wchar_t* path)->bool{
  HANDLE h=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_WRITE_THROUGH,nullptr);
  if(h==INVALID_HANDLE_VALUE)return false;
  DWORD n=0;const bool ok=WriteFile(h,j.p,static_cast<DWORD>(j.n),&n,nullptr)&&n==j.n&&FlushFileBuffers(h);CloseHandle(h);
  return ok;
 };
 wchar_t path[4096]{};if(!RecordPath(path))return false;
 if(put(path))return true;
 // the DLL's folder may not be writable; the same file under %APPDATA%\EldenNR-RelicRecords instead
 wchar_t app[MAX_PATH]{},alt[4096]{};const wchar_t* leaf=wcsrchr(path,L'\\');
 if(!leaf||!GetEnvironmentVariableW(L"APPDATA",app,MAX_PATH))return false;
 swprintf_s(alt,L"%s\\EldenNR-RelicRecords",app);CreateDirectoryW(alt,nullptr);wcscat_s(alt,leaf);
 return put(alt);
}
inline U32 UnequipAll(const Loadout& s,U32& failed,U32& deleted) noexcept {
 U32 cleared=0;failed=0;deleted=0;const int zero=0;
 using SetFn=void(__fastcall*)(UP,int,int,const int*,U32);
 for(U32 i=0;i<s.vesselCount;++i){const auto& v=s.vessels[i];
  for(int k=0;k<6;++k){if(!v.h[k])continue;
   __try {Fn<SetFn>(SetHandleRva)(s.owner,v.id,k,&zero,v.hero);}__except(EXCEPTION_EXECUTE_HANDLER){++failed;continue;}
   if(Read<U32>(v.node+0x24+4*k,~0u)==0)++cleared;else ++failed;
  }
 }
 if(presetAbi.load()){   // the 方案, before the match so no hero keeps a deleted one
  const UP base=s.owner+0x30+((0-(s.owner+0x30))&7);
  for(U32 i=0;i<s.presetCount;++i){
   __try {Fn<bool(__fastcall*)(UP,int)>(DeletePresetRva)(s.owner,s.presets[i].index);}__except(EXCEPTION_EXECUTE_HANDLER){++failed;continue;}
   if(Read<U8>(base+UP(s.presets[i].index)*0x50,1)==0)++deleted;else ++failed;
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
 if(!TakeLoadout(*s)){Log("RELIC_UNEQUIP|why=%s|read=0",why);delete s;return;}
 const bool sortie=why[0]=='s';
 if(!s->configAny&&!s->equippedAny&&!(presetAbi.load()&&s->presetCount)){   // 方案 alone count too
  if(sortie)Log("RELIC_SORTIE_SLOTS|equipped=0|config=0|vessels=%u|heroes=%u",s->vesselCount,s->heroCount);
  delete s;return;
 }
 if(!unequipAbi.load()){Log("RELIC_UNEQUIP|why=%s|abi=0|config=%u|equipped=%u|left_alone",why,s->configAny,s->equippedAny);delete s;return;}
 //a record that can't be written no longer keeps the native relics on; the old
 // relics are void anyway and the sale backs the saves up. Only an unexpected game build (abi=0 above) leaves them alone.
 const bool recorded=WriteRecord(*s,why);
 if(!recorded)Log("RELIC_UNEQUIP|why=%s|record=0|config=%u|equipped=%u|clearing_anyway",why,s->configAny,s->equippedAny);
 U32 failed=0,deleted=0;const U32 cleared=UnequipAll(*s,failed,deleted);
 const U32 beforeConfig=s->configAny,beforeEquipped=s->equippedAny,beforePresets=s->presetCount,beforePresetAny=s->presetAny;
 TakeLoadout(*s);
 Log("RELIC_UNEQUIP|why=%s|record=%u|config=%u->%u|equipped=%u->%u|cleared=%u|failed=%u|vessels=%u|heroes=%u|presets=%u->%u(with_relics=%u)|deleted=%u|route=1DFD80+1DFEB0+1DEF10+20D8B0",
     why,recorded?1u:0u,beforeConfig,s->configAny,beforeEquipped,s->equippedAny,cleared,failed,s->vesselCount,s->heroCount,beforePresets,s->presetCount,beforePresetAny,deleted);
 delete s;
}

// HeroSelectDialog (0x9D60C0) -> HeroSelectDetailViewParts (0x9D3830) at dlg+0x1918.
// Only change the view arguments. As in training (0xABB1A8), r9b=0 skips the two Antique
// pages (+0x7388, 0x9D3BC7) and takes the native hide at 0x9D3D97 for Details/Antique
// (+0x7390, line, stand and six slots) and the separate status scene (+0x7560).
// Keep SkillUlt (+0x4F8) and the normal show/hide cycle. The previous display mode in dil
// is 0/1/2 or FF (hidden). Passing 1/2 to a one-page list would start on a missing page.
// Don't change dlg+0x17A8, the selected vessels, or the shared stand renderer 0x8973A0.
inline void PrepareHeroSelectRelicsOff(std::vector<Patch>& patches) noexcept {
 constexpr UP site=0x9D63E1;
 constexpr U8 original[]={
  0x80,0x7C,0x24,0x40,0x02, 0x0F,0x95,0xC0, 0x48,0x8D,0x8E,0x18,0x19,0,0,
  0x88,0x44,0x24,0x28, 0x88,0x5C,0x24,0x20, 0x45,0x0F,0xB6,0xCC, 0x44,0x0F,0xB6,0xC7,
  0x49,0x8B,0xD5, 0xE8,0x28,0xD4,0xFF,0xFF};
 constexpr U8 pages[]={0x41,0x80,0xBC,0x24,0x88,0x73,0,0,0, 0x0F,0x84,0xE0,0,0,0};
 constexpr U8 hide[]={
  0x80,0x7C,0x24,0x38,0,0x75,0x27,0x33,0xD2, 0x49,0x8D,0x8C,0x24,0x90,0x73,0,0, 0xE8,0xC3,0x39,0xDA,0xFF,
  0x49,0x8D,0x8C,0x24,0x60,0x75,0,0,0x33,0xD2, 0xE8,0x14,0xE2,0xDB,0xFF};
 const bool callOk=ExactGuard(site,original,sizeof original);
 const bool pagesOk=ExactGuard(0x9D3BC7,pages,sizeof pages);
 const bool hideOk=ExactGuard(0x9D3D97,hide,sizeof hide);
 if(!callOk||!pagesOk||!hideOk){
  Log("RELIC_HERO_SELECT|guard_mismatch|call=%u|pages=%u|hide=%u|no_patch",unsigned(callOk),unsigned(pagesOk),unsigned(hideOk));return;
 }
 constexpr U8 args[]={
  0x0F,0x95,0x44,0x24,0x28,       // setne [rsp+28h] directly, saving two bytes
  0x48,0x8D,0x8E,0x18,0x19,0,0,   // lea rcx,[rsi+1918h]
  0x88,0x5C,0x24,0x20,            // mov [rsp+20h],bl
  0x45,0x33,0xC9,                 // xor r9d,r9d
  0x0F,0xBA,0xE7,0x07,0x45,0x1B,0xC0}; // bt edi,7 / sbb r8d,r8d: FF stays hidden, 0/1/2 -> 0
 static_assert(5+sizeof args+8==sizeof original); // keep cmp and mov rdx,r13 / call intact
 Patch p;p.address=imageBase+site+5;p.before.assign(original+5,original+5+sizeof args);
 p.after.assign(args,args+sizeof args);patches.push_back(p);
 Log("RELIC_HERO_SELECT|prepared|rva=9D63E6");
}

// status page / page list / unequip guards
inline bool PrepareNativeOff(std::vector<Patch>& patches) noexcept {
 PrepareHeroSelectRelicsOff(patches);
 if(ExactGuard(StatusPagesRva,StatusPagesBytes,sizeof StatusPagesBytes)){Patch p;p.address=imageBase+StatusPagesRva;p.before={0x41,0x0F,0xB6,0xD0,0x83,0xC2,0x02};p.after={0xBA,0x01,0,0,0,0x90,0x90};patches.push_back(p);statusPages=true;}
 if(statusPages&&ExactGuard(RelicPageRva,RelicPageBytes,sizeof RelicPageBytes)&&ExactGuard(DeepPageRva,DeepPageBytes,sizeof DeepPageBytes)){
  const auto rel=static_cast<std::int32_t>(static_cast<std::int64_t>(HideViewRva)-static_cast<std::int64_t>(RelicPageRva+14));
  Patch a;a.address=imageBase+RelicPageRva;a.before.assign(RelicPageBytes,RelicPageBytes+16);
  a.after={0x33,0xD2,0x48,0x8D,0x8E,0x00,0x99,0x00,0x00,0xE8,0,0,0,0,0xEB,0x13};
  memcpy(a.after.data()+10,&rel,4);patches.push_back(a);
  Patch b;b.address=imageBase+DeepPageRva;b.before.assign(DeepPageBytes,DeepPageBytes+sizeof DeepPageBytes);b.after=b.before;b.after[0]=0xEB;patches.push_back(b);
  statusPageList=true;
 }
 unequipAbi=ExactGuard(SetHandleRva,SetHandleBytes,sizeof SetHandleBytes)&&ExactGuard(PresetMatchRva,PresetMatchBytes,sizeof PresetMatchBytes)&&ExactGuard(ProducerRva,ProducerBytes,sizeof ProducerBytes);
 presetAbi=unequipAbi.load()&&ExactGuard(DeletePresetRva,DeletePresetBytes,sizeof DeletePresetBytes);
 Log("RELIC_NATIVE_OFF_PREPARE|unequip=%u|preset_delete=%u|status_relic_pages_off=%u|page_list_one=%u",unsigned(unequipAbi.load()),unsigned(presetAbi.load()),unsigned(statusPages.load()),unsigned(statusPageList.load()));
 return true;
}

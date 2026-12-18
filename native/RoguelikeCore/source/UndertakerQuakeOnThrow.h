#pragma once
// NightCurse 震地 on throw.
// Until the ground crack rode a native 2103 route (1260132 / 1260136: the hit puts 1260133 / 1260135 on the attacker), so it
// needed a hit with HP damage. Now c0000.hks still holds 1260132 (holy) / 1260136 (crimson) while 震地 can fire (trance + node,
// NCUTTranceTick), but as plain markers (regulation: stateInfo 0), and this hook fires the crack when the attack is made.
// Site: the CALL 0x6D17B0 at 0x434489 inside 0x4341D0, the attack-slot creator of the TAE type-1 attack event (0x40CA20 ->
// 0x4341D0). 0x6D17B0(data, owner, atkId,...) fills the attack's creation data: +8 = AtkParam id, +0xC = table
// (owner vfunc +0x18), and resolves the row through 0xE6D630(out, table, id) (out +0x10 = row or 0). 0xE6D630 reads param
// table + 7, so table 0 = AtkParam_Npc (7) and 1 = AtkParam_Pc (8), as 0xE6FCB0 reads BehaviorParam 12 + the player flag (13 =
// BehaviorParam_PC) and 0x43456A takes its player-only branch on table 1. Filtering for table 0 would skip
// every player attack. After the original returns,
// the local player's attack whose AtkParam_Pc row carries subCategory 104 (last chain step) or 100 (charged; the tags NR's
// 「强化蓄力攻击」 relics read) applies the crack emitter to
// the player through the native SpEffect apply (private_trance::originalApply). The emitter's own 1 s life is the cooldown, as
// with the route (a re-apply while it is on is skipped here too). Bullet attacks do not pass this site.
// Offsets: AtkParam subCategory1 / 2 at +0x4E / +0x4F, subCategory3 / 4 at +0x1C8 / +0x1C9 (NR Defs AtkParam.xml, row 0x1D0).
// The first use checks them against AtkParam_Pc 1260133 (the holy crack, tags 104 / 100); a mismatch turns this off (logged).
namespace ut_quake {
inline constexpr int ArmHoly=1260132,ArmBlood=1260136;     // held by c0000.hks while 震地 can fire
inline constexpr int FireHoly=1260133,FireBlood=1260135;   // the crack emitters (behaviorId -> BehaviorParam_PC)
inline constexpr int ProbeRow=1260133;                     // AtkParam_Pc with subCategory1 104 / subCategory2 100
inline constexpr int PcTable=1;                            // 0xE6D630 table: 0 AtkParam_Npc, 1 AtkParam_Pc
inline constexpr U8 TagLast=104,TagCharged=100;
inline constexpr UP CallRva=0x434489,BuilderRva=0x6D17B0,LookupRva=0xE6D630;
inline constexpr std::array<U8,5> CallBytes{0xE8,0x22,0xD3,0x29,0x00};   // call 0x6D17B0
inline constexpr std::array<U8,16> BuilderBytes{0x48,0x85,0xD2,0x0F,0x84,0xB4,0x02,0x00,0x00,0x48,0x89,0x5C,0x24,0x18,0x55,0x56};
inline constexpr std::array<U8,16> LookupBytes{0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57};
inline constexpr UP RelayOffset=0xE800,RelayLimit=0x20;   // near page: merged Core audit — 0xF000..0xFB2F are sinner + 遗物, 0xE6xx..0xEFxx unused
inline constexpr std::size_t Sub1=0x4E,Sub2=0x4F,Sub3=0x1C8,Sub4=0x1C9,Sub5=0x1CA;
inline constexpr std::size_t PhysCorrOff=0x3E,MagCorrOff=0x40,AtkPhysOff=0x50,AtkMagOff=0x52,AtkTypeOff=0x77,ThrowFlagOff=0x7D,DataWeaponOff=0xE8;
inline constexpr U8 TagSkill=112,AtkTypeThrust=2;
inline std::atomic<std::uint64_t> bmLastWaveAt{0};
inline std::atomic<unsigned> bmLogs{0};
inline bool BlackMoonEligible(UP row) noexcept {
 if(Read<U8>(row+ThrowFlagOff)!=0)return false;   // skip ripostes / backstabs / grabs
 const U8 s[5]={Read<U8>(row+Sub1),Read<U8>(row+Sub2),Read<U8>(row+Sub3),Read<U8>(row+Sub4),Read<U8>(row+Sub5)};
 for(const U8 x:s)if(x==TagSkill)return false;    // skip weapon art 1072
 return Read<std::uint16_t>(row+PhysCorrOff)||Read<std::uint16_t>(row+MagCorrOff)||Read<std::uint16_t>(row+AtkPhysOff)||Read<std::uint16_t>(row+AtkMagOff);
}
struct RowRef {int id{-1};int version{};int table{};int pad{};UP row{};};
static_assert(sizeof(RowRef)==0x18&&offsetof(RowRef,row)==0x10);
using Builder=UP(__fastcall*)(UP,UP,int,int,UP,UP,UP,UP);   // 4 register + 4 stack arguments, forwarded as 8-byte slots
using Lookup=void(__fastcall*)(RowRef*,int,int);
inline Builder originalBuild{};
inline Lookup lookup{};
inline std::atomic<int> verified{0};   // 0 unknown, 1 offsets confirmed, -1 off
inline std::atomic<int> seen{0};       // the first armed attacks are logged (atk / table / tagged), then quiet
inline bool Tagged(UP row) noexcept {
 const U8 t[4]={Read<U8>(row+Sub1),Read<U8>(row+Sub2),Read<U8>(row+Sub3),Read<U8>(row+Sub4)};
 for(const U8 x:t)if(x==TagLast||x==TagCharged)return true;
 return false;
}
inline UP Row(int table,int id) noexcept {RowRef r{};r.table=table;lookup(&r,table,id);return r.row;}
inline bool Verified() noexcept {
 const int v=verified.load(std::memory_order_relaxed);if(v)return v>0;
 const UP row=Row(PcTable,ProbeRow);
 const bool ok=row&&Read<U8>(row+Sub1)==TagLast&&Read<U8>(row+Sub2)==TagCharged;
 verified.store(ok?1:-1);
 Log(ok?"UT_QUAKE_THROW_READY|probe=%d":"UT_QUAKE_THROW_DISABLED|probe=%d|row_or_tag_offsets",ProbeRow);
 return ok;
}
// After the native builder: data +8 = AtkParam id, +0xC = table, +0xE8 = weapon id (0x6D183F). Local player only.
inline void AfterBuild(UP data,UP owner) noexcept {
 if(!lookup||!private_trance::originalHas||!private_trance::originalApply||!owner||owner!=LocalPlayer())return;
 const int atk=Read<int>(data+8,-1),table=Read<int>(data+0xC,-1);
 if(atk<0||table!=PcTable)return;
 const bool holy=private_trance::Marked(owner,ArmHoly),blood=!holy&&private_trance::Marked(owner,ArmBlood);
 if((holy||blood)&&Verified()){
  if(seen.fetch_add(1,std::memory_order_relaxed)<6)Log("UT_QUAKE_THROW_SEEN|atk=%d|table=%d",atk,table);
  if(const UP row=Row(PcTable,atk);row&&Tagged(row)){
   const int fire=holy?FireHoly:FireBlood;
   if(!private_trance::Marked(owner,fire)){
    private_trance::originalApply(reinterpret_cast<void*>(owner),fire,false);
    Log("UT_QUAKE_THROW|atk=%d|fire=%d",atk,fire);
   }
  }
 }
 //  黑月大剑 (4130000..4139999): every melee swing (except the 8 native R2s that already emit a995 waves) gets a
 // Black Moon slash wave (atkType != 2) or thrust sword beam (atkType == 2), both marked throwFlag=2 (Scheme C).
 //  through a marker for the swing's own TAE events (QuestJiahaoPolicy.h).
 if(!quest_jiahao::IsBlackMoonNativeR2(atk)){
  const int wep=Read<int>(data+DataWeaponOff,-1);
  if(quest_jiahao::IsBlackMoonWeapon(wep)&&Verified()){
   if(const UP row=Row(PcTable,atk);row&&BlackMoonEligible(row)){
    const auto now=GetTickCount64();
    auto prev=bmLastWaveAt.load(std::memory_order_relaxed);
    if(quest_jiahao::CooldownReady(now,prev,quest_jiahao::BlackMoonWaveCooldownMs)&&bmLastWaveAt.compare_exchange_strong(prev,now)){
     const bool thrust=Read<U8>(row+AtkTypeOff)==AtkTypeThrust;
     //  only a marker; the swing's TAE (a26 / a137 Type2 gated by its stateInfo) fires the probes and the wave
     private_trance::originalApply(reinterpret_cast<void*>(owner),static_cast<int>(thrust?quest_jiahao::BlackMoonThrustMarker:quest_jiahao::BlackMoonSlashMarker),false);
     if(bmLogs.fetch_add(1,std::memory_order_relaxed)<40)Log("BLACK_MOON_WAVE|wep=%d|atk=%d|thrust=%u",wep,atk,thrust?1u:0u);
    }
   }
  }
 }
}
inline void SafeAfterBuild(UP data,UP owner) noexcept {
 __try{AfterBuild(data,owner);}__except(EXCEPTION_EXECUTE_HANDLER){verified.store(-1);}
}
inline UP __fastcall Build(UP data,UP owner,int atk,int r9,UP s5,UP s6,UP s7,UP s8) {
 const UP result=originalBuild(data,owner,atk,r9,s5,s6,s7,s8);
 SafeAfterBuild(data,owner);
 return result;
}
// Optional: a guard miss leaves 震地 without its crack (logged); the rest of Core installs.
inline bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) noexcept {
 if(!ExactGuard(CallRva,CallBytes.data(),CallBytes.size())||!ExactGuard(BuilderRva,BuilderBytes.data(),BuilderBytes.size())
  ||!ExactGuard(LookupRva,LookupBytes.data(),LookupBytes.size())){Log("UT_QUAKE_THROW_SKIP|native_guard");return false;}
 originalBuild=Fn<Builder>(BuilderRva);lookup=Fn<Lookup>(LookupRva);
 Code relay;relay.absolute(reinterpret_cast<UP>(&Build));
 for(UP i=0;i<RelayLimit;++i)if(memory[RelayOffset+i]){Log("UT_QUAKE_THROW_SKIP|relay_busy");return false;}
 memcpy(memory+RelayOffset,relay.b.data(),relay.b.size());
 auto patch=JumpPatch(imageBase+CallRva,CallBytes.data(),5,start+RelayOffset);if(!patch.address)return false;
 patch.after[0]=0xE8;patches.push_back(patch);
 Log("UT_QUAKE_THROW_PREPARED|call=%llx|relay=%llx",static_cast<unsigned long long>(CallRva),static_cast<unsigned long long>(RelayOffset));
 return true;
}
#ifdef NATIVE_SELFTEST
inline int Fixtures() {
 // the tag test reads the four slots and nothing else
 std::array<U8,0x1D0> row{};const UP r=reinterpret_cast<UP>(row.data());
 if(Tagged(r)){printf("UT_QUAKE_FIXTURE_FAIL|empty\n");return 1;}
 row[Sub1]=TagLast;if(!Tagged(r)){printf("UT_QUAKE_FIXTURE_FAIL|sub1\n");return 2;}
 row[Sub1]=0;row[Sub4]=TagCharged;if(!Tagged(r)){printf("UT_QUAKE_FIXTURE_FAIL|sub4\n");return 3;}
 row[Sub4]=119;row[0x4D]=TagLast;row[0x50]=TagCharged;if(Tagged(r)){printf("UT_QUAKE_FIXTURE_FAIL|neighbours\n");return 4;}
 // the relay is an absolute jump to Build; the patch is a CALL
 Code relay;relay.absolute(0x1234);
 if(relay.b.size()!=14||relay.b[0]!=0xFF||relay.b[1]!=0x25){printf("UT_QUAKE_FIXTURE_FAIL|relay\n");return 5;}
 // Black Moon Greatsword melee eligibility & thrust/slash routing
 row.fill(0);
 if(BlackMoonEligible(r)){printf("UT_QUAKE_FIXTURE_FAIL|bm_zero\n");return 6;}
 *reinterpret_cast<std::uint16_t*>(row.data()+PhysCorrOff)=100;
 if(!BlackMoonEligible(r)){printf("UT_QUAKE_FIXTURE_FAIL|bm_r1\n");return 7;}
 row[ThrowFlagOff]=2;if(BlackMoonEligible(r)){printf("UT_QUAKE_FIXTURE_FAIL|bm_crit\n");return 8;}
 row[ThrowFlagOff]=0;row[Sub1]=TagSkill;if(BlackMoonEligible(r)){printf("UT_QUAKE_FIXTURE_FAIL|bm_skill\n");return 9;}
 row[Sub1]=0;row[AtkTypeOff]=AtkTypeThrust;if(!BlackMoonEligible(r)||Read<U8>(r+AtkTypeOff)!=AtkTypeThrust){printf("UT_QUAKE_FIXTURE_FAIL|bm_thrust\n");return 10;}
 printf("UT_QUAKE_FIXTURES_PASS\n");return 0;
}
#endif
}

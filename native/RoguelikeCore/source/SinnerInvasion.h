#pragma once
#include <intrin.h>
#include "SinnerNative.h"
#include "SinnerBlight.h"   //  罪人骤死抗性 = 血量 / 5 (350..3000), every loaded sinner
#include "SinnerShare.h"
#include "SinnerInvaderCatalog.generated.h"
// 罪人入侵 handles 仇家上门 and the related 深渊 curses.

// - In a 深渊 run with 仇家上门 (Abyss export EldenNR_ShenyuanSinnerV1): solo (bit 0x100), or in a team (bit 0x200) on the
//   room owner with the shared-slot natives (SinnerShare.h / SinnerCoop.h): teammates make copies in the same slot. In the field
//   one roll per 60 s at 5%+5% / 5%+10% / 10%+15% by tier, reset when one comes. No roll while a sinner is on the
//   stage (one invasion at a time), except in a team of 3+: up to 6 at once.
//-: no roll in the first 2 min after landing (day flag 7592),
//   at most 3/4/5 invasions a day by tier (a 罪人结伴 pair is one), and a day-1 invasion is weaker (DayOneRow).
//   联机 keeps its fast clock: no landing wait, no daily cap.
//- (只留两档, ): one chance for every tier (5%, +5% a miss), at most 3
//   invasions a day, and a cooldown: one at a time -> no roll until 3 min after the stage was last occupied; a team of 3+ ->
//   3 min after each invasion. 仇家上门 has two tiers: 1 = by day only (not in the night-boss fight, flag 7501 / 7506 of
//   that day, nor on day 3), 2 = also there and in the nightlord's arena (m16 / m18 / m19). Day 3 starts by deleting the
//   sinners still in the field (the arena is far from it; none could come back).
// - Pool: the 14 new designs (CharaInit 31000..31014; 31014 = 黑夜嘉豪) + the 60 vanilla small-base sets, shuffled deck.
// - A sinner appears on ground the player stood on (never in front: cliffs), plays 63020; 5 s later marker 1261000 makes
//   common event 12610000 show the invasion popup; 1 s after its death marker 1261001 makes 12610001 show the banner.
// - Lost (100 m from the nearest player 10 s, 200 m from the room owner, or 6 m below the nearest within 30 m for 4 s): the
//   same sinner is warped back onto the trail (never killed: a kill drops loot). Think = vanilla + 1000 (copies without the 80 m home leash, regulation).
// - Buffs: correction row 877801 (夜晚入侵者, rewritten by 深渊), 罪人深造 1261010.., 罪人强韧 1261020.., 罪人狂暴 1261030..,
//   罪人坚甲 1261040.., 罪人打过疫苗 1261210.. (ailment resistance ×1.25 / 1.5 / 1.75, Abyss bits 14..15); 罪人结伴
//   sometimes sends a second, different sinner.
// - Raider designs (ult): one ultimate per sinner (forced a904_640000 after 8 s within 15 m, harmless 1261050), no 终极形态
//   window or leftovers, a hop onto the stele, the stele makes no pulse root (GameplayFixes SetSinnerSteleOwner) and the
//   ultimate gives no i-frames (TAE flag relay below). A second ultimate is cut by a gesture.
// - 黑夜嘉豪: its own AI does the parry / hookshot / air ult; here 1261060 lets c0000.hks ult in the air and the hook fire
//   anim flies him toward the player (the native hook never latches onto a player).
// - Detach every sinner at creation (N::Detach). Otherwise its block could unload
//   while it is still in use at +0x3e167a, both locally and on teammates’ machines.
//   One that cannot be detached is deleted at once. A corpse is natively deleted 6 s after death. (An older implementation instead
//   remade a live sinner when a guessed spawn tile fell 2 tiles behind; the guess read the wrong field and missed.)

// - Positions are this game's own numbers: its origin follows its player (x/z re-centre ~30 m out), so spots kept across
//   frames (the stele hop) move along with a detected re-centre (SINNER_FRAME_SHIFT).
namespace sinner_invasion {
namespace N=sinner_native;
using Position=N::Position;
inline constexpr U32 AppearAction=63020,PopupMarker=1261000,VanquishedMarker=1261001,AckMarker=1261002;
inline std::atomic<U32> relicKills{};   // sinner deaths seen here (own: on death; a peer's: once per number), for 遗物 据点 layers
inline constexpr U32 BaseChance=5,ChanceStep=5;   // the same for both tiers (was 5+5 / 5+10 / 10+15 by tier)
inline constexpr U32 FeudAllDay=2;                 // 仇家上门 tier from which the night-boss fights and the nightlord roll too
inline constexpr U32 CompanyChance[4]={0,35,70,100};
inline constexpr U32 TrainingRow=1261009,HardenedRow=1261019,BerserkRow=1261029,ArmoredRow=1261039,VaccineRow=1261209;   // + tier 1..3
inline constexpr U32 DayCap=3;              // invasions a day (was 3 / 4 / 5 by tier)
inline constexpr ULONGLONG CooldownMs=180000;   // after the stage empties (one at a time) / after each invasion (3+)
inline constexpr U32 DayOneRow=1261008;     // a day-1 invasion: maxHpRate 0.7, attack ×0.75 (regulation, reserved)
inline constexpr ULONGLONG FirstRollMs=120000,DayReadMs=1000,DayZeroMs=10000;
inline constexpr U32 MaxInvaders=6;
// A roll may bring a sinner only onto an empty stage (a 罪人结伴 pair is one invasion); a team of 3+ keeps rolling up to MaxInvaders.
inline bool MayRoll(U32 active,U32 players) noexcept {return players>=3?active<MaxInvaders:active==0;}
enum Script:U8 {ScriptNone=0,ScriptJiahao=1};
struct Design {U32 id,npc,think,profile,hero;bool ult;U8 script;};
inline constexpr std::array<Design,14> Designs={{
 {31000u,600030710u,600030700u,31000u,8u,false,0u},   // 大弓执行者
 {31001u,600030710u,600030700u,31001u,8u,false,0u},   // 链锯矛执行者
 {31002u,600030710u,600030700u,31002u,8u,false,0u},   // 刺轮执行者
 {31003u,600030510u,600030500u,31003u,6u,false,0u},   // 火蛇旋流复仇者
 {31004u,600030510u,600030500u,31004u,6u,false,0u},   // 兽爪蜗
 {31006u,600030010u,600030000u,31006u,1u,false,0u},   // 南瓜头追踪者
 {31007u,600030110u,600030100u,31007u,2u,false,0u},   // 血叉神鹰
 {31008u,600030310u,600030300u,31008u,4u,false,0u},   // 手雷爵
 {31009u,600030460u,600030400u,31009u,5u,false,0u},   // 洋葱弩手·巨斧（不开大）
 {31010u,600030460u,600030400u,31010u,5u,false,0u},   // 洋葱弩手·巨型锤矛（不开大）
 {31011u,600030460u,600030400u,31011u,5u,false,0u},   // 洋葱弩手·原装（不开大）
 {31012u,600030410u,600030400u,31012u,5u,true,0u},   // 台子壶炮无赖
 {31013u,600030410u,600030400u,31013u,5u,true,0u},   // 台子泡泡机无赖
 {31014u,600031014u,600030014u,31014u,1u,false,1u}   // 黑夜嘉豪（think+1000 = 600031014）
}};
inline constexpr U32 UltAction=904640000u,HarmlessUlt=1261050u;
inline constexpr std::array<U32,3> UltMarkers={6999615u,7310002u,100285u};
inline constexpr ULONGLONG UltFirstMs=8000,UltEveryMs=25000,UltRetryMs=2000,UltForcedMs=6000;
inline constexpr float UltRange=15.0F;
//What the ultimate clip leaves on the character. Gold = our 金色能力「终极形态」 window (heal, FP, damage over time).
inline constexpr std::array<U32,2> UltGold={89990150u,8972964u};
inline constexpr std::array<U32,6> UltLeftovers={7310002u,6999615u,91001u,100285u,89990155u,89990150u};
inline constexpr ULONGLONG UltGoldMs=25000,UltCleanMs=5000,SteleAtMs=4300,SteleRetryMs=2000,SteleCheckMs=2000;
inline constexpr std::array<float,3> SteleForward={0.0F,2.5F,5.0F};
inline constexpr float SteleLift=8.0F;
struct Who {U32 npc,think,profile,hero,variant;bool ult;U8 script;};
inline constexpr U32 ChaseThinkOffset=1000;   // 600030x00 -> 600031x00 (NpcThinkParam copies, regulation)
inline constexpr U32 NewCount=static_cast<U32>(Designs.size());
inline constexpr U32 PickCount() noexcept {return NewCount+static_cast<U32>(sinner_catalog::Entries.size());}
// a sinner made here drops only NpcParam itemLotId_enemy; the vanilla rows keep their weapon lot in rewardItemLot
// (map-placed only). NpcParam copies at +1000 carry it as itemLotId_enemy (regulation). 黑夜嘉豪 600031014 has its own.
inline constexpr U32 DropNpcOffset=1000;
inline constexpr U32 DropNpc(U32 npc) noexcept {return npc>=600030000u&&npc<600031000u?npc+DropNpcOffset:npc;}
inline Who Lookup(U32 pick) noexcept {
 if(pick<NewCount){const auto& d=Designs[pick];return {DropNpc(d.npc),d.think,d.profile,d.hero,d.id,d.ult,d.script};}
 const auto& e=sinner_catalog::Entries[(pick-NewCount)%sinner_catalog::Entries.size()];return {DropNpc(e.npc),e.think,e.profile,e.hero,e.variant,false,ScriptNone};
}
// 夜晚入侵者's correction rows (ChaosMatchingCorrectParam 7780, depth 1..5); 深渊 rewrites all five with the level's enemy strength.
inline constexpr U32 InvaderCorrectionRow=877801,InvaderCorrectionLast=877805;
// 罪人红灵: regulation row, permanent, each machine its own; its vfx 53210 is the
// vanilla phantom overwrite to PhantomParam 60 . Put on at creation (Spawn, MakeProxy).
inline constexpr U32 RedPhantomRow=1261430;
inline constexpr ULONGLONG HealDelayMs=500;
inline constexpr ULONGLONG RollMs=60000,RetryMs=30000,ReenterDelayMs=15000,ProbeMs=3000;
// Abyss publishes 0 while it puts the 深渊 tables back during a game-thread stall (>1 s without a present) until
// they are applied again. A gap shorter than this keeps the last value: the roll clock, the chance, a team's copies.
inline constexpr ULONGLONG CurseHoldMs=15000;
inline constexpr U32 BlipLogCap=20;
// 联机 only (CoopTestBuild.h): every roll hits, one invasion at a time, the next this long after the stage is empty.
inline constexpr ULONGLONG TestGapMs=30000;
inline constexpr U32 TestWeakRow=1261044;   // maxHpRate 0.1, attack ×0.2 (test regulation only)
inline constexpr ULONGLONG PopupDelayMs=5000,BannerDelayMs=1000,BannerGapMs=2500,ActionWindowMs=4000;
inline constexpr float SpawnLift=0.5F;
inline constexpr ULONGLONG TrailMs=250,PlacedMs=1000,TrackMs=3000,LeashMs=10000,DropMs=4000;
inline constexpr float TrailNear=3.0F,TrailFar=20.0F,TrailRise=4.0F,SteadyRise=0.6F,LeashDistance=100.0F,BelowDistance=30.0F,DropDepth=6.0F;
// The room owner simulates every sinner on ground only its own game streams in: past this from the owner, it is pulled
// back onto the owner's trail even with a teammate beside it.
inline constexpr float OwnerLeashDistance=200.0F;
inline constexpr float TrailStep=1.5F,TrailJump=30.0F,FellDrop=5.0F,CompanyGap=3.0F,ShiftJump=15.0F;
inline constexpr ULONGLONG ShiftGapMs=250,SelfWarpMs=500;
inline constexpr U32 ShiftLogCap=30;
inline constexpr U32 TrailSize=64;
// The frame re-centres (NR floating origin, SinnerCoop.h): the player's placement point chr+0x80 moves by the same step
// as everything else, so the kept ground goes along. the room owner's x/z jumped 16.7 m (under TrailJump)
// while standing, the old-frame spot then read 17 m away, and the sinner put there fell 230 m and stayed down alive.
inline constexpr float TrailShiftMin=1.0F,TrailShiftAgree=3.0F;
inline constexpr U32 TrailShiftLogCap=30;
// Below the players with no spot on the trail to bring it back to: deleted after this long, so it holds no slot.
inline constexpr ULONGLONG StuckBelowMs=30000;
// Re-entry warps refused in a row (1 s apart) before the sinner is made again instead; wait after a failed remake.
inline constexpr U32 RespawnRefusals=5;inline constexpr ULONGLONG RespawnRetryMs=5000;
// Remakes that came back with nothing before one nobody can reach gives up its place: it is taken away and made again
// like a new arrival when inaccessible characters prevent further spawns.
inline constexpr U32 RemakeFails=3;
// Switched off next to its (FieldTile below): no AI object this close for this long = made again, at most
// this often per sinner (sinner and copy alike). Inside 100 m the game keeps characters on (~650 samples, all on).
inline constexpr float OffNearDistance=80.0F;inline constexpr ULONGLONG OffNearMs=3000;inline constexpr U32 OffRemakeCap=2;
inline constexpr ULONGLONG CorpseMs=6000;
// HP 0 has to last this long before it is a death (HP coming back, e.g. a form that ends instead of
// dying, is not one); a corpse still in a thrown animation (a000_070xxx–071xxx: a critical takes HP to 0 at its hit, the
// game's own death, runes and orb only come when the throw ends) is kept, at most this long after HP 0.
inline constexpr ULONGLONG ZeroConfirmMs=1000,ThrownHoldMaxMs=30000;
inline constexpr bool ThrownAnim(int a) noexcept {const int s=a%1000000;return a>=0&&s>=70000&&s<72000;}
struct Invader {
 UP actor{};std::uint64_t handle{};U32 pick{},number{},carryHp{},regroups{};
 bool acted{},buffed{},healed{},placed{},aiChecked{},dead{},bannered{};
 U32 block{};   // the block id it was made in (log only: detached at once)
 U32 slot{sinner_share::NoSlot};   // shared group slot in a team (teammates make their copy there)
 ULONGLONG spawned{},tracked{},farSince{},retryWarp{},died{};Position asked{};bool waitLogged{};
 U32 refusals{},respawns{},remakeFails{};bool rejoining{},respawnDue{};   // re-entry: warps refused in a row; the last warp to check; make it again
 bool early{};   // a day-1 invasion
 ULONGLONG aiOffSince{};U32 aiOffRemakes{};   // switched off next to this player since; made again for it so far
 ULONGLONG ultAt{},forcedUntil{};U32 ults{},ultTries{},aiUlts{};bool inUlt{};
 ULONGLONG ultStarted{},steleAt{},steleCheck{};U32 goldRemoved{},steles{};bool cleaned{true};Position preUlt{},steleTo{};float preYaw{};
 bool steleRegistered{};U32 steleTries{},ultBlocks{};ULONGLONG steleRetry{};
 // 黑夜嘉豪
 bool jhWatching{};U32 jhPaLogs{},jhParries{},jhParryWins{},jhMarks{};int jhSelfLast{-2},jhPlayerLast{-2};ULONGLONG jhMarkAt{};
 ULONGLONG jhFlyAt{},jhFlyLast{};U32 jhFlights{},jhFlySteps{},jhFlyMiss{};bool jhFlyDone{};Position jhFlyFrom{};
 // This game's re-centres (SinnerCoop.h): the last position read, and our own warps that are not one.
 Position seen{};ULONGLONG seenAt{},selfWarpUntil{};U32 shifts{};
 ULONGLONG zeroAt{};U32 zeroBacks{},thrownHolds{};   // HP 0 first seen; HP came back after 0; frames the corpse was kept for a throw
};
// What a sinner made again from the queue keeps.
struct Carry {U32 hp{},ults{},aiUlts{},respawns{};};
struct State {
 UP player{},world{};
 U32 seed{},lastMap{},chance{BaseChance},rolls{},invasions{},numbers{},announced{},curse{0xffffffffu};
 U32 fieldTile{};   // the m60 tile this player last stood on in this world (FieldTile); 0 = none yet   // curse: the last Abyss export value
 U32 popups{};   // popups shown (teammates show theirs when this moves)
 U32 held{},blips{};ULONGLONG heldAt{},blipFrom{};   // the last non-zero Abyss value, held through short gaps (CurseHoldMs)
 ULONGLONG next{},retryAt{},popupAt{},lastBanner{};
 bool disabled{},capLogged{},lost{};   // lost: the world went away with sinners on the stage; slots kept until it is back
 U32 pending{};std::array<U32,2> pendingPicks{};std::array<Carry,2> pendingCarry{};bool pendingEarly{};
 std::array<Invader,MaxInvaders> slots{};
 std::array<U32,96> deck{};U32 deckLeft{};
};
static_assert(PickCount()<=96);
// The expedition, kept through Reset (a world change is no new run). day: the last day flag (7592..7594) read, 0 between
// runs; landed: when day 1 began; today: invasions rolled this day; night: that day's night-boss fight is on (or day 3);
// clearField: day 3 began, the sinners still in the field go.
struct Run {int day{};ULONGLONG landed{},readAt{},zeroSince{};U32 today{};bool capLogged{},night{},clearField{};};
inline bool nightNoFollow=false;   // night, 仇家上门 without 连夜追杀 (Step sets it before Tend)
inline Run run{};
inline bool NewRun(int was,int day) noexcept {return day==1&&was!=1;}
// Abyss export: 0 unless a 深渊 run's parameters are applied. Looked up again every 5 s until found.
using SinnerFn=U32(__cdecl*)();
inline SinnerFn sinnerFn{};inline ULONGLONG sinnerLookup{};
inline U32 SinnerTiers(ULONGLONG now) noexcept {
 if(!sinnerFn&&now>=sinnerLookup){sinnerLookup=now+5000;if(const HMODULE m=GetModuleHandleW(L"EldenNR-Abyss.dll"))sinnerFn=reinterpret_cast<SinnerFn>(GetProcAddress(m,"EldenNR_ShenyuanSinnerV1"));}
 if(!sinnerFn)return 0;
 __try {return sinnerFn();}__except(EXCEPTION_EXECUTE_HANDLER){sinnerFn=nullptr;sinnerLookup=now+60000;return 0;}
}
// Solo (0x100), or a team (0x200) on the room owner whose shared-slot natives work: teammates see copies (SinnerCoop.h).
inline U32 Feud(U32 c,bool coopHost=false) noexcept {return (c&0x100u)||((c&0x200u)&&coopHost)?c&3u:0u;}
// Diagnostic: after a marker, did the player really get it, and did the common event answer with the ack?
struct Probe {ULONGLONG until{};U32 marker{};bool markerSeen{},ackSeen{};};
inline Probe probe{};
inline State state{};
inline UP abiMiss{};inline bool abiChecked{};
inline bool FieldArea(U32 map) noexcept {const U32 area=map>>24;return map!=0xffffffffu&&area>=30&&area<=88;}
//the player's map is a field overlay
// (forts, ruins, camps: the m30..m59 maps laid over m60) while it stands on their floor. A sinner or a copy made with that
// map holds the overlay's block and the game switches it off at any distance: no AI object, no gravity, no 63020, its
// SpEffects never applied, never seen (2-player run: 41 of 41 makes, m60 = on, overlay = off; the owner's came
// back only through a far re-entry Respawn, a teammate's copy stayed off through whole fights). The block is only the
// id the create request carries (owner 0: no block lookup, data module +0x80 = the map, SinnerNative.h Fill), so both
// take the m60 tile this player last stood on in this world. Nightlord arenas and other maps keep their own.
inline bool FieldTile(U32 map) noexcept {return map!=0xffffffffu&&(map>>24)==60;}
inline U32 MakeMap(U32 map,U32 tile) noexcept {return FieldArea(map)&&!FieldTile(map)&&FieldTile(tile)?tile:map;}
// The nightlords' arenas (day 3): m19, and m16 / m18 that take m19's guests (nightlord-chain notes). m12 between day 2 and
// day 3 is not one of them.
inline bool LordArea(U32 map) noexcept {const U32 area=map>>24;return map!=0xffffffffu&&(area==16||area==18||area==19);}
// Where sinners live: placed, kept on the trail, copied by teammates. Where they are rolled for is RollWindow.
inline bool StageArea(U32 map) noexcept {return FieldArea(map)||LordArea(map);}
// 轻 rolls in the field by day only; 重 also in the night-boss fight and in the nightlord's arena.
inline bool RollWindow(U32 feud,bool night,U32 map) noexcept {return feud>=FeudAllDay?StageArea(map):FieldArea(map)&&!night;}
inline U32 Random() noexcept {
 auto& s=state.seed;if(!s)s=static_cast<U32>(__rdtsc())|1u;
 s^=s<<13;s^=s>>17;s^=s<<5;return s;
}
// Ground the player stood on lately: kept when the player was level there (samples 250 ms before and after at about the
// same height) and 1.5 m from the last kept one. Two samples 30 m apart (warp, respawn) clear it. A re-centre (the
// placement point `home` moved, and the player with it) shifts it; a placement change the player's step does not match
// clears it.
struct Trail {std::array<Position,TrailSize> p{};U32 head{},count{};Position a{},b{},home{};U32 recent{},shifts{};ULONGLONG last{};bool level{};};
inline Trail trail{};
inline U32 TrailAt(U32 back) noexcept {return (trail.head+TrailSize-back)%TrailSize;}   // back 1 = newest
inline float Flat(const Position& a,const Position& b) noexcept {const float dx=a.x-b.x,dz=a.z-b.z;return std::sqrt(dx*dx+dz*dz);}
inline void ClearTrail(const Position& p,const Position& home,ULONGLONG now,const char* why) noexcept {
 auto& r=trail;const U32 kept=r.count,shifts=r.shifts;r={};r.last=now;r.b=p;r.home=home;r.recent=1;r.shifts=shifts;
 Log("SINNER_INVASION_TRAIL_RESET|kept=%u|why=%s",kept,why);
}
inline void Remember(const Position& p,const Position& home,ULONGLONG now) noexcept {
 auto& r=trail;if(!N::Finite(p)||now-r.last<TrailMs)return;
 r.last=now;
 if(r.recent&&N::Finite(home)&&N::Finite(r.home)){
  const float sx=home.x-r.home.x,sz=home.z-r.home.z;
  if(sx*sx+sz*sz>TrailShiftMin*TrailShiftMin){
   const float ox=p.x-r.b.x-sx,oz=p.z-r.b.z-sz;
   if(ox*ox+oz*oz>TrailShiftAgree*TrailShiftAgree){ClearTrail(p,home,now,"placement");return;}
   for(auto& q:r.p){q.x+=sx;q.z+=sz;}
   r.a.x+=sx;r.a.z+=sz;r.b.x+=sx;r.b.z+=sz;++r.shifts;
   if(r.shifts<=TrailShiftLogCap)Log("SINNER_INVASION_TRAIL_SHIFT|count=%u|by=%.1f,%.1f|kept=%u",r.shifts,static_cast<double>(sx),static_cast<double>(sz),r.count);
  }
 }
 r.home=home;
 if(r.recent&&Flat(p,r.b)>TrailJump){ClearTrail(p,home,now,"jump");return;}
 r.level=r.recent>=2&&std::fabs(r.a.y-r.b.y)<SteadyRise&&std::fabs(p.y-r.b.y)<SteadyRise;   // b = previous sample, a = the one before
 if(r.level&&(!r.count||Flat(r.b,r.p[TrailAt(1)])>=TrailStep)){r.p[r.head]=r.b;r.head=(r.head+1)%TrailSize;if(r.count<TrailSize)++r.count;}
 r.a=r.b;r.b=p;if(r.recent<2)++r.recent;
}
// Newest kept spot 3..20 m from the player, not much higher or lower, and 3 m from where the others were put;
// nothing while the player is in the air.
inline bool FromTrail(const Position& at,Position& out) noexcept {
 if(!trail.level)return false;
 for(U32 back=1;back<=trail.count;++back){
  const auto& q=trail.p[TrailAt(back)];const float d=Flat(q,at);
  if(d<TrailNear||d>TrailFar||std::fabs(q.y-at.y)>TrailRise)continue;
  bool crowded=false;
  for(const auto& v:state.slots)if(v.actor&&Flat(v.asked,q)<CompanyGap)crowded=true;
  if(!crowded){out=q;return true;}
 }
 return false;
}
inline bool Apart(const Position& a,const Position& b,float& horizontal,float& dy) noexcept {
 if(!N::Finite(a)||!N::Finite(b))return false;
 horizontal=Flat(a,b);dy=a.y-b.y;return true;
}
inline U32 Hp(UP actor) noexcept {const UP modules=Read<UP>(actor+0x1b8);const UP battle=modules?Read<UP>(modules):0;return battle?Read<U32>(battle+0x140):0;}
inline bool Mark(UP player,U32 effect) noexcept {
 if(!player||player!=LocalPlayer())return false;
 N::ApplyEffect(player,effect);return true;
}
inline bool ChrHas(UP chr,U32 effect) noexcept {return N::HasEffect(chr,effect);}
inline bool Buff(UP chr,U32 effect) noexcept {N::ApplyHere(chr,effect);return ChrHas(chr,effect);}   // each machine its own (N::ApplyHere)
inline bool Unbuff(UP chr,U32 effect) noexcept {return N::RemoveEffect(chr,effect);}
//  (罪人 30 多万血): in a 深渊 run the game already puts one of 7780's rows on a sinner it makes (HP at the first tick
// tracks the run strength, 1.05 a level), so adding 877801 as well counted the strength twice (HP and attack went with its square).
// Add it only when the sinner wears none of the five; `native` = the row it already wears (0 = none).
inline U32 NativeCorrection(UP chr) noexcept {for(U32 row=InvaderCorrectionRow;row<=InvaderCorrectionLast;++row)if(ChrHas(chr,row))return row;return 0;}
inline bool Correct(UP chr,U32& native) noexcept {native=NativeCorrection(chr);return !native&&Buff(chr,InvaderCorrectionRow);}
inline void Watch(U32 marker,ULONGLONG now) noexcept {probe={now+ProbeMs,marker,false,false};}
inline void Observe(UP player,ULONGLONG now) noexcept {
 if(!probe.until)return;
 if(HasAbility(player,probe.marker))probe.markerSeen=true;
 if(HasAbility(player,AckMarker))probe.ackSeen=true;
 if(now<probe.until)return;
 Log("SINNER_INVASION_EVENT_CHECK|marker=%u|marker_on_player=%u|event_ack=%u",probe.marker,unsigned(probe.markerSeen),unsigned(probe.ackSeen));
 probe={};
}
// Only on ground the player stood on, facing the player.
inline bool SpawnPoint(UP player,Position& at,float& yaw) noexcept {
 const auto p=N::CurrentPoint(player);if(!N::Finite(p))return false;
 Position q{};if(!FromTrail(p,q))return false;
 at={q.x,q.y+SpawnLift,q.z,1.0F};yaw=std::atan2(p.x-q.x,p.z-q.z);return true;
}
inline bool Warp(const N::Identity& t,const Position& at) noexcept {
 alignas(16) Position rotation{};Fn<void*(__fastcall*)(void*,Position*)>(N::RotationRva)(reinterpret_cast<void*>(t.actor),&rotation);
 if(!N::Finite(rotation))return false;
 return N::WarpTo(t,at,rotation);
}
// Turn on the spot to face a point (forward = sin y, cos y).
inline bool Face(const N::Identity& t,const Position& at,const Position& to) noexcept {
 return N::WarpTo(t,at,Position{0.0F,std::atan2(to.x-at.x,to.z-at.z),0.0F,0.0F});
}
namespace coop {   // SinnerCoop.h
inline UP HostCreate(UP world,const U8* init,U32 number,U32& slot) noexcept;
inline bool NearestMate(const Position& from,ULONGLONG now,float& dist,float& dy) noexcept;
}
inline bool coopSpawn{};   // this Step: the room owner of a team, so sinners go into shared slots
inline U32 sharedSlot=sinner_share::NoSlot;   // the shared slot of the sinner Spawn just made (NoSlot = solo)
inline bool spawnHeld{};   // the sinner Spawn just made had a block object before it was detached
inline bool spawnRed{};    // ... and wears RedPhantomRow
inline UP Spawn(UP world,U32 map,U32 pick,const Position& at,float yaw,U32 number) noexcept {
 sharedSlot=sinner_share::NoSlot;spawnHeld=false;spawnRed=false;
 if(pick>=PickCount())return 0;
 const Who e=Lookup(pick);
 alignas(16) U8 init[N::InitBytes];N::Fill(init,e.npc,e.think+ChaseThinkOffset,e.profile,MakeMap(map,state.fieldTile),at,yaw);
 const UP chr=coopSpawn?coop::HostCreate(world,init,number,sharedSlot):sinner_share::SoloCreate(world,init,number,true);
 UP held{};
 const bool shape=chr&&chr!=LocalPlayer()&&Read<UP>(chr)==imageBase+N::PlayerVtable&&Read<UP>(chr+0x5a0)&&Read<UP>(chr+0x5a0)!=LocalData();
 const bool detached=shape&&N::Detach(chr,held);
 if(!detached){
  Log("SINNER_INVASION_SPAWN_REJECT|pick=%u|npc=%u|profile=%u|chr=%p|shared_slot=%u|why=%s",pick,e.npc,e.profile,reinterpret_cast<void*>(chr),sharedSlot,shape?"detach":chr?"shape":"not_made");
  if(chr&&chr!=LocalPlayer())(void)N::Delete(world,chr,Read<std::uint64_t>(chr+8));   // never leave a stray on the stage
  sharedSlot=sinner_share::NoSlot;return 0;
 }
 spawnHeld=held!=0;spawnRed=Buff(chr,RedPhantomRow);return chr;   // red from its first frame, under the entrance fade-in
}
// Sinners have no ultimate i-frames. The relay compares the ChrIns (RSI) with this table; filled when a sinner appears,
// cleared when its slot empties. Read on the game thread inside the TAE flag setter.
inline constexpr UP UltFlagCaseRva=0x40e4e9,UltFlagOrRva=0x40e658,UltFlagEpilogueRva=0x40e65c;
inline constexpr U8 UltFlagCase[]={0x48,0xb8,0,0,0,0,0,0,0,0x08,0xe9,0x60,0x01,0x00,0x00};   // mov rax,1<<59 ; jmp OR
inline constexpr U8 UltFlagOr[]={0x48,0x09,0x43,0x58,0x4c,0x8d,0x5c,0x24,0x70};                  // or [rbx+58],rax ; lea r11,[rsp+70]
inline constexpr U32 UltFlagSlots=16;
inline constexpr UP UltRelayOffset=0xF000,UltRelayLimit=0x200;   // Core near page: 0xF000..0xF1FF is free (audit)
inline volatile UP ultFlagTable[UltFlagSlots]{};
inline std::atomic<bool> ultFlagHooked{};
inline std::atomic<U32> ultFlagFull{};
inline Code UltRelay(UP table,UP orTarget,UP epilogueTarget) {
 Code c;c.bytes({0x51});                                   // push rcx
 c.bytes({0x48,0xb9});c.u64(table);                         // mov rcx,&table
 std::array<std::size_t,UltFlagSlots> hits{};
 for(U32 i=0;i<UltFlagSlots;++i){c.bytes({0x48,0x3b,0x71,static_cast<U8>(i*8)});hits[i]=c.jcc(0x84);}   // cmp rsi,[rcx+8i] ; je selected
 c.bytes({0x59,0x48,0xb8});c.u64(0x0800000000000000ULL);c.absolute(orTarget);                            // pop rcx ; mov rax,1<<59 ; stock OR
 const std::size_t selected=c.b.size();for(const auto fix:hits)c.label(fix,selected);
 c.bytes({0x59,0x80,0x63,0x5f,0xf7,0x48,0xb8});c.u64(0x0800000000000000ULL);c.absolute(epilogueTarget);    // pop rcx ; and byte [rbx+5f],f7 ; epilogue
 return c;
}
// Optional: a guard miss only leaves sinner ultimates with their native i-frames.
inline bool PrepareUltIframes(U8* memory,UP start,std::vector<Patch>& patches) noexcept {
 if(!ExactGuard(UltFlagCaseRva,UltFlagCase,sizeof UltFlagCase)||!ExactGuard(UltFlagOrRva,UltFlagOr,sizeof UltFlagOr)){Log("SINNER_ULT_IFRAMES_DISABLED|native_guard");return false;}
 const Code c=UltRelay(reinterpret_cast<UP>(&ultFlagTable[0]),imageBase+UltFlagOrRva,imageBase+UltFlagEpilogueRva);
 if(c.b.size()>UltRelayLimit)return false;
 const auto patch=JumpPatch(imageBase+UltFlagCaseRva,UltFlagCase,10,start+UltRelayOffset);if(!patch.address)return false;
 memcpy(memory+UltRelayOffset,c.b.data(),c.b.size());patches.push_back(patch);return true;
}
inline void UltIframesCommit(bool enabled) noexcept {ultFlagHooked.store(enabled);Log("SINNER_ULT_IFRAMES_STATUS|installed=%u|rva=%llx",unsigned(enabled),static_cast<unsigned long long>(UltFlagCaseRva));}
inline bool UltIframesOff(UP actor,bool on) noexcept {
 if(!actor)return false;
 for(auto& slot:ultFlagTable)if(slot==actor){if(!on)slot=0;return true;}
 if(!on)return true;
 for(auto& slot:ultFlagTable)if(!slot){slot=actor;return true;}
 ultFlagFull.fetch_add(1);return false;
}
// GameplayFixes export (homing module's bullet-create hook): a registered sinner's stele makes no pulse root.
using SteleOwnerFn=int(__cdecl*)(unsigned long long,int);
inline SteleOwnerFn steleFn{};inline ULONGLONG steleLookup{};
inline SteleOwnerFn SteleFilter() noexcept {
 const ULONGLONG now=GetTickCount64();
 if(!steleFn&&now>=steleLookup){steleLookup=now+5000;if(const HMODULE m=GetModuleHandleW(L"NightreignGameplayFixes.dll"))steleFn=reinterpret_cast<SteleOwnerFn>(GetProcAddress(m,"SetSinnerSteleOwner"));}
 return steleFn;
}
inline void SteleRegister(Invader& v,ULONGLONG now) noexcept {
 if(v.steleRegistered||now<v.steleRetry)return;
 const auto fn=SteleFilter();
 if(!fn){v.steleRetry=now+5000;if(++v.steleTries==1)Log("SINNER_STELE_FILTER|n=%u|result=no_export",v.number);return;}
 int result=-9;__try{result=fn(v.handle,1);}__except(EXCEPTION_EXECUTE_HANDLER){result=-8;}
 v.steleRegistered=result>=0;v.steleRetry=now+5000;
 const bool noIframes=UltIframesOff(v.actor,true);
 Log("SINNER_STELE_FILTER|n=%u|handle=%llx|result=%d|ult_iframes_off=%u|hook=%u",v.number,static_cast<unsigned long long>(v.handle),result,unsigned(noIframes),unsigned(ultFlagHooked.load()));
}
// Everything that has to be undone when an invader slot is emptied.
inline void Release(Invader& v) noexcept {
 if(v.steleRegistered&&steleFn){__try{(void)steleFn(v.handle,0);}__except(EXCEPTION_EXECUTE_HANDLER){}}
 if(v.actor)(void)UltIframesOff(v.actor,false);
 v.steleRegistered=false;
}
// A fresh invader in slot v.
inline void Begin(Invader& v,UP chr,U32 pick,const Position& at,U32 carryHp,ULONGLONG now) noexcept {
 const U32 number=v.number,regroups=v.regroups;
 Release(v);v={};v.actor=chr;v.handle=Read<std::uint64_t>(chr+8);v.pick=pick;v.spawned=now;v.tracked=now;v.asked=at;v.carryHp=carryHp;v.number=number;v.regroups=regroups;
}
inline U32 Active() noexcept {U32 n=0;for(const auto& v:state.slots)if(v.actor)++n;return n;}
inline void Reset(UP player,UP world,ULONGLONG now) noexcept {
 auto& s=state;const U32 seed=s.seed,count=s.invasions,numbers=s.numbers,deckLeft=s.deckLeft,popups=s.popups;const auto deck=s.deck;
 s={};s.seed=seed;s.invasions=count;s.numbers=numbers;s.announced=count;s.deck=deck;s.deckLeft=deckLeft;s.popups=popups;
 s.player=player;s.world=world;s.next=now+RollMs;trail={};
}
inline void Drop(Invader& v,const char* why) noexcept {
 Log("SINNER_INVASION_END|n=%u|why=%s|left=%u",v.number,why,Active()-1);Release(v);v={};
}
// Empties a slot whose character may still be on the stage: natively deleted, never just forgotten.
inline bool Remove(Invader& v,UP world,const char* why) noexcept {
 const UP held=N::BlockObject(v.actor);
 Release(v);const bool deleted=N::Delete(world,v.actor,v.handle);
 Log("SINNER_INVASION_END|n=%u|why=%s|left=%u|deleted=%u|block=%08x|held=%p",v.number,why,Active()-1,unsigned(deleted),v.block,reinterpret_cast<void*>(held));
 v={};return deleted;
}
// Re-entry when the warp cannot bring it back (阿梓房: refused for 20 min, or taken and the sinner still 150+ m
// away): the same sinner made again at `at` with the HP it had. Number, regroups, day-1 and its ultimate count
// stay; the copy goes into a new shared slot, so teammates drop theirs and make one there. The new one is made first: a
// failed creation leaves the old one in place for the next try.
inline bool Respawn(Invader& v,UP world,U32 map,const N::Reading& r,const Position& at,float yaw,const char* why,float dist,float nearest,ULONGLONG now) noexcept {
 const UP chr=Spawn(world,map,v.pick,at,yaw,v.number);
 if(!chr){Log("SINNER_INVASION_RESPAWN_FAILED|n=%u|why=%s|hp=%u",v.number,why,r.hp);return false;}
 const UP oldActor=v.actor;const std::uint64_t oldHandle=v.handle;const U32 oldSlot=v.slot,ults=v.ults,aiUlts=v.aiUlts,respawns=v.respawns+1,offRemakes=v.aiOffRemakes;const bool early=v.early;
 Release(v);const bool deleted=N::Delete(world,oldActor,oldHandle);
 ++v.regroups;Begin(v,chr,v.pick,at,r.hp,now);
 v.slot=sharedSlot;v.early=early;v.ults=ults;v.aiUlts=aiUlts;v.respawns=respawns;v.aiOffRemakes=offRemakes;v.block=N::Block(chr);v.selfWarpUntil=now+SelfWarpMs;
 Log("SINNER_INVASION_RESPAWN|n=%u|count=%u|regroups=%u|why=%s|dist=%.1f|nearest=%.1f|hp=%u/%u|old=%p|deleted=%u|old_slot=%u|chr=%p|slot=%u|red=%u|to=%.1f,%.1f,%.1f",
  v.number,v.respawns,v.regroups,why,static_cast<double>(dist),static_cast<double>(nearest),r.hp,r.maximumHp,reinterpret_cast<void*>(oldActor),unsigned(deleted),oldSlot,
  reinterpret_cast<void*>(chr),v.slot,unsigned(spawnRed),static_cast<double>(at.x),static_cast<double>(at.y),static_cast<double>(at.z));
 return true;
}
// Gives up a sinner no player is near and queues it again. Two can wait at most; with both places taken it stays.
inline bool Requeue(const Invader& v,const N::Reading& r) noexcept {
 auto& s=state;if(s.pending>=s.pendingPicks.size())return false;
 if(!s.pending)s.pendingEarly=v.early;else if(s.pendingEarly!=v.early)return false;
 s.pendingPicks[s.pending]=v.pick;s.pendingCarry[s.pending]={r.hp,v.ults,v.aiUlts,v.respawns+1};++s.pending;return true;
}
// One invader per call while some are still to place: on the trail, a different sinner from the others of this invasion.
inline void Place(UP world,UP player,U32 map,const Position& here,ULONGLONG now) noexcept {
 auto& s=state;if(!s.pending)return;
 // A lost spawn can be queued again by Tend, or the second invader can still be waiting.
 // RollWindow only gates new rolls. Do not bring a daytime retry into the night fight.
 if(nightNoFollow){s.pending=0;s.retryAt=0;return;}
 if(now<s.retryAt)return;
 Invader* slot=nullptr;for(auto& v:s.slots)if(!v.actor){slot=&v;break;}
 if(!slot){Log("SINNER_INVASION_CAP|dropped=%u",s.pending);s.pending=0;return;}
 Position at{};float yaw{};
 if(!SpawnPoint(player,at,yaw)){s.retryAt=now+250;return;}
 const U32 pick=s.pendingPicks[s.pending-1];
 const UP chr=Spawn(world,map,pick,at,yaw,s.numbers+1);
 if(!chr){s.retryAt=now+RetryMs;return;}
 --s.pending;const Carry keep=s.pendingCarry[s.pending];s.pendingCarry[s.pending]={};
 slot->number=++s.numbers;slot->regroups=0;Begin(*slot,chr,pick,at,keep.hp,now);slot->slot=sharedSlot;slot->early=s.pendingEarly;
 slot->ults=keep.ults;slot->aiUlts=keep.aiUlts;slot->respawns=keep.respawns;
 slot->block=N::Block(chr);
 if(s.announced!=s.invasions){s.announced=s.invasions;s.popupAt=now+PopupDelayMs;}   // one popup per invasion, 5 s after its first sinner
 const Who e=Lookup(pick);
 Log("SINNER_INVASION_SPAWN|invasion=%u|n=%u|active=%u|still_to_place=%u|pick=%u|hero=%u|variant=%u|npc=%u|think=%u|profile=%u|ult=%u|chr=%p|map=%08x|yaw=%.2f|at=%.1f,%.1f,%.1f|p=%.1f,%.1f,%.1f|block=%08x|detached=%u|slot=%u|red=%u",
  s.invasions,slot->number,Active(),s.pending,pick,e.hero,e.variant,e.npc,e.think+ChaseThinkOffset,e.profile,unsigned(e.ult),reinterpret_cast<void*>(chr),map,static_cast<double>(yaw),
  static_cast<double>(at.x),static_cast<double>(at.y),static_cast<double>(at.z),static_cast<double>(here.x),static_cast<double>(here.y),static_cast<double>(here.z),slot->block,unsigned(spawnHeld),slot->slot,unsigned(spawnRed));
}
inline U32 UltMarks(UP chr) noexcept {U32 bits=0;for(U32 i=0;i<UltLeftovers.size();++i)if(ChrHas(chr,UltLeftovers[i]))bits|=1u<<i;return bits;}
// An ultimate just started (forced or the AI's own): remember where, for the stele hop and the clean-up.
inline void UltStarted(Invader& v,const N::Reading& r,ULONGLONG now) noexcept {
 v.ultStarted=now;v.cleaned=false;v.preUlt=r.point;v.preYaw=N::Yaw(v.actor);v.steleAt=now+SteleAtMs;v.steleCheck=0;
}
// After the ultimate: no 终极形态 window, no leftovers, and a hop onto the stele.
inline void UltAfter(Invader& v,const N::Reading& r,ULONGLONG now) noexcept {
 if(!v.ultStarted)return;
 if(now-v.ultStarted<UltGoldMs)for(const U32 id:UltGold)if(ChrHas(v.actor,id)&&Unbuff(v.actor,id)){if(++v.goldRemoved<=6)Log("SINNER_ULT_GOLD_REMOVED|n=%u|effect=%u|after_ms=%llu",v.number,id,now-v.ultStarted);}
 if(!v.cleaned&&now-v.ultStarted>=UltCleanMs){
  v.cleaned=true;const U32 before=UltMarks(v.actor);for(const U32 id:UltLeftovers)if(ChrHas(v.actor,id))(void)Unbuff(v.actor,id);
  Log("SINNER_ULT_CLEAN|n=%u|before=%02x|after=%02x|hp=%u/%u",v.number,before,UltMarks(v.actor),r.hp,r.maximumHp);
 }
 if(v.steleAt&&now>=v.steleAt){
  const float f=SteleForward[v.steles%SteleForward.size()];
  const Position to{v.preUlt.x+f*std::sin(v.preYaw),v.preUlt.y+SteleLift,v.preUlt.z+f*std::cos(v.preYaw),1.0F};
  const bool moved=N::Finite(v.preUlt)&&Warp(r.identity,to);
  if(moved)v.selfWarpUntil=now+SelfWarpMs;
  if(moved||now-v.ultStarted>=SteleAtMs+SteleRetryMs){
   Log("SINNER_STELE_HOP|n=%u|try=%u|forward=%.1f|warped=%u|from=%.1f,%.1f,%.1f|yaw=%.2f|to=%.1f,%.1f,%.1f",v.number,v.steles+1,static_cast<double>(f),unsigned(moved),
    static_cast<double>(v.preUlt.x),static_cast<double>(v.preUlt.y),static_cast<double>(v.preUlt.z),static_cast<double>(v.preYaw),static_cast<double>(to.x),static_cast<double>(to.y),static_cast<double>(to.z));
   v.steleAt=0;++v.steles;if(moved){v.steleTo=to;v.steleCheck=now+SteleCheckMs;}
  }
 }
 if(v.steleCheck&&now>=v.steleCheck){
  v.steleCheck=0;
  Log("SINNER_STELE_LANDED|n=%u|try=%u|at=%.1f,%.1f,%.1f|above_ground=%.1f|from_drop=%.1f|hp=%u",v.number,v.steles,static_cast<double>(r.point.x),static_cast<double>(r.point.y),static_cast<double>(r.point.z),
   static_cast<double>(r.point.y-v.preUlt.y),static_cast<double>(v.steleTo.y-r.point.y),r.hp);
 }
}
// The Raider's ultimate without damage: forced a904_640000 within 15 m, then 1261050 (attack rates x0, 5 s) right away.
// The AI's own ultimate shows the clip's TAE effects on it. One ultimate per sinner; a second one is cut by a gesture.
inline constexpr U32 UltLimit=1,UltBlockAction=80000u;
inline void Ultimate(Invader& v,const N::Reading& r,bool known,float dist,ULONGLONG now) noexcept {
 bool natural=false;U32 seen=0;for(const U32 m:UltMarkers)if(ChrHas(v.actor,m)){natural=true;seen=m;break;}
 if(natural&&!v.inUlt&&now>=v.forcedUntil){
  if(v.ults+v.aiUlts>=UltLimit){
   const bool cut=N::Action(r.identity,UltBlockAction);++v.ultBlocks;
   for(const U32 id:UltLeftovers)if(ChrHas(v.actor,id))(void)Unbuff(v.actor,id);
   Log("SINNER_ULT_BLOCKED|n=%u|count=%u|marker=%u|cut=%u|action=%u|marks_after=%02x",v.number,v.ultBlocks,seen,unsigned(cut),UltBlockAction,UltMarks(v.actor));
  }else{
   ++v.aiUlts;const bool h=Buff(v.actor,HarmlessUlt);UltStarted(v,r,now);
   Log("SINNER_ULT|n=%u|how=ai|count=%u|marker=%u|harmless=%u|dist=%.1f|hp=%u",v.number,v.aiUlts,seen,unsigned(h),static_cast<double>(dist),r.hp);
  }
 }
 v.inUlt=natural;
 UltAfter(v,r,now);
 if(v.ults+v.aiUlts>=UltLimit)return;
 if(!v.ultAt){v.ultAt=now+UltFirstMs;return;}
 if(now<v.ultAt||!known||dist>UltRange)return;
 const bool ok=N::Action(r.identity,UltAction);++v.ultTries;
 const bool h=ok&&Buff(v.actor,HarmlessUlt);
 if(ok){++v.ults;v.forcedUntil=now+UltForcedMs;v.ultAt=now+UltEveryMs;UltStarted(v,r,now);}else v.ultAt=now+UltRetryMs;
 if(ok||v.ultTries<=5||v.ultTries%15==0){
  const int index=!ok&&r.identity.behavior?N::ActionIndex(r.identity.behavior,UltAction):-1;
  Log("SINNER_ULT|n=%u|how=forced|try=%u|ok=%u|count=%u|action=%u|index=%d|harmless=%u|dist=%.1f|hp=%u",v.number,v.ultTries,unsigned(ok),v.ults,UltAction,index,unsigned(h),static_cast<double>(dist),r.hp);
 }
}
// 黑夜嘉豪: its own AI (029999_battle override, think 600031014) parries with the shield art, ripostes, then presses
// hookshot -> jump -> ult -> greeting. Here: the air-ult marker, the hook flight, and logs of his and the player's anims.
inline constexpr U32 JhParry=693040040u;
// Current TAE animation (slot found by vtable): the newest queued entry; *write = write index.
inline constexpr UP TimeActVtableRva=0x2c10678;
inline std::atomic<int> timeActSlot{-1};
inline UP TimeAct(UP actor) noexcept {
 const UP modules=Read<UP>(actor+0x1b8);if(!modules)return 0;
 int slot=timeActSlot.load();
 if(slot<0){for(int i=0;i<0x60;++i){const UP m=Read<UP>(modules+i*8);if(m&&Read<UP>(m)==imageBase+TimeActVtableRva){slot=i;break;}}
  if(slot<0)return 0;timeActSlot.store(slot);Log("SINNER_JH_TIMEACT|slot=%d|offset=%x|owner_ok=%u",slot,slot*8,unsigned(Read<UP>(Read<UP>(modules+slot*8)+8)==actor));}
 const UP m=Read<UP>(modules+slot*8);return m&&Read<UP>(m)==imageBase+TimeActVtableRva?m:0;
}
inline int AnimNewest(UP actor,U32* write=nullptr) noexcept {
 const UP ta=actor?TimeAct(actor):0;if(!ta)return -1;
 const U32 w=Read<U32>(ta+0xe8,99);if(w>=10)return -1;if(write)*write=w;
 return Read<std::int32_t>(ta+0x20+((w+9)%10)*0x14,-1);
}
// 0x417850 queues every playing layer again each frame, so the newest entry may be a stance or upper-body layer.
// Finds the newest entry whose id (mod 1e6) lies in [lo,hi); *at = its play time in clip seconds. An ended clip
// lingers for up to ten pushes: compare *at between ticks when that matters.
inline bool AnimQueued(UP actor,int lo,int hi,float* at=nullptr) noexcept {
 const UP ta=actor?TimeAct(actor):0;if(!ta)return false;
 const U32 w=Read<U32>(ta+0xe8,99);if(w>=10)return false;
 for(U32 back=1;back<=10;++back){
  const UP e=ta+0x20+((w+10-back)%10)*0x14;const int id=Read<std::int32_t>(e,-1);
  if(id>=0&&id%1000000>=lo&&id%1000000<hi){if(at)*at=Read<float>(e+8);return true;}
 }
 return false;
}
inline bool IsParried(int anim) noexcept {const int a=anim%1000000;return anim>=0&&(a==5800||a==5810);}   // DamageParryRight/Left (a000_0058x0)
inline const char* JhName(int a) noexcept {
 switch(a){case 693040040:return "shield_parry";case 900500000:return "hook_fire";case 900500005:return "hook_pull";case 900500010:return "hook_move";
  case 202000:return "jump";case 202062:return "jump_air";case 900605000:return "air_pile_bunker";case 900600000:return "ground_pile_bunker";
  case 900600100:return "pile_from_hook";default:break;}
 const int s=a%1000000;if(a>=80000&&a<82000)return "gesture";if(s>=30000&&s<50000)return "attack";if(a>=400000&&a<500000)return "throw";return "-";
}
inline constexpr U32 JhLogCap=600,JhUltMark=1261060u;   // c0000.hks ExecAirUlt lets a COM player with this marker ult in the air
// The native hook never latches onto a player, so his hook fire anim played out on the spot. While that anim runs, fly him
// along the hook: from 0.15 s on, a native warp per frame (15 m/s, facing the player) until 1.6 m short of the player or
// 0.7 s; then 1261261 (0.5 s) lets c0000.hks fire his pending AI jump (the air ult follows).
inline constexpr int JhHookFire=900500000;
inline constexpr U32 JhHookArrived=1261261u,JhFlightLogCap=200;
inline constexpr ULONGLONG JhFlyDelayMs=150,JhFlyMaxMs=700,JhFlyStepCapMs=50;
inline constexpr float JhFlySpeed=15.0F,JhFlyGap=1.6F,JhFlyReach=16.0F;
// Pure: one flight step from at toward to (flat speed, dt capped at 50 ms, y follows in proportion). False when within the gap.
inline bool HookStep(const Position& at,const Position& to,ULONGLONG dtMs,Position& out,float& left) noexcept {
 const float dx=to.x-at.x,dz=to.z-at.z,flat=std::sqrt(dx*dx+dz*dz);left=flat-JhFlyGap;
 if(!(left>0.05F))return false;
 float step=JhFlySpeed*static_cast<float>(dtMs<JhFlyStepCapMs?dtMs:JhFlyStepCapMs)/1000.0F;if(step>left)step=left;
 const float f=step/flat;out={at.x+dx*f,at.y+(to.y-at.y)*f,at.z+dz*f,1.0F};left-=step;return true;
}
inline void HookFlightEnd(Invader& v,const char* why,const Position& at,float left,ULONGLONG now) noexcept {
 v.jhFlyDone=true;const bool marked=Buff(v.actor,JhHookArrived);
 if(v.jhFlights<=JhFlightLogCap)
  Log("SINNER_JH_HOOK_FLIGHT|n=%u|end=%s|steps=%u|refused=%u|ms=%llu|flown=%.1f|left=%.1f|marker=%u",v.number,why,v.jhFlySteps,v.jhFlyMiss,
   now-v.jhFlyAt,static_cast<double>(Flat(v.jhFlyFrom,at)),static_cast<double>(left),unsigned(marked));
}
inline void HookFlight(Invader& v,const N::Reading& r,const Position& here,bool known,int self,ULONGLONG now) noexcept {
 if(self!=JhHookFire){
  if(v.jhFlyAt&&!v.jhFlyDone&&v.jhFlights<=JhFlightLogCap)
   Log("SINNER_JH_HOOK_FLIGHT|n=%u|end=cut|anim=%d|steps=%u|ms=%llu",v.number,self,v.jhFlySteps,now-v.jhFlyAt);
  v.jhFlyAt=0;return;
 }
 if(!v.jhFlyAt){v.jhFlyAt=now?now:1;v.jhFlyLast=now;v.jhFlySteps=0;v.jhFlyMiss=0;v.jhFlyDone=false;v.jhFlyFrom=r.point;++v.jhFlights;return;}
 const ULONGLONG dt=now-v.jhFlyLast;v.jhFlyLast=now;
 if(v.jhFlyDone||now-v.jhFlyAt<JhFlyDelayMs)return;
 if(!known||!N::Finite(here)||!N::Finite(r.point)){HookFlightEnd(v,"no_target",r.point,0.0F,now);return;}
 Position to{};float left{};
 if(v.jhFlySteps==0&&Flat(r.point,here)-JhFlyGap>JhFlyReach){HookFlightEnd(v,"too_far",r.point,Flat(r.point,here)-JhFlyGap,now);return;}
 if(!HookStep(r.point,here,dt,to,left)){HookFlightEnd(v,"arrived",r.point,left,now);return;}
 if(now-v.jhFlyAt>=JhFlyDelayMs+JhFlyMaxMs){HookFlightEnd(v,"timeout",r.point,left+JhFlyGap,now);return;}
 if(Face(r.identity,to,here))++v.jhFlySteps;else ++v.jhFlyMiss;
}
// Logs when the newest animation id changes.
inline void Jiahao(Invader& v,const N::Reading& r,UP player,const Position& here,bool known,float dist,ULONGLONG now) noexcept {
 if(!v.jhWatching){v.jhWatching=true;U32 w=0;const int pa=AnimNewest(player,&w);
  Log("SINNER_JH_WATCH|n=%u|player_newest=%d|write=%u|self_newest=%d|mode=ai_script",v.number,pa,w,AnimNewest(v.actor));}
 if(now>=v.jhMarkAt){v.jhMarkAt=now+1000;
  if(!ChrHas(v.actor,JhUltMark)){const bool ok=Buff(v.actor,JhUltMark);++v.jhMarks;
   if(v.jhMarks<=3||v.jhMarks%20==0)Log("SINNER_JH_ULT_MARK|n=%u|effect=%u|ok=%u|count=%u",v.number,JhUltMark,unsigned(ok),v.jhMarks);}}
 const int self=AnimNewest(v.actor);
 HookFlight(v,r,here,known,self,now);
 if(!known||dist>20.0F||v.jhPaLogs>=JhLogCap)return;
 if(self>=0&&self!=v.jhSelfLast){v.jhSelfLast=self;++v.jhPaLogs;if(self==static_cast<int>(JhParry))++v.jhParries;
  Log("SINNER_JH_SELF_ANIM|n=%u|anim=%d|what=%s|dist=%.1f|hp=%u|t=%llu",v.number,self,JhName(self),static_cast<double>(dist),r.hp,now-v.spawned);}
 const int pa=AnimNewest(player);
 if(pa>=0&&pa!=v.jhPlayerLast){v.jhPlayerLast=pa;
  if(dist<=8.0F){++v.jhPaLogs;if(IsParried(pa))++v.jhParryWins;
   Log("SINNER_JH_PLAYER_ANIM|n=%u|anim=%d|parried=%u|self=%d|parries=%u|wins=%u|dist=%.1f|t=%llu",v.number,pa,unsigned(IsParried(pa)),self,v.jhParries,v.jhParryWins,
    static_cast<double>(dist),now-v.spawned);}}
}
// One invader on the stage: death and banner, buffs, heal, appear action, tracking, re-entry.
inline void Tend(Invader& v,UP world,UP player,U32 map,const Position& here,ULONGLONG now) noexcept {
 auto& s=state;
 // Banner 1 s after death, then the corpse goes.
 if(v.dead){
  if(!v.bannered&&now-v.died>=BannerDelayMs&&now-s.lastBanner>=BannerGapMs){
   v.bannered=true;const bool marked=Mark(player,VanquishedMarker);Watch(VanquishedMarker,now);s.lastBanner=now;
   Log("SINNER_INVASION_BANNER|n=%u|marker=%u|applied=%u",v.number,VanquishedMarker,unsigned(marked));
  }
  // still in the throw of a critical: the game has not had its death yet (no runes, no orb); keep the corpse.
  if(now-v.zeroAt<ThrownHoldMaxMs){const auto c=N::ReadActor(world,v.actor);
   if(c.valid&&c.identity.handle==v.handle&&ThrownAnim(AnimNewest(v.actor))){
    if(!v.thrownHolds++)Log("SINNER_INVASION_THROWN_HOLD|n=%u|anim=%d|since_zero_ms=%llu",v.number,AnimNewest(v.actor),now-v.zeroAt);
    v.died=now;}}
  if(v.bannered&&now-v.died>=CorpseMs){
   if(v.thrownHolds)Log("SINNER_INVASION_THROWN_END|n=%u|frames=%u|since_zero_ms=%llu",v.number,v.thrownHolds,now-v.zeroAt);
   (void)Remove(v,world,"vanquished");}
  return;
 }
 const auto r=N::ReadActor(world,v.actor);
 if(!r.valid||r.identity.handle!=v.handle){(void)Remove(v,world,v.acted?"lost":"lost_before_action");return;}
 // This game re-centres on its player (x/z of everything jump together, SinnerCoop.h): carry the spots kept from
 // earlier frames along (the stele hop's), unless the jump is one of our own warps.
 if(v.seenAt&&now-v.seenAt<=ShiftGapMs&&now>=v.selfWarpUntil){
  const float jx=r.point.x-v.seen.x,jz=r.point.z-v.seen.z;
  if(jx*jx+jz*jz>ShiftJump*ShiftJump){
   v.preUlt.x+=jx;v.preUlt.z+=jz;v.steleTo.x+=jx;v.steleTo.z+=jz;v.asked.x+=jx;v.asked.z+=jz;v.jhFlyFrom.x+=jx;v.jhFlyFrom.z+=jz;++v.shifts;
   if(v.shifts<=ShiftLogCap)Log("SINNER_FRAME_SHIFT|n=%u|count=%u|by=%.1f,%.1f,%.1f|ms=%llu",v.number,v.shifts,static_cast<double>(jx),static_cast<double>(r.point.y-v.seen.y),static_cast<double>(jz),now-v.seenAt);
  }
 }
 v.seen=r.point;v.seenAt=now;
 if(!r.hp){
  // Fell off something right after appearing: not a kill, no banner; put it back on the trail.
  if(now-v.spawned<PopupDelayMs&&v.asked.y-r.point.y>FellDrop){
   Log("SINNER_INVASION_FELL|n=%u|after_ms=%llu|drop=%.1f",v.number,now-v.spawned,static_cast<double>(v.asked.y-r.point.y));
   {const U32 q=s.pending<2?s.pending:1;s.pendingPicks[q]=v.pick;s.pendingCarry[q]={};}if(s.pending<2)++s.pending;s.retryAt=now+1000;(void)Remove(v,world,"fell");return;
  }
  // a death only once HP has stayed 0 for ZeroConfirmMs (HP back = not dead, see below); same frame budget as before.
  if(!v.zeroAt){v.zeroAt=now?now:1;Log("SINNER_INVASION_ZERO|n=%u|anim=%d",v.number,AnimNewest(v.actor));}
  if(now-v.zeroAt<ZeroConfirmMs)return;
  v.dead=true;v.died=now;relicKills.fetch_add(1);Log("SINNER_INVASION_DEAD|n=%u|after_s=%llu|zero_ms=%llu",v.number,(now-v.spawned)/1000,now-v.zeroAt);return;
 }
 if(v.zeroAt){++v.zeroBacks;Log("SINNER_INVASION_ZERO_BACK|n=%u|hp=%u|after_ms=%llu|count=%u",v.number,r.hp,now-v.zeroAt,v.zeroBacks);v.zeroAt=0;}
 if(!v.buffed){
  v.buffed=true;const U32 training=s.curse>>2&3,hardened=s.curse>>4&3,berserk=s.curse>>6&3,armored=s.curse>>10&3,vaccine=s.curse>>14&3;
  const bool t=training&&Buff(v.actor,TrainingRow+training),h=hardened&&Buff(v.actor,HardenedRow+hardened);
  const bool b=berserk&&Buff(v.actor,BerserkRow+berserk),a=armored&&Buff(v.actor,ArmoredRow+armored),x=vaccine&&Buff(v.actor,VaccineRow+vaccine);
  U32 native=0;const bool c=Correct(v.actor,native),d=v.early&&Buff(v.actor,DayOneRow),red=ChrHas(v.actor,RedPhantomRow)||Buff(v.actor,RedPhantomRow);
#if ELDENNR_COOP_TEST_BUILD
  {const bool w=Buff(v.actor,TestWeakRow);Log("SINNER_TEST_WEAK|n=%u|row=%u|ok=%u",v.number,TestWeakRow,unsigned(w));}
#endif
  v.healed=false;
  Log("SINNER_INVASION_BUFF|n=%u|correction=%u|training=%u/%u|hardened=%u/%u|berserk=%u/%u|armored=%u/%u|vaccine=%u/%u|day_one=%u/%u|red=%u|hp=%u|max_hp=%u|native=%u",v.number,unsigned(c),training,unsigned(t),hardened,unsigned(h),
   berserk,unsigned(b),armored,unsigned(a),vaccine,unsigned(x),unsigned(v.early),unsigned(d),unsigned(red),r.hp,r.maximumHp,native);
 }
 // maxHpRate raises the maximum on a later update; refill once it shows (give up after 2.5 s)
 if(!v.healed&&now-v.spawned>=HealDelayMs&&(r.hp<r.maximumHp||now-v.spawned>=2500)){
  v.healed=true;const U32 target=v.carryHp&&v.carryHp<r.maximumHp?v.carryHp:r.maximumHp;
  const bool ok=r.hp!=target&&N::Hp(r.identity,target);
  Log("SINNER_INVASION_HEAL|n=%u|after_ms=%llu|hp=%u|max_hp=%u|target=%u|set=%u",v.number,now-v.spawned,r.hp,r.maximumHp,target,unsigned(ok));
 }
 if(!v.acted&&now-v.spawned<ActionWindowMs){
  if(N::Action(r.identity,AppearAction)){v.acted=true;Log("SINNER_INVASION_APPEAR|n=%u|action=%u|after_ms=%llu",v.number,AppearAction,now-v.spawned);}
  else if(now-v.spawned+20>=ActionWindowMs)Log("SINNER_INVASION_APPEAR_MISSED|n=%u|action=%u",v.number,AppearAction);
 }
 if(!v.aiChecked&&now-v.spawned>=PopupDelayMs){
  v.aiChecked=true;
  if(r.aiKnown&&!r.aiEnabled){const bool on=N::Ai(r.identity,true);Log("SINNER_INVASION_AI_ON|n=%u|ok=%u",v.number,unsigned(on));}
 }
 float dist{},dy{};const bool known=Apart(r.point,here,dist,dy);   // from this player (the room owner in a team)

 float closest=dist,closestDy=dy,mate{},mateDy{};bool closestKnown=known;
 const bool mateKnown=v.slot!=sinner_share::NoSlot&&coop::NearestMate(r.point,now,mate,mateDy);
 if(mateKnown&&(!closestKnown||mate<closest)){closest=mate;closestDy=mateDy;closestKnown=true;}
 // Lost every player (100 m from the nearest, or stuck below the nearest), or 200 m from the room owner whose game is the
 // only one simulating it.
 const bool below=closestKnown&&closestDy<-DropDepth&&closest<=BelowDistance,distant=(closestKnown&&closest>LeashDistance)||(known&&dist>OwnerLeashDistance);
 if(!v.placed&&now-v.spawned>=PlacedMs){
  v.placed=true;
  // a re-entry warp the game took but did not carry out (the sinner is still as far): make it again instead
  if(v.rejoining&&distant)v.respawnDue=true;
  v.rejoining=false;
  Log("SINNER_INVASION_PLACED|n=%u|asked=%.1f,%.1f,%.1f|now=%.1f,%.1f,%.1f|drop=%.1f|dist=%.1f|dy=%.1f|missed=%u",v.number,static_cast<double>(v.asked.x),static_cast<double>(v.asked.y),static_cast<double>(v.asked.z),
   static_cast<double>(r.point.x),static_cast<double>(r.point.y),static_cast<double>(r.point.z),static_cast<double>(v.asked.y-r.point.y),static_cast<double>(dist),static_cast<double>(dy),unsigned(v.respawnDue));
 }
 SteleRegister(v,now);(void)UltIframesOff(v.actor,true);   // every frame, idempotent (also without GameplayFixes)
 {const Who w=Lookup(v.pick);if(w.ult)Ultimate(v,r,closestKnown,closest,now);if(w.script==ScriptJiahao&&v.aiChecked)Jiahao(v,r,player,here,known,dist,now);}
 if(now-v.tracked>=TrackMs){
  v.tracked=now;
  Log("SINNER_INVASION_TRACK|n=%u|dist=%.1f|dy=%.1f|known=%u|mate=%.1f|mate_dy=%.1f|mate_known=%u|hp=%u/%u|ai=%u/%u|action=%u|ult_marks=%02x|map=%08x|p=%.1f,%.1f,%.1f|i=%.1f,%.1f,%.1f|block=%08x|held=%p|shifts=%u",
   v.number,static_cast<double>(dist),static_cast<double>(dy),unsigned(known),static_cast<double>(mate),static_cast<double>(mateDy),unsigned(mateKnown),r.hp,r.maximumHp,unsigned(r.aiKnown),unsigned(r.aiEnabled),
   r.currentAction,UltMarks(v.actor),map,static_cast<double>(here.x),static_cast<double>(here.y),static_cast<double>(here.z),static_cast<double>(r.point.x),static_cast<double>(r.point.y),static_cast<double>(r.point.z),
   v.block,reinterpret_cast<void*>(N::BlockObject(v.actor)),v.shifts);
 }
 // Switched off next to this: made again on the trail, at most OffRemakeCap times (MakeMap covers the
 // overlay block; this is for a case not seen yet).
 if(!r.aiKnown&&known&&dist<=OffNearDistance&&now-v.spawned>=OffNearMs&&Hp(player)){
  if(!v.aiOffSince)v.aiOffSince=now;
  if(now-v.aiOffSince>=OffNearMs&&v.aiOffRemakes<OffRemakeCap&&StageArea(map)&&now>=v.retryWarp){
   Position at{};float yaw{};
   if(SpawnPoint(player,at,yaw)){
    const U32 tries=v.aiOffRemakes+1;
    if(Respawn(v,world,map,r,at,yaw,"switched_off",dist,closest,now)){v.aiOffRemakes=tries;return;}
    v.aiOffRemakes=tries;v.retryWarp=now+RespawnRetryMs;
   }
  }
 }else v.aiOffSince=0;
 // Lost: warp the same sinner onto this player's trail and play the entrance again; made again where the warp does not
 // work (Respawn). No cap.
 const bool stuck=v.respawnDue&&(distant||below);
 if((stuck||now-v.spawned>=PopupDelayMs)&&(distant||below)){
  if(!v.farSince)v.farSince=now;
  //仇家上门 alone rolls by day
  // only, but a day sinner that lost the players was warped back onto their trail at night too, into the night boss fight.
  // At night below 连夜追杀 a lost one leaves instead (one still fighting stays).
  if(nightNoFollow&&(stuck||now-v.farSince>=(below?DropMs:LeashMs))){(void)Remove(v,world,"night_no_follow");return;}
  if((stuck||now-v.farSince>=(below?DropMs:LeashMs))&&StageArea(map)&&now>=v.retryWarp){
   Position at{};float yaw{};
   if(SpawnPoint(player,at,yaw)){
    if(stuck){
     if(Respawn(v,world,map,r,at,yaw,v.refusals>=RespawnRefusals?"warp_refused":"warp_missed",dist,closest,now))return;
     if(++v.remakeFails>=RemakeFails&&closestKnown&&closest>LeashDistance&&Requeue(v,r)){
      Log("SINNER_INVASION_REQUEUE|n=%u|fails=%u|nearest=%.1f|hp=%u|pending=%u",v.number,v.remakeFails,static_cast<double>(closest),r.hp,s.pending);
      s.retryAt=now+1000;(void)Remove(v,world,"requeued");return;
     }
     v.respawnDue=false;v.refusals=0;v.retryWarp=now+RespawnRetryMs;return;   // not made: warp again meanwhile
    }
    const bool moved=Warp(r.identity,at);
    if(!moved&&++v.refusals>=RespawnRefusals)v.respawnDue=true;
    Log("SINNER_INVASION_REENTER|n=%u|count=%u|why=%s|dist=%.1f|dy=%.1f|nearest=%.1f|nearest_dy=%.1f|warped=%u|refused=%u|hp=%u|to=%.1f,%.1f,%.1f",v.number,v.regroups+1,below?"below":"far",
     static_cast<double>(dist),static_cast<double>(dy),static_cast<double>(closest),static_cast<double>(closestDy),unsigned(moved),v.refusals,r.hp,static_cast<double>(at.x),static_cast<double>(at.y),static_cast<double>(at.z));
    if(!moved){v.retryWarp=now+1000;return;}
    v.selfWarpUntil=now+SelfWarpMs;++v.regroups;v.spawned=now;v.tracked=now;v.asked=at;v.acted=false;v.placed=false;v.farSince=0;v.waitLogged=false;v.refusals=0;v.rejoining=true;
   }else{
    if(!v.waitLogged){v.waitLogged=true;
     Log("SINNER_INVASION_REENTER_WAIT|n=%u|why=%s|dist=%.1f|dy=%.1f|nearest=%.1f|nearest_dy=%.1f|kept=%u|level=%u|hp=%u",v.number,below?"below":"far",static_cast<double>(dist),
      static_cast<double>(dy),static_cast<double>(closest),static_cast<double>(closestDy),trail.count,unsigned(trail.level),r.hp);}
    if(below&&now-v.farSince>=DropMs+StuckBelowMs){(void)Remove(v,world,"stuck_below");return;}
   }
  }
 }else{v.farSince=0;v.waitLogged=false;v.refusals=0;v.respawnDue=false;}
}
// A shuffled deck over every pick: each comes once before any comes again.
inline U32 Deal() noexcept {
 auto& s=state;constexpr U32 count=PickCount();
 if(!s.deckLeft||s.deckLeft>count){
  for(U32 i=0;i<count;++i)s.deck[i]=i;
  for(U32 i=count-1;i>0;--i){const U32 j=Random()%(i+1);const U32 x=s.deck[i];s.deck[i]=s.deck[j];s.deck[j]=x;}
  s.deckLeft=count;Log("SINNER_INVASION_DECK|picks=%u|new=%u",count,NewCount);
 }
 return s.deck[--s.deckLeft];
}
}
#include "SinnerCoop.h"
namespace sinner_invasion {
inline bool coopOffLogged{};
// A 0 from Abyss shorter than CurseHoldMs reads as the last value (see CurseHoldMs).
inline U32 Hold(State& s,U32 curse,ULONGLONG now) noexcept {
 if(curse){
  if(s.blipFrom){if(s.blips<=BlipLogCap)Log("SINNER_INVASION_CURSE_BLIP|count=%u|ms=%llu|same=%u",s.blips,now-s.blipFrom,unsigned(curse==s.held));s.blipFrom=0;}
  s.held=curse;s.heldAt=now;return curse;
 }
 if(!s.held)return 0;
 if(now-s.heldAt<CurseHoldMs){if(!s.blipFrom){s.blipFrom=now;++s.blips;}return s.held;}
 Log("SINNER_INVASION_CURSE_BLIP|count=%u|ms=%llu|held_out=1",s.blips,now-s.heldAt);s.held=0;s.blipFrom=0;return 0;
}
// day: the project's mirrors 7592..7594 of the day flags 7500 / 7505 / 7510. night: that day's night-boss fight, 7501 on
// day 1 / 7506 on day 2 (set when the last ring closes, or on entering the boss area from 23:00; group 7 keeps them for
// the whole run, so each is read on its own day only); day 3 is the nightlord's.
struct Phase {int day{};bool night{};};
inline Phase PhaseOf(const abyss_flag_abi::Snapshot& f) noexcept {
 using abyss_flag_abi::Bit;
 if(Bit(f,7594)==1)return {3,true};
 if(Bit(f,7593)==1)return {2,Bit(f,7506)==1};
 if(Bit(f,7592)==1)return {1,Bit(f,7501)==1};
 return {};
}
inline Phase FlagPhase() noexcept {   // RelicDirectM0.h Day(): day -1 unreadable, 0 no day flag (the hub, before landing)
 abyss_flag_abi::Snapshot f{};if(!abyss_core_flags::SnapshotNow(f))return {-1,false};
 return PhaseOf(f);
}
// Between runs (the Roundtable Hold, QuestSystem.h, or no day flag for DayZeroMs) nothing is landed; day 1 then starts one.
// DM's worker observes both holds even when a world pause stops update callbacks.
// Only scheduled arrivals move. Existing actors and co-op messages still run during shrink pause.
struct PauseClock {
 ULONGLONG total{},last{};bool paused{};
 ULONGLONG Sample(ULONGLONG packed,ULONGLONG now,bool world) noexcept {
  const auto measured=packed>>1;
  const auto gap=last&&now>=last?now-last:0;
  const auto delta=measured>=total?measured-total:0;
  const auto spent=(world||paused)&&!packed?gap:delta;
  last=now;total=measured;paused=world||(packed&1)!=0;
  return gap?spent:0;
 }
};
inline PauseClock clockHold{};
inline ULONGLONG PauseSample(ULONGLONG now) noexcept {
 using ClockFn=ULONGLONG(__cdecl*)();
 static ClockFn get{};static ULONGLONG again{};
 if(!get&&now>=again){
  again=now+5000;
  if(const auto m=GetModuleHandleW(L"NightreignDamageMeter.dll")){
   auto f=GetProcAddress(m,"DamageMeterInvasionPauseV1");
   MEMORY_BASIC_INFORMATION info{};
   if(f&&VirtualQuery(reinterpret_cast<const void*>(f),&info,sizeof info)&&info.AllocationBase==m)get=reinterpret_cast<ClockFn>(f);
  }
 }
 return get?get():0;
}
inline void ReadDay(ULONGLONG now) noexcept {
 if(now<run.readAt)return;
 run.readAt=now+DayReadMs;
 const bool hub=quest::atHub.load();const Phase phase=hub?Phase{}:FlagPhase();if(phase.day<0)return;
 const int day=phase.day;
 if(phase.night!=run.night){run.night=phase.night;Log("SINNER_INVASION_NIGHT|day=%d|night=%u",day,unsigned(phase.night));}
 if(!day){
  if(!run.zeroSince)run.zeroSince=now;
  if((run.day||run.landed)&&(hub||now-run.zeroSince>=DayZeroMs)){
   Log("SINNER_INVASION_DAY|day=0|was=%d|invasions=%u|hub=%u",run.day,run.today,unsigned(hub));run.day=0;run.landed=0;
  }
  return;
 }
 run.zeroSince=0;if(day==run.day)return;
 if(NewRun(run.day,day)){coop::ResetDeaths(0,0);run.landed=now;Log("SINNER_INVASION_LANDED|was=%d|first_roll_in_s=%llu",run.day,FirstRollMs/1000);}
 else Log("SINNER_INVASION_DAY|day=%d|was=%d|invasions=%u",day,run.day,run.today);
 if(day==3)run.clearField=true;   // the nightlord's arena: whatever is still in the field stays out of reach
 run.day=day;run.today=0;run.capLogged=false;
}
inline void Step(UP player,UP data,bool available) noexcept {
 auto& s=state;const auto now=GetTickCount64();
 const UP world=available?N::World():0;
 if(!available||!player||player!=LocalPlayer()||!data||data!=LocalData()||!world){
  // Keep the slots: back in the same world they are tended again; in another one Remove deletes whatever still resolves.
  if((Active()||s.pending)&&!s.lost){s.lost=true;Log("SINNER_INVASION_WORLD_LOST|active=%u|pending=%u|kept=1",Active(),s.pending);s.pending=0;s.popupAt=0;}
  return;
 }
 if(!abiChecked){abiChecked=true;abiMiss=N::Abi();
  if(abiMiss){s.disabled=true;Log("SINNER_INVASION_DISABLED|native_guard=%llx",static_cast<unsigned long long>(abiMiss));return;}}
 if(player!=s.player||world!=s.world){
  for(auto& v:s.slots)if(v.actor)(void)Remove(v,world,"world_changed");   // a leftover that still resolves holds an old block
  Reset(player,world,now);Log("SINNER_INVASION_ARMED|owner=core|player=%p|first_roll_in_s=%llu|max=%u|picks=%u|new=%u|deck_left=%u|ult_iframes_hook=%u|gf_stele=%u|day=%d|today=%u",reinterpret_cast<void*>(player),RollMs/1000,MaxInvaders,PickCount(),NewCount,s.deckLeft,unsigned(ultFlagHooked.load()),unsigned(SteleFilter()!=nullptr),run.day,run.today);}
 if(s.lost){s.lost=false;Log("SINNER_INVASION_WORLD_BACK|active=%u",Active());}
 const bool beforeHold=clockHold.paused;
 const auto frozen=clockHold.Sample(PauseSample(now),now,relic_sys::items::Paused());
 if(frozen){
  if(run.landed)run.landed+=frozen;
  if(s.next)s.next+=frozen;
  if(s.pending&&s.retryAt)s.retryAt+=frozen;
 }
 if(beforeHold!=clockHold.paused)Log("SINNER_INVASION_PAUSE|on=%u|next_ms=%llu|pending=%u",unsigned(clockHold.paused),s.next>now?s.next-now:0,s.pending);
 ReadDay(now);
 if(run.clearField){
  run.clearField=false;
  if(Active()||s.pending)Log("SINNER_INVASION_FIELD_CLEAR|day=%d|active=%u|pending=%u",run.day,Active(),s.pending);
  for(auto& v:s.slots)if(v.actor)(void)Remove(v,world,"nightlord");
  s.pending=0;s.popupAt=0;
 }
 Observe(player,now);
 const U32 map=N::Map();
 const auto here=N::CurrentPoint(player);
 if(map!=s.lastMap){
  const auto& last=trail.b;
  Log("SINNER_INVASION_MAP|map=%08x|field=%u|p=%.1f,%.1f,%.1f|before=%.1f,%.1f,%.1f",map,unsigned(FieldArea(map)),
   static_cast<double>(here.x),static_cast<double>(here.y),static_cast<double>(here.z),static_cast<double>(last.x),static_cast<double>(last.y),static_cast<double>(last.z));
  s.lastMap=map;
 }
 if(FieldTile(map))s.fieldTile=map;
 Remember(here,N::Placement(player),now);
 const U32 curse=Hold(s,SinnerTiers(now),now);
 const bool coopHost=(curse&0x200u)&&coop::HostReady();coopSpawn=coopHost&&!(curse&0x100u);
 if(curse!=s.curse){
  const U32 before=Feud(s.curse==0xffffffffu?0:s.curse,coopHost),feud=Feud(curse,coopHost);
  Log("SINNER_INVASION_CURSE|feud=%u|training=%u|hardened=%u|berserk=%u|armored=%u|company=%u|vaccine=%u|solo=%u|team=%u|team_owner=%u|active=%u",curse&3,curse>>2&3,curse>>4&3,curse>>6&3,curse>>10&3,curse>>12&3,curse>>14&3,curse>>8&1,curse>>9&1,unsigned(coopHost),unsigned(feud!=0));
  s.curse=curse;
  if(feud&&feud!=before){s.chance=BaseChance;s.next=now+(ELDENNR_COOP_TEST_BUILD?TestGapMs:RollMs);}
 }
 coop::Tick(world,player,map,here,now,curse);   // the room: the owner sends the stage, teammates keep their copies
 if((curse&0x200u)&&(curse&3u)&&coop::Host()&&!coopHost&&!coopOffLogged){coopOffLogged=true;Log("SINNER_COOP_HOST_OFF|why=%s",!sinner_share::Ready()?"natives":"p2p");}
 // the sinners already on the stage
 nightNoFollow=run.night&&Feud(curse,coopHost)<FeudAllDay;   //  (Tend)
 for(auto& v:s.slots)if(v.actor)Tend(v,world,player,map,here,now);
 if(s.popupAt&&now>=s.popupAt){
  s.popupAt=0;const bool marked=Mark(player,PopupMarker);Watch(PopupMarker,now);++s.popups;
  Log("SINNER_INVASION_POPUP|invasion=%u|marker=%u|applied=%u|active=%u",s.invasions,PopupMarker,unsigned(marked),Active());
 }
 const U32 feud=Feud(curse,coopHost);
 if(!feud){s.next=now+RollMs;s.pending=0;return;}
 if(clockHold.paused)return;
 const bool stageReady=StageArea(map)&&Hp(player);
 if(stageReady)Place(world,player,map,here,now);
 if(!stageReady){if(s.next<now+ReenterDelayMs)s.next=now+ReenterDelayMs;return;}
 const U32 players=coopSpawn?coop::party.count:1u;
#if ELDENNR_COOP_TEST_BUILD
 if(s.pending||Active()){if(s.next<now+TestGapMs)s.next=now+TestGapMs;return;}
 if(now<s.next||!RollWindow(feud,run.night,map))return;
 s.next=now+TestGapMs;s.chance=100;
#else
 // one at a time: no roll until CooldownMs after the stage was last occupied (a team of 3+: CooldownMs after the roll)
 if(players<3&&(s.pending||Active())){const ULONGLONG open=now+CooldownMs;if(s.next<open)s.next=open;}
 if(!run.landed||now<run.landed+FirstRollMs){const ULONGLONG open=run.landed?run.landed+FirstRollMs:now+RollMs;if(s.next<open)s.next=open;return;}
 if(run.today>=DayCap){if(!run.capLogged){run.capLogged=true;Log("SINNER_INVASION_DAY_CAP|day=%d|invasions=%u|cap=%u",run.day,run.today,DayCap);}return;}
 if(!RollWindow(feud,run.night,map))return;   // 轻 in a night-boss fight / the nightlord's arena: clock and chance wait
 if(s.pending||now<s.next)return;
 s.next=now+RollMs;
#endif
 const U32 active=Active();
 if(!MayRoll(active,players)){if(!s.capLogged)Log("SINNER_INVASION_FULL|active=%u|players=%u|roll_skipped=1",active,players);s.capLogged=true;return;}
 s.capLogged=false;
 const U32 roll=Random()%100u;++s.rolls;
 if(roll>=s.chance){
  const U32 next=s.chance+ChanceStep>100?100:s.chance+ChanceStep;
  Log("SINNER_INVASION_ROLL|feud=%u|roll=%u|chance=%u|result=miss|next_chance=%u|active=%u",feud,roll,s.chance,next,active);
  s.chance=next;return;
 }
 // an invasion: one sinner, and with 罪人结伴 sometimes a second (different) one, as room allows
 const U32 company=s.curse>>12&3;const bool pair=company&&Random()%100u<CompanyChance[company]&&active+2<=MaxInvaders;
 s.pendingCarry={};s.pendingPicks[0]=Deal();s.pendingPicks[1]=Deal();if(s.pendingPicks[1]==s.pendingPicks[0])s.pendingPicks[1]=Deal();
 const bool early=run.day<=1;
 const U32 was=s.chance;s.pending=pair?2:1;s.pendingEarly=early;s.retryAt=0;s.chance=BaseChance;++s.invasions;++run.today;
#if !ELDENNR_COOP_TEST_BUILD
 s.next=now+CooldownMs;
#endif
 Log("SINNER_INVASION_ROLL|feud=%u|roll=%u|chance=%u|result=invade|invasion=%u|sinners=%u|company=%u|active=%u|day=%d|today=%u/%u|early=%u|night=%u|map=%08x|players=%u",feud,roll,was,s.invasions,s.pending,company,active,
  run.day,run.today,DayCap,unsigned(early),unsigned(run.night),map,players);
}
inline void Tick(UP player,UP data,bool available) noexcept {
 if(state.disabled)return;
 __try {Step(player,data,available);}
 __except(EXCEPTION_EXECUTE_HANDLER){state.disabled=true;Log("SINNER_INVASION_DISABLED|exception=%08X",GetExceptionCode());}
}
#ifdef NATIVE_SELFTEST
// Own function: Fixtures holds objects with destructors, where MSVC allows no __try. The test exe stands in for the game
// image so the stack scan has return addresses to find.
__declspec(noinline) inline bool ThrownFixture(sinner_share::Fault& f,char* at,std::size_t size) noexcept {
 const UP saved=imageBase;imageBase=reinterpret_cast<UP>(GetModuleHandleW(nullptr));
 const ULONG_PTR args[2]={1,0x1234};bool caught=false;
 __try{RaiseException(EXCEPTION_ACCESS_VIOLATION,0,2,args);}__except(sinner_share::Catch(GetExceptionInformation(),f)){caught=true;}
 sinner_share::Where(imageBase+0x10,at,size);
 imageBase=saved;return caught;
}
inline int Fixtures() noexcept {
 int failures=0,checks=0;auto require=[&](bool ok,const char* name){++checks;if(!ok){printf("SINNER_INVASION_FIXTURE_FAIL|%s\n",name);++failures;}};
 auto same=[](float a,float b){return std::fabs(a-b)<1e-4F;};
 const Position o{0,0,0,1};Position out{};float left{};
 require(HookStep(o,Position{0,0,10,1},16,out,left)&&same(out.z,0.24F)&&same(out.x,0)&&same(left,10-1.6F-0.24F),"hook_step_15ms");
 require(HookStep(o,Position{0,0,10,1},1000,out,left)&&same(out.z,0.75F),"hook_step_caps_dt_50ms");
 require(HookStep(o,Position{0,1,2,1},50,out,left)&&same(out.z,0.4F)&&same(out.y,0.2F)&&same(left,0),"hook_step_stops_at_gap_y_follows");
 require(!HookStep(o,Position{0,0,1.6F,1},16,out,left)&&!HookStep(o,o,16,out,left),"hook_step_arrived");
 require(Feud(0x101u)==1&&Feud(0x003u)==0&&Feud(0x103u)==3&&Feud(0x203u)==0&&Feud(0x203u,true)==3&&Feud(0x003u,true)==0,"feud_solo_or_team_owner");
 require(sinner_share::High(5,75)==((5u<<11)|75u)&&sinner_share::AliasShape(0x7e123456u)&&!sinner_share::AliasShape(0xffffffffu),"share_entity_id");
 {using sinner_share::Bind;using sinner_share::BindChange;const U32 a=0x7e000001u,b=0x7e000002u;
  require(BindChange(a,true,a,true,3)==Bind::Same&&BindChange(a,true,a,false,0)==Bind::Rebind&&BindChange(a,true,a,false,1)==Bind::Busy&&
   BindChange(b,false,a,false,0)==Bind::Rebind&&BindChange(b,false,a,true,2)==Bind::Busy,"share_rebind_on_owner_change");}
 // A construction that throws: the record is kept with game return addresses, and the slot it left is cleared like 0x397bf0.
 {sinner_share::Fault f{};char at[64]{};
  require(ThrownFixture(f,at,sizeof at)&&f.code==EXCEPTION_ACCESS_VIOLATION&&f.access==1&&f.target==0x1234&&f.at&&f.count>0&&strcmp(at,"nightreign+10")==0,"share_fault_record");}
 {alignas(16) U8 table[sinner_share::Slots*16]{};const UP t=reinterpret_cast<UP>(table);
  auto put=[&](U32 s,UP chr){memcpy(table+s*16,&chr,sizeof chr);table[s*16+8]=0x34;table[s*16+9]=0x12;table[s*16+0xa]=0xff;};
  put(71,0x1111);put(72,0x2222);
  bool ok=sinner_share::Evict(t,72)==0x2222&&Read<UP>(t+72*16)==0&&table[72*16+8]==0&&table[72*16+9]==0&&table[72*16+0xa]==0xf8;
  ok&=Read<UP>(t+71*16)==0x1111&&table[71*16+8]==0x34&&table[71*16+0xa]==0xff;
  ok&=sinner_share::Evict(t,72)==0&&sinner_share::Evict(t,sinner_share::Slots)==0&&sinner_share::Evict(0,72)==0;
  require(ok,"share_fault_slot_cleared");}
 require(sizeof sinner_share::NetNpcBytes==10&&sinner_share::NetNpcBytes[0]==0x40&&sinner_share::NetNpcBytes[9]==0x08&&sinner_share::NetNpcOffset>=0xEA80&&
  sinner_share::NetNpcOffset+sinner_share::NetNpcLimit<=UltRelayOffset&&sinner_share::OriginalAt+sizeof sinner_share::NetNpcBytes+14<=sinner_share::NetNpcLimit,"share_net_npc_relay");
 require(sizeof sinner_share::EntryResetBytes==18&&sinner_share::EntryResetBytes[2]==0x0a&&sinner_share::EntryResetBytes[3]==0xf8&&sinner_share::EntryResetBytes[17]==0xc3,"share_entry_reset_guard_shape");
 {const Code g=sinner_share::SelectionGate(0x140000000ull,0x140000010ull,0x140000020ull);require(g.b.size()<=sinner_share::IdRelayOffset-sinner_share::GateOffset&&sinner_share::PageEnd<=0x10000&&UltRelayOffset+UltRelayLimit<=sinner_share::GateOffset,"share_near_page_fits");}
 {coop::StateMsg m{};m.count=2;const U32 b=coop::StateBytes(2);m.h={coop::Magic,coop::Version,coop::KindState,static_cast<std::uint16_t>(b),77,1,0x7e000001u,9};
  require(b==56+2*56&&coop::ValidState(&m,b,77)&&!coop::ValidState(&m,b,78)&&!coop::ValidState(&m,b+56,77)&&!coop::ValidState(&m,b-1,77),"coop_state_wire_v4");
  m.h.version=3;require(!coop::ValidState(&m,b,77),"coop_state_old_version");m.h.version=coop::Version;
  m.h.alias=5;require(!coop::ValidState(&m,b,77),"coop_state_alias");
  coop::ViewMsg v{};v.h={coop::Magic,coop::Version,coop::KindView,static_cast<std::uint16_t>(sizeof v),77,1,0x7e000001u,9};v.slot=75;require(coop::ValidView(&v,sizeof v,77)&&!coop::ValidState(&v,sizeof v,77),"coop_view_wire");
  v.slot=76;require(!coop::ValidView(&v,sizeof v,77),"coop_view_slot");}
 // Frame: the first sample sets it; slow samples refine, fast ones barely; a lone far sample is ignored, three that agree
 // take the new frame; y only once it is clearly off.
 {coop::Frame f{};bool ok=coop::Measure(f,30,0.2F,-8,0)&&same(f.dx,30)&&same(f.dz,-8);
  ok&=!coop::Measure(f,31,0.2F,-8,0)&&same(f.dx,30.3F);
  ok&=!coop::Measure(f,31.3F,0.2F,-8,9)&&same(f.dx,30.33F);
  ok&=!coop::Measure(f,0,0,0,0)&&same(f.dx,30.33F)&&f.jumps==1;
  ok&=!coop::Measure(f,30.6F,0.2F,-8,0)&&f.jumps==0;
  ok&=!coop::Measure(f,-1,0,6,9)&&!coop::Measure(f,0,0,7,9)&&f.jumps==2&&coop::Measure(f,1,0,6,9)&&same(f.dx,1)&&same(f.dz,6)&&f.resets==1&&f.jumps==0;
  ok&=!coop::Measure(f,40,0,6,9)&&!coop::Measure(f,-40,0,6,9)&&f.jumps==1&&same(f.dx,1);
  const Position a=coop::Into(f,Position{10,5,10,1});ok&=same(a.x,11)&&same(a.y,5)&&same(a.z,16);
  f.dy=4;ok&=same(coop::Into(f,Position{0,5,0,1}).y,9);
  require(ok,"coop_frame_estimate");}
 require(coop::Newer(5,4)&&!coop::Newer(4,4)&&!coop::Newer(3,4)&&coop::Newer(0,0xffffffffu),"coop_seq_newer_wraps");
 {coop::Entry e{};e.x=10;e.y=1;e.z=-4;e.vx=10;e.vz=-2;
  const Position a=coop::Lead(e,0),b=coop::Lead(e,1000);
  require(same(a.x,10.6F)&&same(a.z,-4.12F)&&same(a.y,1)&&same(b.x,12.5F)&&same(b.z,-4.5F),"coop_lead_age_capped");}
 // A copy's placement point is rewritten only past 0.5 m, and never from or to an unknown point.
 require(!coop::Off(Position{1,2,3,1},Position{1.3F,2,3.3F,1})&&coop::Off(Position{1,2,3,1},Position{1,2.6F,3,1})&&coop::Off(Position{0,0,0,1},Position{30,0,-8,1})&&!coop::Off(Position{NAN,0,0,1},Position{0,0,0,1})&&!coop::Off(Position{0,0,0,1},Position{0,NAN,0,1}),"coop_placement_rewrite_gap");
 {float v[3]{};coop::Velocity(Position{0,0,0,1},1000,Position{1,0,0.5F,1},1100,v);bool ok=same(v[0],10)&&same(v[2],5)&&same(v[1],0);
  coop::Velocity(Position{0,0,0,1},1000,Position{1,0,0,1},1020,v);ok&=v[0]==0;
  coop::Velocity(Position{0,0,0,1},1000,Position{40,0,0,1},1100,v);ok&=v[0]==0;
  coop::Velocity(Position{0,0,0,1},1000,Position{10,0,0,1},1100,v);ok&=same(v[0],coop::MaxSpeed);
  coop::Velocity(Position{0,0,0,1},0,Position{1,0,0,1},1100,v);ok&=v[0]==0;require(ok,"coop_velocity_guards");}
 {const auto party=coop::party;const auto roster=coop::roster;
  coop::party={};coop::party.role=2;coop::party.count=2;coop::party.lobby=77;coop::party.owner=coop::party.self=1;coop::party.members[0]=1;coop::party.members[1]=2;
  coop::roster={};coop::roster.count=2;coop::roster.readAt=10000;
  coop::roster.mates[0]={0x1000,1,2,Position{0,0,50,1},100};coop::roster.mates[1]={0x2000,2,3,Position{0,-9,20,1},0};
  float d{},dy{};bool ok=coop::NearestMate(Position{0,0,0,1},10500,d,dy)&&same(d,50)&&same(dy,0);
  ok&=!coop::NearestMate(Position{0,0,0,1},11001,d,dy);
  coop::roster.mates[1].hp=5;ok&=coop::NearestMate(Position{0,0,0,1},10500,d,dy)&&same(d,20)&&same(dy,9);
  coop::roster.mates[0].hp=coop::roster.mates[1].hp=0;ok&=!coop::NearestMate(Position{0,0,0,1},10500,d,dy);coop::roster.mates[0].hp=100;
  coop::party.role=3;coop::party.self=2;ok&=!coop::NearestMate(Position{0,0,0,1},10500,d,dy);
  require(ok,"coop_nearest_mate_fresh_alive_owner");coop::party=party;coop::roster=roster;}
 require(FieldArea(0x3c2c2800u)&&!FieldArea(0x0b000000u)&&!FieldArea(0xffffffffu),"field_area");
 require(FieldTile(0x3c2a2650u)&&!FieldTile(0x221e0114u)&&!FieldTile(0xffffffffu)&&!FieldTile(0)&&MakeMap(0x221e0114u,0x3c2a2650u)==0x3c2a2650u&&
  MakeMap(0x320b1501u,0x3c2a2420u)==0x3c2a2420u&&MakeMap(0x28000306u,0x3c2b2650u)==0x3c2b2650u&&MakeMap(0x3c2b2520u,0x3c2a2420u)==0x3c2b2520u&&
  MakeMap(0x1e00010au,0)==0x1e00010au&&MakeMap(0x13000000u,0x3c2a2650u)==0x13000000u&&MakeMap(0xffffffffu,0x3c2a2650u)==0xffffffffu,"make_map_overlay_takes_field_tile");
 {const auto saved=coop::net.aiOff;const U32 next=coop::net.aiOffNext;coop::net.aiOff={};coop::net.aiOffNext=0;
  bool ok=coop::OffRemake(7)&&coop::OffRemake(7)&&!coop::OffRemake(7)&&coop::OffRemake(8)&&OffRemakeCap==2;
  for(U32 i=0;i<coop::net.aiOff.size();++i)ok&=coop::OffRemake(100+i);ok&=coop::OffRemake(8);   // the ring forgot 8
  coop::net.aiOff=saved;coop::net.aiOffNext=next;require(ok,"coop_off_remake_cap");}
 require(MayRoll(0,1)&&!MayRoll(1,1)&&!MayRoll(2,1)&&MayRoll(0,2)&&!MayRoll(1,2)&&MayRoll(0,3)&&MayRoll(5,3)&&!MayRoll(6,3)&&MayRoll(5,6)&&!MayRoll(6,6)&&MaxInvaders<=coop::MaxEntries&&BaseChance==5&&ChanceStep==5,"stage_cap_by_team_size");
 require(PickCount()==74&&Lookup(13).script==ScriptJiahao&&Lookup(13).think+ChaseThinkOffset==600031014u&&Lookup(14).profile==30000u&&Lookup(73).profile==30905u,"pool_designs_then_vanilla");
 {bool ok=Lookup(0).npc==600031710u&&Lookup(13).npc==600031014u&&Lookup(14).npc==600031010u&&Lookup(73).npc==600031970u&&DropNpc(600031014u)==600031014u;
  for(U32 i=0;i<PickCount();++i){const U32 n=Lookup(i).npc;ok&=n>=600031000u&&n<600032000u&&(i==13||n%10==0);}
  require(ok,"pool_drop_npc_copies");}
 {State h{};bool ok=Hold(h,0,1000)==0&&Hold(h,0x103u,1000)==0x103u;
  ok&=Hold(h,0,5000)==0x103u&&Hold(h,0,1000+CurseHoldMs-1)==0x103u&&h.blips==1;
  ok&=Hold(h,0x103u,20000)==0x103u&&h.blipFrom==0&&h.heldAt==20000;
  ok&=Hold(h,0,20001)==0x103u&&Hold(h,0,20000+CurseHoldMs)==0&&h.held==0&&Hold(h,0,40000)==0&&h.blips==2;
  require(ok,"curse_short_zero_held");}
 {const auto saved=state;state={};state.seed=12345u;std::array<U32,PickCount()> seen{};
  for(U32 i=0;i<PickCount();++i)++seen[Deal()];bool once=true;for(const U32 n:seen)once&=n==1;require(once&&state.deckLeft==0,"deck_deals_each_once");state=saved;}
 // FB-bc4f4a60: a daytime placement can still be waiting for its 30 s retry when the ring closes.
 {const auto saved=state;const bool savedNight=nightNoFollow;
  for(const U32 mode:{0x101u,0x102u,0x201u,0x202u})for(const bool night:{false,true})for(const U32 count:{1u,2u}){
   state={};state.pending=count;state.retryAt=1000+RetryMs;state.next=1000+CooldownMs;
   state.slots[0].actor=1;state.popupAt=6000;
   nightNoFollow=night&&Feud(mode,true)<FeudAllDay;
   // One tick before the retry. Even the old code must not touch native position or creation functions here.
   Place(0,0,0x3c2c2800u,o,1000+RetryMs-1);
   const bool cancel=night&&(mode&3u)==1u;
   require(state.pending==(cancel?0u:count)&&state.next==1000+CooldownMs&&state.slots[0].actor==1&&state.popupAt==6000,
           "day_only_pending_does_not_enter_night");
  }
  nightNoFollow=savedNight;state=saved;}
 // Repeated failed spawns must not end the shared sinners of the world.
 {using namespace sinner_share;const auto saved=rt;rt={};rt.host=true;View v{};v.valid=true;v.freeLow=~U64{0}&~U64{3};v.freeHigh=(U64{1}<<(Slots-64))-1;
  bool ok=true;for(U32 i=Slots;i-->2;){ok&=PickSlot(v)==i;sinner_share::Mark(i);SetBlank(i,true);}
  ok&=PickSlot(v)==Slots-1;sinner_share::Mark(Slots-1);ok&=!Blank(Slots-1)&&PickSlot(v)==Slots-2;   // oldest first; one that held a character is spent
  sinner_share::Mark(Slots-2);SetBlank(Slots-2,true);ok&=PickSlot(v)==Slots-3;                       // tried again: back of the queue
  for(U32 i=2;i<Slots;++i)SetBlank(i,false);ok&=PickSlot(v)==NoSlot;rt=saved;require(ok,"share_blank_slots_come_back");}
 {const auto saved=state;state={};Invader a{};a.pick=7;a.ults=2;a.aiUlts=1;a.respawns=3;N::Reading r{};r.hp=1234;
  bool ok=Requeue(a,r)&&state.pending==1&&state.pendingPicks[0]==7&&state.pendingCarry[0].hp==1234&&state.pendingCarry[0].ults==2&&state.pendingCarry[0].respawns==4&&!state.pendingEarly;
  a.early=true;ok&=!Requeue(a,r)&&state.pending==1;a.early=false;a.pick=9;ok&=Requeue(a,r)&&state.pending==2&&state.pendingPicks[1]==9&&!Requeue(a,r)&&state.pending==2;
  state={};a.early=true;ok&=Requeue(a,r)&&state.pendingEarly;state=saved;require(ok,"requeue_keeps_hp_and_order");}
 require(DayCap==3&&FirstRollMs==120000&&CooldownMs==180000,"day_cap_cooldown_11_27");
 require(ThrownAnim(70630)&&ThrownAnim(70010)&&ThrownAnim(71090)&&ThrownAnim(1070630)&&!ThrownAnim(72000)&&!ThrownAnim(69999)&&!ThrownAnim(18000)
  &&!ThrownAnim(400000)&&!ThrownAnim(-1)&&ZeroConfirmMs<BannerDelayMs+CorpseMs&&ThrownHoldMaxMs>CorpseMs,"thrown_corpse_kept");
 // 轻 by day in the field only; 重 also in the night-boss fight and the nightlords' arenas (not m12 on the way)
 require(LordArea(0x13000000u)&&LordArea(0x10000000u)&&LordArea(0x120a0000u)&&!LordArea(0x0c000000u)&&!LordArea(0x0a000000u)&&!LordArea(0xffffffffu)&&
  !FieldArea(0x13000000u)&&StageArea(0x13000000u)&&StageArea(0x3c2c2800u)&&!StageArea(0x0c000000u),"lord_area");
 require(RollWindow(1,false,0x3c2c2800u)&&!RollWindow(1,true,0x3c2c2800u)&&!RollWindow(1,true,0x13000000u)&&!RollWindow(1,false,0x13000000u)&&
  RollWindow(2,true,0x3c2c2800u)&&RollWindow(2,true,0x13000000u)&&RollWindow(3,true,0x10000000u)&&!RollWindow(2,true,0x0c000000u)&&!RollWindow(2,false,0x0a000000u),"roll_window_by_tier");
 {abyss_flag_abi::Snapshot f{};auto set=[&](int flag){const unsigned n=unsigned(flag-7000);f.bytes[n/8]|=U8(0x80u>>(n%8));};
  bool ok=PhaseOf(f).day==0&&!PhaseOf(f).night;
  set(7592);ok&=PhaseOf(f).day==1&&!PhaseOf(f).night;set(7501);ok&=PhaseOf(f).day==1&&PhaseOf(f).night;
  set(7593);ok&=PhaseOf(f).day==2&&!PhaseOf(f).night;set(7506);ok&=PhaseOf(f).day==2&&PhaseOf(f).night;
  set(7594);ok&=PhaseOf(f).day==3&&PhaseOf(f).night;
  require(ok,"phase_night_per_day");}
 require(InvaderCorrectionLast-InvaderCorrectionRow==4u,"invader_correction_rows_7780_depth_1_5");
 require(VaccineRow+1==1261210u&&VaccineRow+3==1261212u&&(0xC000u>>14&3u)==3u&&(0x3FFFu>>14&3u)==0u,"vaccine_rows_and_bits_11_22");
 require(NewRun(0,1)&&NewRun(3,1)&&NewRun(2,1)&&!NewRun(1,1)&&!NewRun(1,2)&&!NewRun(0,2),"new_run_on_day_one");
 {const Code c=UltRelay(0x1122334455667788ull,0x140000000ull,0x140000010ull);require(c.b.size()<=UltRelayLimit&&c.b[0]==0x51,"ult_relay_fits");}
 {Trail t{};const auto saved=trail;trail=t;const Position h{5,0,5,1};Position p{0,0,0,1};for(U32 i=0;i<12;++i){p.z=static_cast<float>(i)*2.0F;Remember(p,h,1000+i*300ull);}
  require(trail.count>=8&&trail.level,"trail_keeps_level_steps");Position q{};require(FromTrail(Position{0,0,22,1},q)&&Flat(q,Position{0,0,22,1})>=TrailNear,"trail_spot_not_on_player");
  // standing still while the frame moves 16 m: the kept ground moves with it, still a spot 3..20 m off
  const U32 kept=trail.count;Remember(Position{-16,0,22,1},Position{-11,0,5,1},1000+12*300ull);
  require(trail.shifts==1&&trail.count>=kept&&std::fabs(trail.p[TrailAt(2)].x+16.0F)<1e-3F&&std::fabs(trail.p[TrailAt(2)].z-20.0F)<1e-3F,"trail_follows_recentre");
  require(FromTrail(Position{-16,0,22,1},q)&&std::fabs(q.x+16.0F)<1e-3F,"trail_spot_after_recentre");
  // the placement point moved but the player did not move with it: nothing kept can be trusted
  Remember(Position{-16,0,22,1},Position{-40,0,5,1},1000+13*300ull);require(trail.count==0,"trail_resets_on_placement");
  for(U32 i=0;i<6;++i){p={-16,0,22+static_cast<float>(i)*2.0F,1};Remember(p,Position{-40,0,5,1},1000+(14+i)*300ull);}
  require(trail.count>0,"trail_keeps_after_placement_reset");
  Remember(Position{100,0,0,1},Position{-40,0,5,1},1000+30*300ull);require(trail.count==0,"trail_resets_on_jump");trail=saved;}
 require(sizeof N::BlockGetter==5&&N::BlockGetter[3]==0x78&&N::BlockIdGetter[2]==0x80&&N::BlockFrameUse[0]==0xe8&&N::BlockMatchUse[0]==0xe8&&N::BlockPacketUse[0]==0xe8,"block_guards_shape");
 //  solo slots: never used (highest first), then the oldest; Answer: solo falls back to the native pick, shared refuses.
 {sinner_share::View v{};v.valid=true;v.freeLow=~0ull;v.freeHigh=(1ull<<(sinner_share::Slots-64))-1;U32 last[sinner_share::Slots]{};
  bool ok=sinner_share::OldestFree(v,last)==75;last[75]=1;ok&=sinner_share::OldestFree(v,last)==74;
  for(U32 i=0;i<sinner_share::Slots;++i)last[i]=100+i;last[3]=7;ok&=sinner_share::OldestFree(v,last)==3;
  v.freeLow&=~(1ull<<3);ok&=sinner_share::OldestFree(v,last)==0;
  v.freeLow=0;v.freeHigh=0;ok&=sinner_share::OldestFree(v,last)==sinner_share::NoSlot;
  require(ok,"solo_slot_never_used_then_oldest");}
 // this PC's own characters stay in the low slots, spend no sinner slot, and don't count as sinners of the group.
 {using namespace sinner_share;const Runtime saved=rt;rt={};View v{};v.valid=true;v.freeLow=~0ull;v.freeHigh=(1ull<<(Slots-64))-1;
  bool ok=true;for(U32 i=0;i<200;++i){const U32 s=OldestFree(v,rt.lastUse,LocalSlots);ok&=s<LocalSlots&&(i||s==LocalSlots-1);sinner_share::Touch(s);ok&=!Used(s);}
  require(ok&&!rt.usedLow&&!rt.usedHigh,"local_slots_low_and_unspent");
  require(OldestFree(v,rt.lastUse)==Slots-1,"sinner_slot_high");sinner_share::Mark(75);require(Used(75)&&!Used(74),"sinner_slot_spent");rt=saved;
  static U8 chars[3][0x80]{};static UP table[Slots*2]{};const U32 own=0xffffffffu,ours=0x7e000001u;
  auto put=[&](U32 slot,U32 n,U32 low){memcpy(chars[n]+0x78,&low,sizeof low);table[slot*2]=reinterpret_cast<UP>(chars[n]);};
  put(0,0,own);put(1,1,own);View g{};g.valid=true;g.table=reinterpret_cast<UP>(table);
  require(Shared(g)==0,"own_characters_are_no_sinners");put(75,2,ours);require(Shared(g)==1,"shared_sinner_counted");
  require(BindChange(ours,true,ours,false,0)==Bind::Rebind,"new_owner_takes_over_beside_own_characters");
  printf("SINNER_LOCAL_SLOTS_PASS|local=%u|shared=%u\n",LocalSlots,Slots-LocalSlots);}
 {sinner_share::View v{};v.valid=true;v.table=0x1000;v.group=7;v.freeLow=1ull<<40;
  sinner_share::Construction c{};c.table=0x1000;c.group=7;c.slot=40;c.solo=true;
  bool ok=sinner_share::Answer(c,v)==41;c.slot=41;ok&=sinner_share::Answer(c,v)==0;
  c.solo=false;ok&=sinner_share::Answer(c,v)==0xffffffffu;c.slot=40;ok&=sinner_share::Answer(c,v)==0xffffffffu;
  c.alias=0x7e000001u;ok&=sinner_share::Answer(c,v)==41;v.group=8;ok&=sinner_share::Answer(c,v)==0xffffffffu;
  require(ok,"select_answer_solo_native_shared_refuse");}
 {PauseClock t{};t.Sample(0,1000,false);
  require(t.Sample(1,1100,false)==0&&t.paused,"shrink_hold");
  require(t.Sample(1200001,601100,true)==600000&&t.paused,"world_and_shrink_counted_once");
  require(t.Sample(1210000,606100,false)==5000&&!t.paused,"world_resume_without_callbacks");
  coop::ResetDeaths(1,1);require(coop::Credit(7)&&!coop::Credit(7)&&coop::Credit(8),"paired_deaths_credit_once");
  coop::ResetDeaths(1,2);require(coop::Credit(7)&&coop::Credit(8),"host_restart_number_reuse");
  coop::ResetDeaths(0,0);}
 if(!failures)printf("SINNER_INVASION_SELFTEST_PASS|checks=%d\n",checks);
 return failures;
}
#endif
}
void TickSinnerInvasion() noexcept {
 if(!installed.load(std::memory_order_acquire))return;
 const UP data=LocalData(),player=LocalPlayer();
 const bool available=!faulted.load(std::memory_order_acquire)&&ready.load(std::memory_order_acquire)&&readyData.load()==data&&player&&data&&LocalSlot(data);
 sinner_invasion::Tick(player,data,available);
 sinner_blight::Tick(player&&data,!sinner_invasion::coop::Client());   // field sinners too: not tied to the invasion's reward readiness
}

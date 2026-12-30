// 射手大师 (quest system): extra arrows per bow shot, shotgun style. The tier marker comes from
// Core's quest module (射手大师 stage N applies marker N and keeps it on); the highest active tier wins.
// The shot itself is created untouched; right after it, the same request is created once more with the bullet id
// swapped for a pellet row (numShoot = tier, random spread, quarter-strength AtkParam, no hit/interval children), then
// the id is restored. Safe to repeat: create copies the request into the bullet (0x14033E770 operator=) and every
// source has createLimitGroupId 0, so the second create never replaces the first (0x14033AA80 lookup is skipped).
// Params alone can't do it: SpEffect.arrowBehaviorOffset is a fixed switch in the exe (0x140925EBB: only 10..31,
// the element arrows), so no new arrow variation can be selected from data.
// Sources include greatarrows / bolts / greatbolts (kRows maps a sorted source to its pellet
// index), and pellets follow any player carrying a tier marker. The markers are net-synced, and create itself sends
// nothing (0x14035DA70: request copy, create-limit group, local-owner bookkeeping only), so every game adds the
// pellets to the shots it creates: the owner's real ones, teammates' replicas of them (which deal damage the way the
// game's own replicated arrows do). Should a pellet row ever arrive through create for a remote player (someone's
// game sending pellets after all), remote pellets stop for the session so nothing doubles.
// A second family, projectile weapon skills (SkillShotTable.h: the first
// projectile of each skill chain; createLimitGroupId 0 on all of them too). Their pellets keep reduced copies of
// what the projectile spawns; those copies are plain bullets to this hook (neither sources nor pellet roots).
// Each family has its own tier markers and pellet range; a source belongs to one family only.
// skill copies
// are a fixed fan instead of a random spread. Each copy is its own create with an offset row (same pattern as the
// original, shootAngle + offset): slots 0 +a, 1 -a, 2 +b, 3 -b. Tier 1 = one side (alternating every cast),
// tier 2 = both sides, tier 3 = both sides + one far side (alternating). Arrows keep one numShoot = tier row.
// held skills. Create returns an emitter
// (0x5A0 object, id at +0); a request whose byte +0x164 is 0 makes it fire every shootInterval until its creator
// stops it (emitter update 0x140343280: +0x329 = firing; the request copy's +0x494 = request+0x164 clears it after the
// next shot). The skill event stops its own emitter by id when it ends; nobody stops ours. So copies of a held
// request are paired with the original emitter, and the emitter update hook stops a copy (sets its +0x494, the
// game's own one-shot path) once the original no longer fires: deinit 0x140342590 clears +0x328/+0x329 and bumps the
// id's upper half, so a gone or reused original never matches. Shots already flying finish normally. Without the
// update hook, held requests get no copies at all.

// each skill source has a kind (SkillShotTable kKinds). Home: the offset rows home in (params), and a
// shot without a target (no lock-on) gets the nearest enemy candidate for its copies, the lion volley's pick. Plain:
// copies as before (big effects: wider offsets or farther rows, all in params). Enlarge: no copies; the shot itself is
// created from its enlarged row (bigger hits, waves travel farther), falling back to the plain shot if that fails.

// enlarge is gone; waves, ground eruptions and rings aren't in the table at all. Parallel kind (slashes, sword
// qi): the copy rows fly the shot's own direction, and the per-bullet spawn 0x140343cb0 moves each copy's bullets
// sideways by kGapDm[index] decimetres (x2 for far slots; odd slots to the other side). Without that hook parallel
// sources get no copies (they would sit inside the original).
// a third family, spells
// (SpellShotTable.h: the first projectile of each spell's chain, Magic refId bullets), same kinds and fan as skills,
// its own tier markers and copy range. 彗星亚兹勒 and the breaths are plain fan rows.
// Emitter lifetime and copy costs:

//  - On a teammate's game a held copy never stopped. Its replica emitter carries the owner's emitter id at +0x500
//    (request +0x1D0, from the create packet: 0x14033D290 MOV [RDI+0x1D0],EAX) and the copies made from that request
//    inherited it. The owner's stop is packet 0x3B (0x140361C70), which deletes the FIRST live emitter with that +0x500
//    (CMP [R14+0x500],EAX at 0x140361EA5). The active list is newest first, so it deleted our last copy; the replica
//    kept firing from where it was cast, with the remaining copies paired to it, every cast adding more (beams standing
//    in the map, the 64+192 emitter pool filling up). Copies of a replica now get kCopyNetId: never a real id (low byte
//    0x7F, neither a slot < 0x40 nor 0xFE) and still != -1, so 0x14035B810 (owner left: delete his replicas) and
//    0x140345ED0 (replica launch matrix) treat them as before. Without the guard, held requests of remote owners get
//    no copies.
//  - FP: a held emitter charges its owner on every volley after the first (0x140347700: [+0x32A] fired before, cost
//    row [+0x34C] >= 0, owner not remote, cost > FP means no volley, else AddFP(-cost) 0x1404261C0, a clamped store at
//    [[chr+0x1B8]]+0x150). Copies carry the same request, so each copy charged again. A tracked copy still fires only
//    when the owner could pay (the game's own check), and what its update took is put back right after it.
//  - Held copies stop after kHeldMaxMs whatever their original does (safety net for a stop that never reaches them).
//  - Home kind: the target picked for the copies is taken off the request again after them (the original's create
//    packet is built from the request's targets after create returns, 0x14035A2F0).
//  - 星陨: no copies for its five stars (each ends in a 6 m blast and a field of up to 7.9 s; copies multiplied all of
//    it). Their param rows stay (IDs keep their meaning).

// by visible bullets (head regulation): casts that fill the area
// with them -> no copies (kNoCopy, with 星陨); skills firing 7+ at once -> half the copied bullets: their one-bullet shots
// (kHalfCopy) get copies on every other shot of the shooter (halfTurns, alternated like the fan side, so a teammate's game
// picks the same shots); their many-bullet shots keep every copy and the copy rows fire half the bullets over the same
// spread (params).
// Grease aliases: a greased bow
//  shoots the ERR b3 grease arrow (a copy of the native arrow with the grease look, own bullet id; in an arrow-rain chain a
//  grease falling arrow) instead of the native arrow, so no source matched and no pellets came. GreaseArrowAlias.h maps
//  each of those to the native source it copies; the arrows family looks the alias up when the id itself isn't a source
//  and adds that source's pellets (plain-arrow pellets).
//  no quests and no tier markers any more. 弹幕大师 (kMaster, Core's quest_master::Tiers; net-synced like the markers were) says how many
//  copies every family adds, 1..4, the highest one on the player. An old card on a 自制 relic line is one more for its own family, 4 at
//  most. +4 of a fan is all four offsets; +4 of a bow shot is the three-pellet row and the one-pellet row, so no new param rows. Copies
//  always deal 25 % (Core).
//  残影释放's afterimage fires (EchoShotTable.h: Core's own rows, sent as the player's). Same steps, kinds and limits as the skill they stand for,
//  own copy rows (no status; Core settles them at 25 % of the afterimage's shot). It takes its own turns: sharing the player's would give every
//  other shot of a kHalfCopy skill, and one side of the fan, always to the same one of the two.
//  then stronger: 25 / 2 x 25 / 2 x 37.5 / 2 x 50 % (Core settles by the step, quest_boost::Share). What Core cannot scale sits in the rows: fan
//  slots 2 / 3 fly like 0 / 1 but carry 50 % of the source's status buildup, so +3 is a normal and a strong one and +4 two strong ones. Arrow
//  block 2 is one strong arrow. The afterimage's extras carry no status: its two slots do for every step.
//  eruptions and rings get nothing is gone; both tables list them now (scripts/pick.py): waves as plain copies turned aside, what goes off on the spot as the
//  parallel kind, copies to its left and right. What blankets the ground anyway (rains, star fields, circles of 8 m and more) stays out.
//  (花之龙雷, 天界穿刺, 龙形火焰, 怨魂斩, 角降临之风暴 ...); the survey behind v17 had not seen those skills. Afterimage rows are no longer in the order of their sources: kRows.
// Included by LionVolley.cpp inside its anonymous namespace (uses gameBase, resolve, Read, Usable, ModuleLog, originalCreate).
#include "MultiShotTable.h"
#include "GreaseArrowAlias.h"
#include "SomberSkillAlias.h"
#include "SkillShotTable.h"
#include "SpellShotTable.h"
#include "EchoShotTable.h"
namespace multishot {
// line: the old card of the family. rowSlots: pellet row blocks (arrows: kArrowPlan; fans: two sides, normal and strong; the afterimage just the two sides). fan: one create per copy.
// kinds: per sorted source (nullptr = all plain); gaps: side step per copy index in decimetres (nullptr = none).
constexpr int kTiers=4;
constexpr int kMaster[]={8972454,9402631,9402632,9402633};   // 弹幕大师 +1..+4
struct Family {const int* sources;const short* rows;int count,line,cloneBase,slotStride,rowSlots;bool fan;const char* name;
               const unsigned char* kinds;const unsigned char* gaps;int gapCount;};
#define MULTISHOT_FAMILY(t,fan,label,kinds,gaps,gapCount) {t::kSources,t::kRows,static_cast<int>(sizeof t::kSources/sizeof t::kSources[0]),\
    t::kLine,t::kCloneBase,t::kSlotStride,t::kRowSlots,fan,label,kinds,gaps,gapCount}
constexpr Family kFamilies[]={MULTISHOT_FAMILY(multishot_table,false,"arrows",nullptr,nullptr,0),
                              MULTISHOT_FAMILY(skillshot_table,true,"skills",skillshot_table::kKinds,
                                               skillshot_table::kGapDm,static_cast<int>(sizeof skillshot_table::kGapDm)),
                              MULTISHOT_FAMILY(spellshot_table,true,"spells",spellshot_table::kKinds,
                                               spellshot_table::kGapDm,static_cast<int>(sizeof spellshot_table::kGapDm)),
                              MULTISHOT_FAMILY(echoshot_table,true,"afterimage",echoshot_table::kKinds,
                                               echoshot_table::kGapDm,static_cast<int>(sizeof echoshot_table::kGapDm))};
constexpr bool IsEcho(const Family& f) noexcept {return f.sources==echoshot_table::kSources;}
#undef MULTISHOT_FAMILY
constexpr unsigned char kKindPlain=0,kKindHome=1,kKindParallel=2;
static_assert(sizeof skillshot_table::kKinds==sizeof skillshot_table::kSources/sizeof skillshot_table::kSources[0],"one kind per source");
static_assert(sizeof spellshot_table::kKinds==sizeof spellshot_table::kSources/sizeof spellshot_table::kSources[0],"one kind per source");
// Fan slots per tier (-1 = none): 0 / 1 the two sides, 2 / 3 the same two with strong rows. kFanSide = 0 or 1, the other one next cast; kFanStrongOther = the strong one opposite it.
constexpr int kMaxCopies=2;   // v16
constexpr int kFanSide=-2,kFanStrongOther=-3;
constexpr int kFanPlan[kTiers][kMaxCopies]={{kFanSide,-1},{0,1},{kFanSide,kFanStrongOther},{2,3}};
// Pellet row blocks of a bow shot per tier (block 0 one arrow, 1 two arrows, 2 one strong arrow).
constexpr int kArrowPlan[kTiers][kMaxCopies]={{0,-1},{1,-1},{0,2},{2,2}};
constexpr int kFamilyCount=static_cast<int>(sizeof kFamilies/sizeof kFamilies[0]);
static_assert(sizeof kMaster/sizeof(int)==kTiers,"four steps");
static_assert(sizeof multishot_table::kRows/sizeof multishot_table::kRows[0]==sizeof multishot_table::kSources/sizeof multishot_table::kSources[0],"one pellet index per source");
static_assert(sizeof skillshot_table::kRows/sizeof skillshot_table::kRows[0]==sizeof skillshot_table::kSources/sizeof skillshot_table::kSources[0],"one pellet index per source");
static_assert(sizeof spellshot_table::kRows/sizeof spellshot_table::kRows[0]==sizeof spellshot_table::kSources/sizeof spellshot_table::kSources[0],"one pellet index per source");
static_assert(sizeof echoshot_table::kRows/sizeof echoshot_table::kRows[0]==sizeof echoshot_table::kSources/sizeof echoshot_table::kSources[0]&&
              sizeof echoshot_table::kNative==sizeof echoshot_table::kSources&&sizeof echoshot_table::kKinds==sizeof echoshot_table::kSources/sizeof echoshot_table::kSources[0],"one of each per afterimage shot");
constexpr bool FamiliesFit() noexcept {
    for(int f=0;f<kFamilyCount;++f){
        const Family& a=kFamilies[f];
        if(a.count>=a.slotStride)return false;   // pellet rows would overlap the next slot
        if(a.rowSlots!=(IsEcho(a)?kMaxCopies:a.fan?2*kMaxCopies:3))return false;
        for(int i=0;i<kTiers;++i)if(a.line==kMaster[i])return false;
        if(a.gaps&&a.gapCount>a.slotStride)return false;
        for(int i=0;a.kinds&&i<a.count;++i){   // a parallel source needs its gap
            if(a.kinds[i]>kKindParallel)return false;
            if(a.kinds[i]==kKindParallel&&(!a.gaps||a.rows[i]>=a.gapCount||!a.gaps[a.rows[i]]))return false;
        }
        for(int g=f+1;g<kFamilyCount;++g){
            const Family& b=kFamilies[g];
            if(a.line==b.line&&!IsEcho(b))return false;   // the skill card counts for the afterimage of a skill too
            if(a.cloneBase<b.cloneBase+b.rowSlots*b.slotStride&&b.cloneBase<a.cloneBase+a.rowSlots*a.slotStride)return false;
        }
    }
    return true;
}
static_assert(FamiliesFit(),"families need their own line and pellet ranges");
// World global / local player (same proof as the effects module: 0x3D4180 reads both).
constexpr uintptr_t kLocalOwnerRva=0x3d4180;
constexpr uint8_t kLocalOwnerBytes[]={0x48,0x8b,0x05,0x21,0xaf,0x83,0x03,0x48,0x85,0xc0,0x74,0x0c,0x48,0x39,0x88,0xe8,0x74,0x01,0x00,0x75,0x03,0xb0,0x01,0xc3,0x32,0xc0,0xc3};
constexpr uintptr_t kWorldGlobalRva=0x3c0f0a8,kWorldLocalPlayer=0x174e8;
// ChrIns+0x190 SpEffect controller (+0x10 owner, +0x08 first node); node +0x08 id, +0x38 next, +0x68 flags.
// Proof: the arrow-offset resolver walks the same list (0x1404C4D51 MOV RCX,[R8+0x190]; 0x14050600F head;
// 0x140506020 TEST [RBX+0x68],0x800C0003; 0x14050608B next; 0x1405060D9 id). Core's ActiveEffect reads it the same way.
constexpr uintptr_t kChrListRva=0x4c4d51;constexpr uint8_t kChrListBytes[]={0x49,0x8b,0x88,0x90,0x01,0x00,0x00};
constexpr uintptr_t kHeadRva=0x50600f;constexpr uint8_t kHeadBytes[]={0x48,0x8b,0x5b,0x08};
constexpr uintptr_t kFlagsRva=0x506020;constexpr uint8_t kFlagsBytes[]={0xf7,0x43,0x68,0x03,0x00,0x0c,0x80};
constexpr uintptr_t kNextRva=0x50608b;constexpr uint8_t kNextBytes[]={0x48,0x8b,0x5b,0x38};
constexpr uintptr_t kIdRva=0x5060d9;constexpr uint8_t kIdBytes[]={0x8b,0x48,0x08};
// Request copy (create -> 0x140343080 -> 0x14033E770, rcx = bullet+0x330, rdx = request, reads only) and the
// create-limit lookup key byte (0x14033F3E0 -> 0x140E876E0 MOVZX EAX,[RAX+0xC1]).
constexpr uintptr_t kCopyRva=0x33e770;constexpr uint8_t kCopyBytes[]={0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x48,0x3b,0xca};
constexpr uintptr_t kLimitKeyRva=0xe876e8;constexpr uint8_t kLimitKeyBytes[]={0x0f,0xb6,0x80,0xc1,0x00,0x00,0x00};
constexpr uintptr_t kChrEffects=0x190,kListOwner=0x10,kListHead=0x08,kNodeId=0x08,kNodeNext=0x38,kNodeFlags=0x68;
constexpr uint32_t kNodeInactive=0x800C0003u;
// Emitter update (called per live emitter from the manager loop 0x14035CDA0 -> CALL at 0x14035CE43), prologue
// PUSH RDI; SUB RSP,0x60; CMP byte [RCX+0x329],0 (no RIP-relative bytes). Emitter fields: +0 id, +0x328 valid,
// +0x329 firing, +0x334 bullet id (request copy at +0x330), +0x494 one-shot (request +0x164).
constexpr uintptr_t kUpdateRva=0x343280;constexpr uint8_t kUpdateBytes[]={0x40,0x57,0x48,0x83,0xec,0x60,0x80,0xb9,0x29,0x03,0x00,0x00,0x00};
constexpr uintptr_t kReqOneShot=0x164,kEmitterId=0x0,kEmitterValid=0x328,kEmitterFiring=0x329,kEmitterBullet=0x334,kEmitterOneShot=0x494;
using UpdateFn=uint64_t(__fastcall*)(uint8_t* emitter,float dt);
UpdateFn originalUpdate=nullptr;
bool heldReady=false;            // update hook installed: held requests get copies, stopped with their original
struct Held {volatile LONG state;uint8_t* copy;uint32_t copyId;uint8_t* original;uint32_t originalId;ULONGLONG quietSince;ULONGLONG since;};   // state 0 free, 1 filling, 2 live
Held held[32]{};
volatile LONG heldLive=0,heldTracked=0,heldStopped=0,heldReclaimed=0,heldSkipped=0,heldLost=0,heldLogs=0;
constexpr ULONGLONG kHeldMaxMs=30000;   // a held copy stops after this long even if its original still fires
volatile LONG heldCapped=0;
// network id (see the header): net delete 0x140361C70 compares +0x500 / +0x495; owner-left 0x14035B810 skips -1;
// the replica request gets the packet's emitter id at +0x1D0 (emitter +0x330 + 0x1D0 = +0x500).
constexpr uintptr_t kNetDeleteRva=0x361ea5;constexpr uint8_t kNetDeleteBytes[]={0x41,0x39,0x86,0x00,0x05,0x00,0x00,0x75,0x0a,0x41,0x80,0xbe,0x95,0x04,0x00,0x00};
constexpr uintptr_t kOwnerLeftRva=0x35b8ad;constexpr uint8_t kOwnerLeftBytes[]={0x44,0x39,0xbe,0x00,0x05,0x00,0x00,0x74,0x3e};
constexpr uintptr_t kNetCreateRva=0x33d5ff;constexpr uint8_t kNetCreateBytes[]={0x89,0x87,0xd0,0x01,0x00,0x00};
constexpr uintptr_t kEmitterNetId=0x500;
constexpr int32_t kCopyNetId=0x7f7f7f7f;
bool netReady=false;                    // guard passed: copies of a replica get kCopyNetId
volatile LONG netDetached=0,netLogs=0;
// FP refund: volley 0x140347700 cost row read, FP compare, AddFP.
constexpr uintptr_t kVolleyCostRva=0x347724;constexpr uint8_t kVolleyCostBytes[]={0x8b,0xa9,0x4c,0x03,0x00,0x00};
constexpr uintptr_t kVolleyFpRva=0x3477a7;constexpr uint8_t kVolleyFpBytes[]={0x48,0x8b,0x86,0xb8,0x01,0x00,0x00,0x48,0x8b,0x08,0x3b,0x91,0x50,0x01,0x00,0x00};
constexpr uintptr_t kAddFpRva=0x4261c0;constexpr uint8_t kAddFpBytes[]={0x03,0x91,0x50,0x01,0x00,0x00,0xe9};
constexpr uintptr_t kEmitterOwner=0x340,kChrDataModules=0x1b8,kDataFp=0x150;
bool fpReady=false;                     // guard passed: a tracked copy's FP charge is put back
volatile LONG fpRefunds=0,fpRefunded=0;
// 星陨 (Magic sources of 星陨 in SpellShotTable): no copies. + 虚假星域 / 魔像激流.
constexpr int kNoCopy[]={12030012,12030022,12030032,12030042,12030051,9774007,99730041,16800086,16800087};   // v17: + 鸦羽·掷羽
volatile LONG noCopy=0;
// the one-bullet sources of 多重投掷 / 艾珀莉亚漩涡 / 夜与火的架式 / 家族怨魂 / 碎星.
constexpr int kHalfCopy[]={2020,2022,2024,2216,2217,2218,10472101,10472151,87750005,200002341,200002342,200002343,200002351,200002352,200002353};
volatile LONG halfSkipped=0;

bool ready=false;
volatile LONG pellets[kFamilyCount][kTiers]{};   // creates (pellet rows) per family and tier
// The one-sided fan slot alternates per shooter: the shooter's game and a teammate's see that shooter's shots in the
// same order, so both put the copy on the same side (one process-wide counter mixed every player's shots differently
// on each game). Direct-mapped by the shooter's handle; a new handle in a bucket restarts its alternation.
struct FanTurn {volatile LONG64 owner;volatile LONG count;volatile LONG paired;};
FanTurn echoFanTurns[16]{},echoHalfTurns[16]{};   // v15: the afterimage's own
FanTurn fanTurns[16]{},halfTurns[16]{};   // halfTurns: kHalfCopy shots, every other one copied
int Alternate(FanTurn (&turns)[16],uint64_t owner,int source=0,int paired=0) noexcept {
    FanTurn& t=turns[(owner^(owner>>17)^(owner>>32))&15];
    const LONG64 key=static_cast<LONG64>(owner);
    if(InterlockedExchange64(&t.owner,key)!=key){
        InterlockedExchange(&t.count,0);
        InterlockedExchange(&t.paired,0);
    }
    // A paired cast consumes just one turn, in either ref order. Any intervening cast clears the pending ref.
    if(source && InterlockedExchange(&t.paired,paired)==source){
        InterlockedExchange(&t.paired,0);
        return static_cast<int>(InterlockedCompareExchange(&t.count,0,0)&1);
    }
    return static_cast<int>(InterlockedIncrement(&t.count)&1);
}
int FanFlip(uint64_t owner,int source) noexcept {
    // Same-frame Magic refs: keep Wraith Flame's contact detector on the flame and the breath heal on its spray.
    int paired=0;
    switch(source){
    case 10801000: paired=10801017; break;
    case 10801017: paired=10801000; break;
    case 10802100: paired=10802101; break;
    case 10802101: paired=10802100; break;
    case 9795117: paired=9795118; break;
    case 9795118: paired=9795117; break;
    }
    return Alternate(fanTurns,owner,source,paired);
}
volatile LONG remotePellets=0;   // of pellets[][], made for another player's shot
volatile LONG remoteEcho=0;
volatile LONG failed=0;
volatile LONG traces[kFamilyCount]{};   // first pellets logged, per family
volatile LONG aimed=0,aimMissed=0;      // home copies given the nearest enemy / no enemy around
// Per-bullet spawn (emitter volley 0x140347700 -> 0x1403473d0 -> CALL at 0x1403476C1, once per bullet of a volley):
// (emitter, out handle, float m[12], index, p5 = [rsp+0x28]). m holds 3 rows (X_r, Y_r, Z_r, P_r) of the 0x140344570
// 4x4 (rows: side, up, forward, position), so column 0 is the bullet's side axis and column 3 its position.
// Prologue PUSH RBX/RBP/RSI/RDI/R14/R15; SUB RSP,0x98 (no RIP-relative bytes).
constexpr uintptr_t kSpawnRva=0x343cb0;
constexpr uint8_t kSpawnBytes[]={0x40,0x53,0x55,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x98,0x00,0x00,0x00};
using SpawnFn=void(__fastcall*)(uint8_t* emitter,uint64_t* out,float* m,int index,int p5);
SpawnFn originalSpawn=nullptr;
bool sideReady=false;                   // spawn hook installed: parallel sources get copies
volatile LONG sideShifted=0,sideSkipped=0,sideLogs=0;   // copy bullets moved sideways / parallel casts left alone

template<size_t N> bool Same(uintptr_t rva,const uint8_t (&bytes)[N]) noexcept {
    return memcmp(reinterpret_cast<const void*>(gameBase+rva),bytes,N)==0;
}
bool Guard() noexcept {
    return Same(kLocalOwnerRva,kLocalOwnerBytes)&&Same(kChrListRva,kChrListBytes)&&Same(kHeadRva,kHeadBytes)&&
           Same(kFlagsRva,kFlagsBytes)&&Same(kNextRva,kNextBytes)&&Same(kIdRva,kIdBytes)&&
           Same(kCopyRva,kCopyBytes)&&Same(kLimitKeyRva,kLimitKeyBytes);
}
// each fix only where its code matches (the copies themselves need Guard).
void GuardFixes() noexcept {
    netReady=Same(kNetDeleteRva,kNetDeleteBytes)&&Same(kOwnerLeftRva,kOwnerLeftBytes)&&Same(kNetCreateRva,kNetCreateBytes);
    fpReady=Same(kVolleyCostRva,kVolleyCostBytes)&&Same(kVolleyFpRva,kVolleyFpBytes)&&Same(kAddFpRva,kAddFpBytes);
}
bool NoCopy(int id) noexcept {for(int s:kNoCopy)if(s==id)return true;return false;}
bool HalfCopy(int id) noexcept {for(int s:kHalfCopy)if(s==id)return true;return false;}
// Sorted position of a source bullet id in one family (rows[] / kinds[] index), -1 when it isn't one.
int SourcePos(const Family& f,int id) noexcept {
    int lo=0,hi=f.count-1;
    if(hi<0||id<f.sources[lo]||id>f.sources[hi])return -1;
    while(lo<=hi){const int mid=(lo+hi)/2;if(f.sources[mid]==id)return mid;if(f.sources[mid]<id)lo=mid+1;else hi=mid-1;}
    return -1;
}
// grease: the native arrow source a b3 grease bullet stands for, 0 for any other id.
static_assert(sizeof grease_alias::kFrom==sizeof grease_alias::kTo,"one native source per grease bullet");
int GreaseAlias(int id) noexcept {
    constexpr int n=static_cast<int>(sizeof grease_alias::kFrom/sizeof grease_alias::kFrom[0]);
    int lo=0,hi=n-1;
    if(id<grease_alias::kFrom[lo]||id>grease_alias::kFrom[hi])return 0;
    while(lo<=hi){const int mid=(lo+hi)/2;if(grease_alias::kFrom[mid]==id)return grease_alias::kTo[mid];if(grease_alias::kFrom[mid]<id)lo=mid+1;else hi=mid-1;}
    return 0;
}
// somber: the native skill source a spread bullet 8995xxx stands for, 0 for any other id.
static_assert(sizeof somber_alias::kFrom==sizeof somber_alias::kTo,"one native source per spread bullet");
int SomberAlias(int id) noexcept {
    constexpr int n=static_cast<int>(sizeof somber_alias::kFrom/sizeof somber_alias::kFrom[0]);
    int lo=0,hi=n-1;
    if(id<somber_alias::kFrom[lo]||id>somber_alias::kFrom[hi])return 0;
    while(lo<=hi){const int mid=(lo+hi)/2;if(somber_alias::kFrom[mid]==id)return somber_alias::kTo[mid];if(somber_alias::kFrom[mid]<id)lo=mid+1;else hi=mid-1;}
    return 0;
}
constexpr bool SomberAliasSorted() noexcept {
    for(size_t i=1;i<sizeof somber_alias::kFrom/sizeof somber_alias::kFrom[0];++i)if(somber_alias::kFrom[i-1]>=somber_alias::kFrom[i])return false;
    return true;
}
static_assert(SomberAliasSorted(),"somber alias ids sorted and unique");
constexpr bool GreaseAliasSorted() noexcept {
    for(size_t i=1;i<sizeof grease_alias::kFrom/sizeof grease_alias::kFrom[0];++i)if(grease_alias::kFrom[i-1]>=grease_alias::kFrom[i])return false;
    return true;
}
static_assert(GreaseAliasSorted(),"grease alias ids sorted and unique");
// Family whose pellet root range holds this bullet id, -1 for any other bullet (pellet children included).
int PelletFamily(int id) noexcept {
    for(int f=0;f<kFamilyCount;++f)
        if(id>=kFamilies[f].cloneBase&&id<kFamilies[f].cloneBase+kFamilies[f].rowSlots*kFamilies[f].slotStride)return f;
    return -1;
}
void* LocalPlayer() noexcept {
    const auto* world=*reinterpret_cast<uint8_t* const*>(gameBase+kWorldGlobalRva);
    return world?*reinterpret_cast<void* const*>(world+kWorldLocalPlayer):nullptr;
}
// Copies - 1 this character adds to a shot of the family: the highest 弹幕大师 step (the lower ones stay on beside it) and one for the
// family's old card on a relic line, kTiers at most; -1 = none.
int ActiveSlot(uint8_t* chr,const Family& f) noexcept {
    auto* list=Read<uint8_t*>(chr,kChrEffects);
    if(!list||Read<uint8_t*>(list,kListOwner)!=chr)return -1;
    int best=0,line=0;
    auto* node=Read<uint8_t*>(list,kListHead);
    for(unsigned i=0;node&&i<1024;++i){
        const int id=Read<int>(node,kNodeId);
        if((id==f.line||id==kMaster[0]||(id>=kMaster[1]&&id<=kMaster[kTiers-1]))&&!(Read<uint32_t>(node,kNodeFlags)&kNodeInactive)){
            if(id==f.line)line=1;
            else for(int m=kTiers;m>best;--m)if(id==kMaster[m-1]){best=m;break;}
        }
        auto* next=Read<uint8_t*>(node,kNodeNext);if(next==node)break;node=next;
    }
    return (best+line<kTiers?best+line:kTiers)-1;
}
struct Plan {int family=-1,slot=-1,index=-1,kind=0;bool remote=false;};   // slot = tier - 1; remote = a teammate's replica
// What to add beside this request (family < 0: nothing): any shooter (local or a teammate's replica) carrying a card
// of the source's family.
Plan PlanFor(uint8_t* request,int id) noexcept {
    int family=-1,index=-1,kind=kKindPlain,src=id;   // src: the native source id (an alias's), for the copy limits below
    for(int f=0;f<kFamilyCount&&index<0;++f){
        int pos=SourcePos(kFamilies[f],id);
        if(pos<0&&kFamilies[f].sources==multishot_table::kSources){const int native=GreaseAlias(id);if(native)pos=SourcePos(kFamilies[f],native);}   // grease
        if(pos<0&&kFamilies[f].sources==skillshot_table::kSources){const int native=SomberAlias(id);if(native){pos=SourcePos(kFamilies[f],native);if(pos>=0)src=native;}}   // somber
        if(pos>=0&&IsEcho(kFamilies[f]))src=echoshot_table::kNative[pos];   // v15
        if(pos>=0){family=f;index=kFamilies[f].rows[pos];if(kFamilies[f].kinds)kind=kFamilies[f].kinds[pos];}
    }
    if(index<0&&PelletFamily(id)<0)return {};
    const uint64_t ownerHandle=Read<uint64_t>(request,kReqOwner);if(!Usable(ownerHandle))return {};
    void* local=LocalPlayer();if(!local)return {};
    auto* owner=static_cast<uint8_t*>(resolve(ownerHandle));if(!owner)return {};
    if(index<0){   // a pellet row this hook didn't make (ours go through originalCreate)
        if(owner!=local&&InterlockedExchange(&remoteEcho,1)==0){
            char line[96]{};sprintf_s(line,"MULTISHOT_REMOTE_ECHO|row=%d|remote_pellets_off",id);ModuleLog(line);
        }
        return {};
    }
    if(owner!=local&&remoteEcho)return {};
    const Family& f=kFamilies[family];
    const int slot=ActiveSlot(owner,f);if(slot<0)return {};
    if(NoCopy(src)){InterlockedIncrement(&noCopy);return {};}
    if(HalfCopy(src)&&!Alternate(IsEcho(f)?echoHalfTurns:halfTurns,ownerHandle)){InterlockedIncrement(&halfSkipped);return {};}
    if(owner!=local)InterlockedIncrement(&remotePellets);
    return {family,slot,index,kind,owner!=local};
}
bool OriginalFiring(const Held& h) noexcept {
    __try {
        return Read<uint32_t>(h.original,kEmitterId)==h.originalId&&Read<uint8_t>(h.original,kEmitterValid)&&Read<uint8_t>(h.original,kEmitterFiring);
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// A live entry whose original has not fired for 2 s is stale (its copy went away without an update, e.g. a load):
// a live copy would have been stopped by its own next update long before. Table full = the copy fires once.
void Track(uint8_t* copy,uint8_t* original) noexcept {
    const ULONGLONG now=GetTickCount64();
    Held* slot=nullptr;
    for(Held& h:held){
        if(h.state==2){
            if(OriginalFiring(h))h.quietSince=0;
            else if(!h.quietSince)h.quietSince=now;
            else if(now-h.quietSince>2000&&InterlockedCompareExchange(&h.state,0,2)==2){InterlockedDecrement(&heldLive);InterlockedIncrement(&heldReclaimed);}
        }
        if(!slot&&h.state==0&&InterlockedCompareExchange(&h.state,1,0)==0)slot=&h;
    }
    if(!slot){copy[kEmitterOneShot]=1;InterlockedIncrement(&heldLost);return;}
    slot->copy=copy;slot->copyId=Read<uint32_t>(copy,kEmitterId);slot->original=original;slot->originalId=Read<uint32_t>(original,kEmitterId);
    slot->quietSince=0;slot->since=now;
    InterlockedExchange(&slot->state,2);InterlockedIncrement(&heldLive);InterlockedIncrement(&heldTracked);
}
// The live entry of a tracked copy, nullptr for any other emitter.
Held* TrackedCopy(const uint8_t* emitter) noexcept {
    const uint32_t id=Read<uint32_t>(emitter,kEmitterId);
    for(Held& h:held)if(h.state==2&&h.copy==emitter&&h.copyId==id)return &h;
    return nullptr;
}
// Before every update of a tracked copy: once its original stopped firing (or after kHeldMaxMs) it stops too (one
// more shot at most).
void StopOrphan(Held& h,uint8_t* emitter) noexcept {
    const bool capped=GetTickCount64()-h.since>kHeldMaxMs;
    if(!capped&&OriginalFiring(h))return;
    emitter[kEmitterOneShot]=1;
    if(InterlockedCompareExchange(&h.state,0,2)==2){InterlockedDecrement(&heldLive);InterlockedIncrement(capped?&heldCapped:&heldStopped);}
    if(InterlockedIncrement(&heldLogs)<=16){
        char line[144]{};sprintf_s(line,"%s|copy=%08x|bullet=%d|original=%08x",capped?"MULTISHOT_HELD_CAP":"MULTISHOT_HELD_STOP",
                                   h.copyId,Read<int>(emitter,kEmitterBullet),h.originalId);ModuleLog(line);
    }
}
// The owner's current FP of an emitter (ChrIns +0x1B8 modules, first = data module, +0x150), nullptr without one.
int* OwnerFp(const uint8_t* emitter) noexcept {
    const uint64_t handle=Read<uint64_t>(emitter,kEmitterOwner);if(!Usable(handle))return nullptr;
    auto* chr=static_cast<uint8_t*>(resolve(handle));if(!chr)return nullptr;
    auto* modules=Read<uint8_t*>(chr,kChrDataModules);if(!modules)return nullptr;
    auto* data=Read<uint8_t*>(modules,0);if(!data)return nullptr;
    return reinterpret_cast<int*>(data+kDataFp);
}
uint64_t __fastcall HookUpdate(uint8_t* emitter,float dt) {
    int* fp=nullptr;int before=0;
    if(heldLive>0){
        __try{
            if(Held* h=TrackedCopy(emitter)){
                if(fpReady&&(fp=OwnerFp(emitter))!=nullptr)before=*fp;
                StopOrphan(*h,emitter);
            }
        }__except(EXCEPTION_EXECUTE_HANDLER){fp=nullptr;}
    }
    const uint64_t result=originalUpdate(emitter,dt);
    if(fp){
        __try{
            const int now=*fp;
            if(now<before){*fp=before;InterlockedIncrement(&fpRefunds);InterlockedExchangeAdd(&fpRefunded,before-now);}
        }__except(EXCEPTION_EXECUTE_HANDLER){}
    }
    return result;
}
uint8_t* CreateOne(void* manager,uint8_t* request,int family,int tier,int row) noexcept {
    int original=0;memcpy(&original,request+kReqBulletId,sizeof original);
    memcpy(request+kReqBulletId,&row,sizeof row);
    int error=0;
    void* made=originalCreate(manager,request,&error);
    memcpy(request+kReqBulletId,&original,sizeof original);
    if(made&&netReady){   // a replica's copy must not answer to the owner's emitter id (net delete / child updates)
        auto* copy=static_cast<uint8_t*>(made);
        const int32_t net=Read<int32_t>(copy,kEmitterNetId);
        if(net!=-1){
            memcpy(copy+kEmitterNetId,&kCopyNetId,sizeof kCopyNetId);InterlockedIncrement(&netDetached);
            if(InterlockedIncrement(&netLogs)<=8){
                char line[128]{};sprintf_s(line,"MULTISHOT_NET_DETACH|copy=%08x|row=%d|net=%08x",Read<uint32_t>(copy,kEmitterId),row,static_cast<uint32_t>(net));ModuleLog(line);
            }
        }
    }
    if(made)InterlockedIncrement(&pellets[family][tier]);else InterlockedIncrement(&failed);
    if(InterlockedIncrement(&traces[family])<=32){
        char line[144]{};sprintf_s(line,"MULTISHOT|family=%s|tier=%d|from=%d|to=%d|made=%d|error=%d",kFamilies[family].name,tier+1,original,row,made?1:0,error);
        ModuleLog(line);
    }
    return static_cast<uint8_t*>(made);
}
// Parallel kind: a copy row's bullet moves sideways at spawn (slot 0 / 2 one side, 1 / 3 the other).
// Children of copies have their own rows outside the copy range, so they spawn where their parent is.
void ShiftSide(const uint8_t* emitter,float* m) noexcept {
    const int id=Read<int>(emitter,kEmitterBullet);
    for(const Family& f:kFamilies){
        if(!f.gaps||id<f.cloneBase||id>=f.cloneBase+f.rowSlots*f.slotStride)continue;
        const int slot=(id-f.cloneBase)/f.slotStride,index=(id-f.cloneBase)%f.slotStride;
        if(index>=f.gapCount||!f.gaps[index])return;
        const float x=m[0],y=m[4],z=m[8],len=std::sqrt(x*x+y*y+z*z);
        if(!(len>1e-3f))return;
        const float d=0.1f*f.gaps[index]*((slot&1)?-1.f:1.f)/len;
        m[3]+=x*d;m[7]+=y*d;m[11]+=z*d;
        InterlockedIncrement(&sideShifted);
        if(InterlockedIncrement(&sideLogs)<=16){
            char line[192]{};
            sprintf_s(line,"MULTISHOT_SIDE|bullet=%d|slot=%d|step=%.2f|side=%.2f,%.2f,%.2f|up=%.2f,%.2f,%.2f",id,slot,d*len,x/len,y/len,z/len,m[1],m[5],m[9]);
            ModuleLog(line);
        }
        return;
    }
}
void __fastcall HookSpawn(uint8_t* emitter,uint64_t* out,float* m,int index,int p5) {
    if(emitter&&m){__try{ShiftSide(emitter,m);weaponmaster::OnSpawn(emitter,m);recluse_latent_gf::OnSpawn(emitter,m,index);wolf_orbs::OnSpawn(emitter,m);}__except(EXCEPTION_EXECUTE_HANDLER){}}   //  武器大师 +  Recluse latent
    originalSpawn(emitter,out,m,index,p5);
}
// Home kind: copies need a character to curve back to. A shot that carries none (no lock-on) gets the nearest enemy
// candidate within kRange for its copies (the lion volley's pick; the original is already out). A ground point stays.
constexpr uint8_t kTargetPoint=4;
// the request's first target as it was before AimCopies (restored after the copies; see the header).
struct SavedTarget {bool touched=false,empty=false;uint8_t alignmentGap[14]{};alignas(16) uint8_t first[kTargetSize]{};};
static_assert(offsetof(SavedTarget,first)==16 && sizeof(SavedTarget)==96 && alignof(SavedTarget)==16);
void AimCopies(uint8_t* request,SavedTarget& saved) noexcept {
    uint8_t* first=Read<uint8_t*>(request,kReqTargetBegin);
    const bool empty=!first||first==Read<uint8_t*>(request,kReqTargetEnd);
    if(!empty&&(first[kTargetKind]==kTargetChr||first[kTargetKind]==kTargetPoint))return;
    const uint64_t ownerHandle=Read<uint64_t>(request,kReqOwner);
    void* owner=Usable(ownerHandle)?resolve(ownerHandle):nullptr;if(!owner)return;
    alignas(16) float self[4]{};chrPosition(owner,self);
    Candidate list[kMaxCandidates];const unsigned n=Collect(owner,list);
    uint64_t best=0;float bestD=kRange;
    for(unsigned i=0;i<n;++i){const float d=Distance(list[i].pos,self);if(d<=bestD){bestD=d;best=list[i].handle;}}
    if(!best){InterlockedIncrement(&aimMissed);return;}
    saved.empty=empty;if(!empty)assign(saved.first,first);
    if(SetChr(request,best)){saved.touched=true;InterlockedIncrement(&aimed);}
    else {release(saved.first);InterlockedIncrement(&aimMissed);}
}
void RestoreTarget(uint8_t* request,SavedTarget& saved) noexcept {
    if(!saved.touched)return;
    saved.touched=false;
    uint8_t* first=Read<uint8_t*>(request,kReqTargetBegin);
    if(saved.empty)resize(request+kReqTargets,0);
    else if(first&&first!=Read<uint8_t*>(request,kReqTargetEnd))assign(first,saved.first);
    release(saved.first);
}
// `made` = the original's emitter. A held request (fires until its creator stops it) pairs every copy with it.
void CreatePellets(void* manager,uint8_t* request,const Plan& plan,void* made) noexcept {
    if(plan.family<0||plan.slot<0||plan.slot>=kTiers||plan.index<0)return;
    const bool hold=Read<uint8_t>(request,kReqOneShot)==0;
    if(hold&&!heldReady){InterlockedIncrement(&heldSkipped);return;}
    if(hold&&plan.remote&&!netReady){InterlockedIncrement(&heldSkipped);return;}   // its copies could not be told apart
    if(plan.kind==kKindParallel&&!sideReady){InterlockedIncrement(&sideSkipped);return;}
    auto* original=static_cast<uint8_t*>(made);
    auto keep=[&](uint8_t* copy){if(hold&&copy)Track(copy,original);};
    const Family& f=kFamilies[plan.family];
    if(hold&&InterlockedIncrement(&heldLogs)<=16){
        char line[144]{};sprintf_s(line,"MULTISHOT_HELD|family=%s|tier=%d|bullet=%d|original=%08x|remote=%d",f.name,plan.slot+1,Read<int>(request,kReqBulletId),
                                   Read<uint32_t>(original,kEmitterId),plan.remote?1:0);
        ModuleLog(line);
    }
    if(!f.fan){
        for(int block:kArrowPlan[plan.slot])if(block>=0)keep(CreateOne(manager,request,plan.family,plan.slot,f.cloneBase+block*f.slotStride+plan.index));
        return;
    }
    SavedTarget saved;
    if(plan.kind==kKindHome){__try{AimCopies(request,saved);}__except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&aimMissed);}}
    const uint64_t shooter=Read<uint64_t>(request,kReqOwner);
    const int flip=IsEcho(f)?Alternate(echoFanTurns,shooter):FanFlip(shooter,Read<int>(request,kReqBulletId));
    for(int k:kFanPlan[IsEcho(f)&&plan.slot>1?1:plan.slot]){
        const int offset=k==kFanSide?flip:k==kFanStrongOther?3-flip:k;
        if(offset<0||offset>=f.rowSlots)continue;
        keep(CreateOne(manager,request,plan.family,plan.slot,f.cloneBase+offset*f.slotStride+plan.index));
    }
    __try{RestoreTarget(request,saved);}__except(EXCEPTION_EXECUTE_HANDLER){}
}
}

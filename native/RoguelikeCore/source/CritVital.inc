// 5 %, times the 致命一击 bonuses, less on 强敌 / 夜王 and with more players; raise it later if it does nothing).
// The first settled hit of a throw carries it, inside the owner's own HP packet: one damage number, native co-op sync. It goes in
// after every other scaling, so only the 致命一击 bonuses (SpEffect throwAttackParamChange) raise it.
namespace crit_vital {
constexpr double Share=.05,BossShare=.5;   // 强敌 / 夜王 take half, as they do from 出血 / 冻伤 (NpcParam rows, bloodDamageRate 50)
constexpr std::uint64_t Throw=3000;        // later hits of the same throw (TAE: at most 1 s apart) add nothing
struct Last {UP actor{},handle{};std::uint64_t at{};};
inline std::array<Last,8> recent{};
inline SRWLOCK lock=SRWLOCK_INIT;
inline std::atomic<unsigned> lines{};
// The last hit raised on this thread: DamageMeter asks for it right after the hit settled and shows the share as its own number.
struct Settled{UP hit{};U32 raw{},extra{};};
inline thread_local Settled shared{};
constexpr U32 Burst=41003321;             // SpEffect 0.8 s: dark gold slash and ring on the target, size by sfxSize; the game sends it to the room
#ifdef NATIVE_SELFTEST
inline bool testBoss{};
inline std::vector<std::array<UP,2>> testBursts;
#endif
// As the local player's hit, else a session drops it on enemies another machine controls (SinnerNative.h ApplyFrom)
inline void Show(UP victim,UP player) noexcept {
#ifdef NATIVE_SELFTEST
 if(sword_hit::testRow){testBursts.push_back({victim,player});return;}
#endif
 __try{sinner_native::ApplyFrom(victim,Burst,player);}__except(EXCEPTION_EXECUTE_HANDLER){}
}
// Product of one float over the actor's active effects (node +0x68 & 0x800C0003 = off or its condition is not met).
template<class Pick> inline double Product(UP actor,Pick pick) noexcept {
 double p=1;
 __try{
  const UP m=Read<UP>(actor+0x190);if(!m||Read<UP>(m+0x10)!=actor)return 1;
  unsigned guard=0;
  for(UP n=Read<UP>(m+8);n&&guard<4096;n=Read<UP>(n+0x38),++guard){
   if(Read<U32>(n+0x68,~0u)&0x800C0003u)continue;
   const UP row=Read<UP>(n);if(!row)continue;
   const float f=pick(row);if(f>=0.f&&f<=100.f)p*=f;
  }
 }__except(EXCEPTION_EXECUTE_HANDLER){return 1;}
 return p;
}
// 致命一击 bonuses: throwAttackParamChange rows (+0x164 bit 3), physicsAttackRate (+0x38; the five rates are always equal)
inline double Bonus(UP player) noexcept {return Product(player,[](UP r)noexcept{return Read<U8>(r+0x164)&8?Read<float>(r+0x38,1.f):1.f;});}
// party size cut of the other %HP damage (stateInfo 631): rainDamageCorrection (+0x3E0) of the MultiPlayCorrection row
inline double Party(UP victim) noexcept {return (std::min)(1.0,Product(victim,[](UP r)noexcept{return Read<float>(r+0x3E0,1.f);}));}
inline bool Boss(UP actor,U32 npc) noexcept {
#ifdef NATIVE_SELFTEST
 if(sword_hit::testRow)return testBoss;
#endif
 if(quest_jiahao::IsNightlord(int(npc)))return true;
 const int kind=relic_sys::eng::StrongKind(reinterpret_cast<void*>(actor));
 return kind>=1&&kind<=3;   // 4 = 蓝球敌人, a normal enemy
}
inline bool First(const Victim& v,std::uint64_t now) noexcept {
 AcquireSRWLockExclusive(&lock);
 Last* slot=&recent[0];bool fresh=true;
 for(auto& r:recent){
  if(r.actor==v.actor&&r.handle==v.handle){slot=&r;fresh=now<r.at||now-r.at>=Throw;break;}
  if(r.at<slot->at)slot=&r;
 }
 if(fresh)*slot={v.actor,v.handle,now};
 ReleaseSRWLockExclusive(&lock);
 return fresh;
}
// A sinner of the player type (LocalRewardForge.cpp, after SinnerInvasion.h): fills v and npc. Never a teammate. ReadVictim stays enemies only.
inline bool PlayerSinner(UP actor,Victim& v,U32& npc) noexcept;
// Returns the HP packet after the addition, 0 when nothing was added.
inline int Add(UP module,UP attacker,UP hit,PacketPatch& loose) noexcept {
 if(shared.hit==hit)shared={};
 if(!hit||!attacker||Read<U8>(hit+0x121)!=2)return 0;
 const U32 atk=Read<U32>(hit+0x40);
 const bool helen=::helen_exec::Strike(attacker,atk);   // 复仇者 海伦处决／背刺: her throw is the player's
 if(!helen&&(attacker!=LocalPlayer()||Read<U32>(hit+0x44,~0u)!=1))return 0;
 const UP owner=helen?LocalPlayer():attacker;if(!owner)return 0;
 if(!atk||skill_proc::CritBulletAtk(int(atk))||::echo_release::CopiedShot(atk))return 0;
 const int raw=Read<int>(hit+0x280);if(raw<=0||raw>100000000)return 0;
 auto v=ReadVictim(module);sword_hit::Capsule body{};
 if(v.valid?!sword_hit::Body(v.actor,body):!PlayerSinner(Read<UP>(module+8),v,body.npc))return 0;
 const bool boss=v.enemy&&Boss(v.actor,body.npc);
 const double mult=Bonus(owner),party=Party(v.actor);
 const double extra=v.maximum*Share*(boss?BossShare:1.0)*mult*party;
 if(!(extra>=1)||!First(v,Now()))return 0;
 const int total=int((std::min)(double(raw)+extra+.5,100000000.0));
 auto* frame=OwnerFrame(module,attacker,hit);
 if(!Rewrite(hit,total,frame?frame->patch:loose))return 0;
 shared={hit,U32(raw),U32(total-raw)};
 Show(v.actor,owner);
 if(lines.fetch_add(1)<200)Log("CRIT_VITAL|atk=%u|npc=%u|boss=%d|max=%u|bonus=%.3f|party=%.3f|hit=%d|extra=%d",atk,body.npc,boss?1:0,v.maximum,mult,party,raw,total-raw);
 return total;
}
}
// Returns what was added to this hit and its damage before that, once; 0 = nothing was added.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_CritShareV1(UP hit,U32* raw) noexcept {
 const auto s=crit_vital::shared;if(!hit||!raw||s.hit!=hit)return 0;
 crit_vital::shared={};*raw=s.raw;return s.extra;
}

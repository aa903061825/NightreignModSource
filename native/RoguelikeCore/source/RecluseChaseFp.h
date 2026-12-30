#pragma once
//  隐士 元素追击  each chase shot remembers the focus cost of the spell that
// released it, and its hit is multiplied by 1 + 2 % per point on top of the stat correction (UndertakerBurstScale.h).
// The cost is the one the native castability check (0x6D12A0, asked by ExecMagic right before the cast) compares with the focus
// bar, reductions included: the spell itself is paid only at its release, which can be later than the hit of the fast shots.
namespace recluse_chase {
constexpr U32 AtkMagic=1263502u,AtkFire=1263503u,AtkThunder=1263508u,AtkHoly=1263509u;
constexpr unsigned PermillePerFp=20u;
constexpr int FpTop=9999;                          // only keeps the product inside 32 bits
constexpr std::uint64_t CostFreshMs=1000u;         // check -> cast signal -> next Core tick
constexpr std::uint64_t BladeMinMs=2500u;          // the blade hovers 3.2 s and the next chase can start after 3 s
constexpr std::uint64_t ShotMaxMs=10000u;
constexpr U32 AtkOf(unsigned elem) noexcept {return elem==2u?AtkFire:elem==3u?AtkThunder:elem==4u?AtkHoly:AtkMagic;}
constexpr bool IsChase(U32 attack) noexcept {return attack==AtkMagic||attack==AtkFire||attack==AtkThunder||attack==AtkHoly;}
constexpr unsigned Apply(unsigned permille,int fp) noexcept {
 return fp<=0?permille:unsigned(std::uint64_t(permille)*(1000u+PermillePerFp*unsigned(fp>FpTop?FpTop:fp))/1000u);
}
struct Shot {U32 attack{};int fp{};std::uint64_t at{};};
struct Shots {
 Shot list[4]{};unsigned next{};
 constexpr void Add(U32 attack,int fp,std::uint64_t now) noexcept {list[next++%4u]={attack,fp,now};}
 // newest shot of this attack that can have arrived by now
 constexpr int Fp(U32 attack,std::uint64_t now) const noexcept {
  const Shot* best=nullptr;
  for(const auto& s:list){
   if(!s.attack||s.attack!=attack||now<s.at)continue;
   const std::uint64_t age=now-s.at;
   if(age>ShotMaxMs||(attack==AtkMagic&&age<BladeMinMs))continue;
   if(!best||s.at>best->at)best=&s;
  }
  return best?best->fp:0;
 }
};
inline SRWLOCK lock=SRWLOCK_INIT;
inline Shots shots{};
inline int castFp{};
inline std::uint64_t castAt{};
inline void NoteCost(int fp,std::uint64_t now) noexcept {AcquireSRWLockExclusive(&lock);castFp=fp;castAt=now;ReleaseSRWLockExclusive(&lock);}
inline int NoteShot(unsigned elem,bool spell,std::uint64_t now) noexcept {
 AcquireSRWLockExclusive(&lock);
 const int fp=spell&&castAt&&now-castAt<=CostFreshMs?castFp:0;   // the hook and the tick share GetTickCount64
 shots.Add(AtkOf(elem),fp,now);
 ReleaseSRWLockExclusive(&lock);return fp;
}
inline int HitFp(U32 attack,std::uint64_t now) noexcept {
 if(!IsChase(attack))return 0;
 AcquireSRWLockShared(&lock);const int fp=shots.Fp(attack,now);ReleaseSRWLockShared(&lock);return fp;
}
constexpr bool Check() noexcept {
 Shots s{};
 if(s.Fp(AtkMagic,9000)!=0)return false;
 s.Add(AtkMagic,24,10000);
 if(s.Fp(AtkMagic,10100)!=0||s.Fp(AtkMagic,13300)!=24||s.Fp(AtkFire,13300)!=0)return false;
 s.Add(AtkMagic,57,13000);                         // the first blade lands after the second one was called
 if(s.Fp(AtkMagic,14400)!=24||s.Fp(AtkMagic,16300)!=57)return false;
 s.Add(AtkFire,36,16000);s.Add(AtkFire,0,19000);   // a cocktail shot after a paid one keeps the plain damage
 if(s.Fp(AtkFire,16800)!=36||s.Fp(AtkFire,19700)!=0||s.Fp(AtkFire,40000)!=0)return false;
 s.Add(AtkHoly,12,22000);                          // wraps over the oldest entry
 return s.Fp(AtkHoly,22700)==12&&s.Fp(AtkMagic,16300)==57;
}
static_assert(Check());
static_assert(AtkOf(0)==AtkMagic&&AtkOf(1)==AtkMagic&&AtkOf(2)==AtkFire&&AtkOf(3)==AtkThunder&&AtkOf(4)==AtkHoly);
static_assert(Apply(1981,0)==1981&&Apply(1000,1)==1020&&Apply(1981,24)==2931&&Apply(1981,57)==4239&&Apply(2600,FpTop)==522548);
}

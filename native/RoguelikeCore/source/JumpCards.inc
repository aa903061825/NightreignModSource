// after hero_a and before general_v1, whose evade and guard hooks call in here. Local player only.
//   hits       a jump attack of this player hit an enemy -> SigHit for the script, cooldown and gauge back
//   guards     a blocked hit -> SigGuard
//   ward       while 鸦山的庇护 is ready in a jump the next attack does nothing at all to the player -> SigVoid ( Negate)
//   i-frames   the script's rows open them (a jump, 石像鬼的觉悟's extra jump); an attack they swallowed in a jump -> SigLeap
//   rolls      with 石像鬼的觉悟 a roll or backstep avoids nothing ( Unroll)
//   swings     the script holds a row while an empowered heavy attack or weapon skill runs; its hit -> SigSwing. A weapon skill of 落叶丹恩的盟誓 runs 1.3x as fast (hero_a::swift):
//              its clips do not read the script's rate
//   burst      落叶丹恩的盟誓 with a character skill: the script says when (DaneThere), the shockwave goes off where the skill hit its enemy . A heavy attack or weapon skill has it in front of the player, by the script
//   steering   while the row of the black knight's winged jump, 鸦山's rise, 石像鬼的觉悟's extra jump or the death knight's bolt is on, the player's own velocity is replaced where the game hands it to its collision solver
//              (0x46f8b0 -> 0xd977f0), so walls, steps and other characters stay the game's business
//   plunge     黑骑士的盟誓: while the script holds KnightDive the winged jump goes to the enemy, locked or the nearest ahead, wherever the stick points
namespace jump_cards {
using Time=std::uint64_t;
constexpr U32 Exile=8974031,Raven=8974032,Knight=8974034,Godfrey=8974035,Gargoyle=8974036,NodeHook=8974060,Stele=8974037,Death=8974029,Duchess=8974039,Dane=8974033,Bird=8974038;
constexpr U32 SigGuard=8974040,SigHit=8974041,SigLeap=8974042,SigSwing=8974159,SigVoid=8974043;
constexpr U32 LeapGuard=8974050,HookPaid=8974055,KnightLift=8974062,RavenWard=8974070,RavenRise=8974072,AirA=8974193,AirB=8974194,BoltFly=8974141,BoltDir1=8974142,BoltDir2=8974143,BoltDir4=8974144;
constexpr U32 BoltPillar=8974146;constexpr U32 KnightDive=8974149;   // AtkParam_Pc: 死骑士's lightning where the cleave lands; it is part of that jump attack
constexpr U32 DaneSwing=8974154,DaneArt=8974155,DaneWave=8974158,DaneThere=8974172,BirdHold=8974166,BirdSwing=8974167;   // BirdHold: in a 神鸟 field, whoever opened it
struct Cd { Time next{}; bool Enter(Time now,Time wait) noexcept {if(now<next)return false;next=now+wait;return true;} };
// A row the script puts on once opens a window of its own length: the row is seen a frame late and its removal is not awaited.
struct Window {
    bool was{};Time end{};
    Time Sample(bool on,Time now,Time length) noexcept {if(on&&!was)end=now+length;if(!on)end=0;was=on;return end;}
};
inline std::atomic<Time> leapUntil{},ravenUntil{};
inline std::atomic<UP> owner{},hitter{},blocked{},leapt{},landed{},victim{},swinging{},swung{};   // owner: the local player with any of the cards; the rest: events for Frame
inline std::atomic<Time> struckAt{};   // when victim was hit
inline std::atomic<bool> ward{};inline std::atomic<UP> voided{};inline std::atomic<Time> voidUntil{};   // 鸦山的庇护: ready; the player an attack was swallowed for; up to when the same blow is
inline std::atomic<bool> guards{};
inline std::atomic<unsigned> logs{};
inline bool Leaping(UP p) noexcept {return p&&p==owner.load()&&GetTickCount64()<leapUntil.load();}
// An enemy's attack (AtkParam_Npc row) went through the player during those i-frames. It is asked every frame the hit overlaps; the script counts one a take-off.
inline void Avoided(UP p,UP descriptor) noexcept {
    if(descriptor&&Leaping(p)&&Read<int>(descriptor+8,-1)==0&&Read<int>(descriptor,-1)>0)leapt.store(p);
}
// 石像鬼的觉悟: a roll or backstep avoids nothing. Its i-frames are JumpTable 8 (action flags +0x58 bit 1) of a clip 027000-027999, the same test 米莉森's window and the precise dodge of
// GameplayFixes use; the flag is taken back as the game asks for it, the time line writes it anew every frame. Everyone else who sets it (weapon skills, hero skills, getting up) keeps it.
inline std::atomic<UP> stone{};   // the local player with the card
inline bool RollClip(int anim) noexcept {return anim>=0&&anim%1000000>=27000&&anim%1000000<28000;}
inline bool InRoll(UP p) noexcept {   // every layer that plays is queued again each frame and a stance may come after the roll: the last four entries
    const UP ta=sinner_invasion::TimeAct(p);const U32 w=ta?Read<U32>(ta+0xe8,99):99;if(w>=10)return false;
    for(U32 back=1;back<=4;++back)if(RollClip(Read<std::int32_t>(ta+0x20+((w+10-back)%10)*0x14,-1)))return true;
    return false;
}
inline void Unroll(UP p) noexcept {
    if(!p||p!=stone.load())return;
    const UP mods=Read<UP>(p+0x1b8),flags=mods?Read<UP>(mods+8):0;
    if(!flags||!(Read<U8>(flags+0x58)&2)||!InRoll(p))return;
    __try{_InterlockedAnd64(reinterpret_cast<volatile long long*>(flags+0x58),~2ll);}__except(EXCEPTION_EXECUTE_HANDLER){}
}
inline void Guarded(UP p) noexcept {if(p&&guards.load()&&p==owner.load())blocked.store(p);}
// 鸦山的庇护. ResolveHitObserver asks here before the game settles an attack on somebody (0x437010 / 0x4314d0), and settles nothing if the answer is yes: no damage, no status, no reaction, no push, and
// whoever struck goes on as after any hit. By then the game has seen to i-frames, teams and what this attack has already hit, so an attack is asked about once and a teammate's never.
// hit: +0x34 what kind of contact, 0x40 = the player's own attack parried; +0x40 AtkParam row, +0x44 table (0 Npc, 1 Pc); +0x2b8 parried already.
// Used up only by an attack that deals damage or takes hold (throwFlag 1): 2000 rows of AtkParam_Npc do neither. The script hears of it a frame later and puts the damage cut on another frame
// after that, so what comes with it (the other pellets of a volley) goes the same way for 0.1 s.
constexpr Time VoidMs=100;
inline bool Harms(UP row) noexcept {
    if(!row)return false;
    if(Read<U8>(row+0x7d)==1)return true;
    for(const U32 at:{0x50u,0x52u,0x54u,0x56u,0x188u,0x3eu,0x40u,0x42u,0x44u,0x186u})if(Read<std::uint16_t>(row+at))return true;   // atkPhys, Mag, Fire, Thun, Dark and their weapon rates
    return false;
}
inline bool Negate(UP module,UP attacker,UP hit) noexcept {
    const UP p=owner.load();if(!p||!module||!hit)return false;
    const Time now=GetTickCount64();if(!ward.load()&&now>=voidUntil.load())return false;
    bool mine{};int id{},table{};U8 hold{};
    __try{
        if(Read<UP>(module+8)!=p||attacker==p||Read<int>(hit+0x34)==0x40||Read<U8>(hit+0x2b8))return false;
        id=Read<int>(hit+0x40,-1);table=Read<int>(hit+0x44,-1);if(id<0||table<0||table>1||!::ut_quake::lookup)return false;
        const UP row=::ut_quake::Row(table,id);mine=Harms(row);if(mine)hold=Read<U8>(row+0x7d);
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    if(!mine)return false;
    const bool first=ward.exchange(false);if(!first&&now>=voidUntil.load())return false;
    if(first){voidUntil.store(now+VoidMs);voided.store(p);}
    if(logs.fetch_add(1)<200)Log("JUMP_RAVEN_VOID|atk=%d|table=%d|hold=%u|first=%u",id,table,hold==1?1u:0u,first?1u:0u);
    return true;
}
inline bool JumpAttack(U32 attack) noexcept {
    AcquireSRWLockExclusive(&::style::playLock);const U32 mask=::style::AttackMask(attack);ReleaseSRWLockExclusive(&::style::playLock);
    return (mask&::style::B(::style::Jump))!=0||attack==BoltPillar;
}
// 落叶丹恩的盟誓: where the empowered swing hit. Settled at the hit, while the enemy is surely there; kept as its handle and the place on its body, so that a walk, a pull or the world's re-centring in the frame or two until
// the script answers takes it along. at: the same place as it was, for an enemy that is gone by then.
struct Vec {float x{},y{},z{},w{};};
struct Blow {Time handle{},time{};Vec on{},at{};bool placed{},touch{};};   // placed: false = hit, but nobody knows where
inline SRWLOCK blowLock=SRWLOCK_INIT;inline Blow lastBlow{};
inline bool Where(UP enemy,Vec& at) noexcept {
    const UP ph=enemy?Read<UP>(Read<UP>(enemy+0x1b8)+0x68):0;if(!ph||Read<UP>(ph+8)!=enemy)return false;
    const Vec v=Read<Vec>(ph+0x70);if(!std::isfinite(v.x+v.y+v.z)||(v.x==0&&v.y==0&&v.z==0))return false;at=v;return true;   // all zeros: could not be read
}
// me, foe: where they stand; height, radius: the enemy's capsule (0 = not known). On the side of its body that faces the player, as high as the player's chest where the body reaches that far.
inline Vec BurstPoint(const Vec& me,const Vec& foe,float height,float radius) noexcept {
    const float x=me.x-foe.x,z=me.z-foe.z,l=std::sqrt(x*x+z*z),go=l>1.f?(std::min)((std::max)(0.f,radius),l-1.f)/l:0.f;
    const float top=height>.4f?height*.7f:1.2f,low=(std::min)(1.2f,top);
    return {foe.x+x*go,foe.y+(std::min)(top,(std::max)(low,me.y+1.2f-foe.y)),foe.z+z*go,1};
}
// The contact point in the hit (+0x1F0, EchoRelease.h) counts only within 3 m of the enemy's capsule: necks and tails reach past it, and the wave (4 m) still gets the body.
inline bool OnBody(const Vec& c,const Vec& foe,float height,float radius) noexcept {
    const float x=c.x-foe.x,z=c.z-foe.z,r=(std::max)(radius,.4f),h=(std::max)((std::max)(height,1.8f),2*r),y=c.y-foe.y,up=y-(std::min)(h-r,(std::max)(r,y));
    return std::isfinite(x+y+z)&&std::sqrt(x*x+up*up+z*z)<=r+3.f;
}
inline void Store(const Blow& b) noexcept {AcquireSRWLockExclusive(&blowLock);if(!lastBlow.time)lastBlow=b;ReleaseSRWLockExclusive(&blowLock);}   // the first of a frame
inline void Keep(UP p,UP enemy,UP hit) noexcept {
    Blow b{};b.time=GetTickCount64();Vec me{},foe{};if(!Where(p,me)||!Where(enemy,foe)){Store(b);return;}   // told all the same: an older hit's place must not stand in for it
    ::ironeye_triple::sword_hit::Capsule body{};if(!::ironeye_triple::sword_hit::Body(enemy,body))body.height=body.radius=0;
    b.handle=Read<Time>(enemy+8);b.at=BurstPoint(me,foe,body.height,body.radius);b.placed=true;
    const Vec c{Read<float>(hit+0x1f0,NAN),Read<float>(hit+0x1f4,NAN),Read<float>(hit+0x1f8,NAN),1};
    if(logs.fetch_add(1)<200)Log("JUMP_DANE_HIT|contact=%.2f,%.2f,%.2f|guess=%.2f,%.2f,%.2f|body=%.1f,%.1f",c.x-foe.x,c.y-foe.y,c.z-foe.z,b.at.x-foe.x,b.at.y-foe.y,b.at.z-foe.z,body.height,body.radius);
    if(OnBody(c,foe,body.height,body.radius)){b.at=c;b.touch=true;}
    b.on={b.at.x-foe.x,b.at.y-foe.y,b.at.z-foe.z,0};
    Store(b);
}
inline Blow Take() noexcept {AcquireSRWLockExclusive(&blowLock);const Blow b=lastBlow;lastBlow={};ReleaseSRWLockExclusive(&blowLock);return b;}
bool EmitBurst(UP p,U32 behavior,const Vec& at) noexcept;   // JumpCardsBurst.h, after PlayerClone.h
// Core's shockwaves are no swing, but 玛莲妮亚技艺's own hits (skill and counter by level) are in the same table: those are the skill's
inline std::atomic<bool> daneSwings{};   // it is 落叶丹恩's empowered attack that runs, not only 神鸟's
inline bool Swing(U32 attack,bool dane) noexcept {return !::ut_burst::Lookup(attack)||(dane&&attack>=9777440&&attack<=9777474);}
// A flip's blade and landing wave can straddle Frame(). Only their JumpCards
// notification is shared. HP, stance, style and other hit listeners stay per hit.
// Reset on the next wind-up, not the passage of time: 500030 can become
// FallLoop for seconds before 500031 releases the very same slash's wave.
inline bool FlipPart(U32 id) noexcept {
    return (id>=1267200&&id<=1267221)||(id>=1267060&&id<=1267062)
        ||(id>=1267300&&id<=1267321)||(id>=1267160&&id<=1267162);
}
// Both action sets use the same wind-up. Air landing continues the credit.
inline bool FlipStartClip(int id) noexcept {
    return (id>=318500020&&id<=318500023)||id==318500030
        ||(id>=318500060&&id<=318500063)||id==318500070;
}
inline bool FlipWindup(int id,float t) noexcept {
    return FlipStartClip(id)&&t>=0.f&&t<.5f;
}
inline std::atomic<Time> flipPaid{};
// Same latest four layers as InRoll. 0 = no usable timeline, 1 = another
// action, 2 = flip/landing, 3 = a new wind-up (before any of its hits).
inline int FlipPhase(UP p) noexcept {
    const UP ta=sinner_invasion::TimeAct(p);
    const U32 w=ta?Read<U32>(ta+0xe8,99):99;
    if(w>=10)return 0;
    for(U32 back=1;back<=4;++back){
        const UP slot=ta+0x20+((w+10-back)%10)*0x14;
        const int id=Read<int>(slot,-1);
        if(FlipWindup(id,Read<float>(slot+8,-1.f)))return 3;
        if(FlipStartClip(id)||id==318500031||id==318500071)return 2;
    }
    return 1;
}
inline void FlipFrame(UP p,Time now) noexcept {
    const Time paid=flipPaid.load();if(!paid)return;
    const int phase=FlipPhase(p);
    // Keep the credit through FallLoop. Drop stale state if the timeline
    // is missing; the ground blade and wave are at most .26 s apart.
    if(phase==3||(!phase&&now>=paid+450)||now>=paid+12000)flipPaid=0;
}
inline bool CreditJump(U32 id,Time now,UP p=0) noexcept {
    // A sunflower wave in this same flip (optional #16) shares its credit.
    // Never merge ordinary jumping attacks or the weapon skill.
    if(!FlipPart(id)&&!(id>=8492002&&id<=8492004&&p&&FlipPhase(p)==2))return true;
    Time empty=0;
    return flipPaid.compare_exchange_strong(empty,now?now:1);
}
inline void Hit(UP p,U32 attack,U32 domain,bool damaged,UP enemy,UP hit) noexcept {
    if(!damaged||domain!=1||!p||p!=owner.load())return;
    if(p==hitter.load()&&JumpAttack(attack)){
        const Time now=GetTickCount64();
        if(CreditJump(attack,now,p)){victim.store(enemy);struckAt.store(now);landed.store(p);}
        return; // a second part is not a separate Dane skill strike either
    }
    if(p==swinging.load()&&Swing(attack,daneSwings.load())){Keep(p,enemy,hit);swung.store(p);}   // not a shockwave or a summon that lands while the swing lasts
}

// ---- steering
// Up to High in Rise seconds, slowing down like a throw, then the game's own fall.
// 黑骑士的盟誓: the jump after a weapon skill; the game's own take-off starts it. 鸦山的庇护 (AtOnce): from the very step it begins, whatever the player was doing: the same take-off
// pushes 0.2 s into its clip, and a player who was falling had reached the ground by then.
struct Lift {
    static constexpr float Kick=4.f,Drop=.75f,Stop=1.25f;   // m/s up that count as the take-off (its clip sets 9 at 0.2 s); s back down on level ground from 5.5 m; m left to the locked enemy's middle
    float High{5.5f},Rise{.9f};bool atOnce{};   // m; s to the top
    static Lift AtOnce() noexcept {Lift l{};l.High=3.5f;l.Rise=.5f;l.atOnce=true;return l;}
    static Lift Air() noexcept {Lift l{};l.High=2.f;l.Rise=.45f;l.atOnce=true;return l;}   // 石像鬼的觉悟's extra jump: as high as a jump from the ground, from the very step it begins
    Vec goal{};bool target{},blocked{};float t{-1.f},up{},last{},step{},stuck{};   // t: s since the take-off, below 0 = still on the ground; step: m asked for the last time
    // The plunge out of 黑骑士's jump: along the ground it goes where the enemy is by the time the player is down. Up and down it stays as it was.
    static constexpr float Fast=16.f,Far=9.f,Pull=20.f;   // m/s; m in all; m/s2 the rest of the fall is reckoned with (the clips fall with 15 to 20: there early rather than late)
    bool dive{};float ground{},gone{};int turned{};float fell{};   // ground: height of the spot it comes down on; gone: m carried; turned: steps in which a turn may have stopped the fall, fell: how fast it was
    static float Fall(float high,float down) noexcept {return (std::sqrt(down*down+2.f*Pull*(std::max)(0.f,high))-down)/Pull;}
    float Rest(const Vec& at,float vy) const noexcept {return t<Rise&&!blocked?Rise-t+Fall(at.y+High-Way(t)-ground,0.f):Fall(at.y-ground,(std::max)(0.f,-vy));}
    float Way(float s) const noexcept {const float u=(std::min)(1.f,s/Rise);return High*u*(2.f-u);}
    // The velocity for this physics step; false = the game's own stays.
    bool Step(const Vec& at,float dt,Vec& v) noexcept {
        if(!(dt>0)||dt>.1f||!std::isfinite(at.x+at.y+at.z+v.x+v.y+v.z))return false;
        if(t<0){if(!atOnce&&v.y<Kick)return false;t=0;last=at.y;}
        bool mine=false;
        if(t<Rise&&!blocked){
            if(step>dt){stuck=at.y-last<.25f*step?stuck+dt:0.f;}   // faster than 1 m/s and hardly any higher: a ceiling
            blocked=stuck>=.05f;last=at.y;
            step=blocked?0.f:Way(t+dt)-Way(t);up+=step;v.y=step/dt;mine=true;
        }
        t+=dt;
        if(turned>0){--turned;if(!mine&&fell<v.y){v.y=fell-Pull*dt;mine=true;}}   // the turn is a warp on the spot: the fall goes on as if there had been none
        fell=v.y;
        if(dive&&target){
            const float dx=goal.x-at.x,dz=goal.z-at.z,dist=std::sqrt(dx*dx+dz*dz),left=(std::min)(dist-Stop,Far-gone);
            const float speed=left>.02f?(std::min)(Fast,left/(std::max)(Rest(at,v.y),dt)):0.f;
            gone+=speed*dt;v.x=speed>0?dx/dist*speed:0.f;v.z=speed>0?dz/dist*speed:0.f;return true;
        }
        if(target){   // long in the air: not past the enemy that is locked
            const float dx=goal.x-at.x,dz=goal.z-at.z,dist=std::sqrt(dx*dx+dz*dz);
            if(dist>.01f){
                const float toward=(v.x*dx+v.z*dz)/dist,most=(std::max)(0.f,dist-Stop)/(std::max)(Rise+Drop-t+dt,.1f);
                if(toward>most){v.x-=dx/dist*(toward-most);v.z-=dz/dist*(toward-most);mine=true;}
            }
        }
        return mine;
    }
};
// 死骑士的巡游: 0.35 s as a bolt, then the leap of a319_040010 (played by a319_040030) onto the enemy just hit, the locked one or straight ahead; its blow comes down at 1.02 s.
struct Bolt {
    static constexpr float Dash=.35f,Reach=5.f,Lift=1.2f,Arrive=1.02f,High=1.f,Stop=1.25f,Far=14.f,Ahead=3.5f,Fall=4.f,Again=.85f;   // Far: from a bolt straight back it reaches an enemy 10 m away. Again: 0.07 s before the blow begins it faces the enemy once more. Stop: near enough for a claw or a dagger; Ahead: nobody to go to, as far as the skill itself carries
    float dx{},dz{},t{},gone{},leapt{},ground{};Vec goal{};bool target{};   // ground: world height of the spot it comes down on
    static float Arc(float s) noexcept {return 4.f*High*s*(1.f-s);}
    bool Leaping() const noexcept {return t>=Dash-1e-4f;}
    // an enemy that has walked aside since the leap began: worth another turn from half a metre and 6 degrees on. (fx, fz): the way the body looks
    static bool Astray(float fx,float fz,float x,float z) noexcept {const float d=std::sqrt(x*x+z*z);return d>.5f&&fx*x+fz*z<.9945f*d;}
    bool Step(const Vec& at,float dt,Vec& v) noexcept {
        if(!(dt>0)||dt>.1f||!std::isfinite(at.x+at.y+at.z+v.x+v.y+v.z))return false;
        const float was=t;t+=dt;
        if(was<Dash-1e-4f){   // straight along its way, a little up, so that the leap starts off the ground
            const float speed=(std::min)(Reach/Dash,(Reach-gone)/dt);gone+=speed*dt;
            v.x=dx*speed;v.z=dz*speed;v.y=Lift;return true;
        }
        if(was>=Arrive-1e-4f){v.x=v.z=0;v.y=(std::min)(v.y,-Fall);return true;}   // down: neither the clip's slide nor a target that walks off moves it any more
        const float rest=(std::max)(Arrive-was,dt),span=Arrive-Dash,s=(was-Dash)/span,next=(std::min)(1.f,(t-Dash)/span);
        const float over=at.y-ground-Arc(s);   // what is left of the height it started from: gone when the blow lands
        v.y=std::clamp((Arc(next)-Arc(s)-over*(std::min)(1.f,dt/rest))/dt,-30.f,15.f);
        v.x=v.z=0;if(!target)return true;
        const float ex=goal.x-at.x,ez=goal.z-at.z,dist=std::sqrt(ex*ex+ez*ez),left=(std::min)(dist-Stop,Far-leapt);
        if(left<=.05f||dist<.01f)return true;
        const float speed=(std::min)(25.f,left/rest);leapt+=speed*dt;v.x=ex/dist*speed;v.z=ez/dist*speed;return true;
    }
};
static_assert(::ut_burst::Lookup(8974158)&&::ut_burst::Lookup(8974168)&&::ut_burst::Lookup(BoltPillar),"the two cards' own shockwave and feather are no swing");
inline SRWLOCK lock=SRWLOCK_INIT;
inline Lift lift{};inline Bolt bolt{};inline bool bolting{};   // bolting: which of the two the solver's step asks
inline std::atomic<UP> steered{};   // the collision controller of the carried player, 0 = nobody is
inline UP physicsOf{};
inline void __fastcall Submit(UP controller,Vec* v) noexcept {
    if(controller&&controller==steered.load(std::memory_order_acquire)){
        __try{
            AcquireSRWLockExclusive(&lock);
            const UP ph=physicsOf;const float dt=ph?Read<float>(Read<UP>(ph+0x3a0)+8):0.f;const Vec at=ph?Read<Vec>(ph+0x70):Vec{};
            Vec now=*v;if(ph&&Read<UP>(ph+0x98)==controller&&(bolting?bolt.Step(at,dt,now):lift.Step(at,dt,now))){*v=now;*reinterpret_cast<float*>(ph+0x134)=now.y;}   // +0x130: what the next gravity step starts from
            ReleaseSRWLockExclusive(&lock);
        }__except(ReleaseSRWLockExclusive(&lock),EXCEPTION_EXECUTE_HANDLER){steered.store(0);}
    }
    Fn<void(__fastcall*)(UP,const Vec*)>(0xd977f0)(controller,v);
}
constexpr UP SubmitSite=0x4702c6;
constexpr U8 SubmitBytes[5]={0xe8,0x25,0x75,0x92,0x00};   // the first of the two controllers; the second reads the same vector
inline bool Prepare(std::vector<Patch>& patches) {
    if(!ExactGuard(SubmitSite,SubmitBytes,5)){Log("JUMP_CARDS_GUARD|site=%X",U32(SubmitSite));return false;}
    const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBase);
    const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(imageBase+dos->e_lfanew);
    auto page=static_cast<U8*>(NearMemory(imageBase,nt->OptionalHeader.SizeOfImage));if(!page)return false;
    Code c;c.absolute(reinterpret_cast<UP>(&Submit));memcpy(page,c.b.data(),c.b.size());
    auto call=JumpPatch(imageBase+SubmitSite,SubmitBytes,5,reinterpret_cast<UP>(page));DWORD old{};
    if(!call.address||!VirtualProtect(page,0x1000,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,c.b.size())){VirtualFree(page,0,MEM_RELEASE);return false;}
    call.after[0]=0xe8;patches.push_back(call);reward_eligibility::card_ready::mask.fetch_or(reward_eligibility::card_ready::Steer);
    Log("JUMP_CARDS_PREPARED|steer=1");return true;
}
inline float HeightOver(const Vec& at) noexcept {
    float part{};undertaker_blink::Vec n{};
    const int r=undertaker_blink::Ray({at.x,at.y+.5f,at.z,1},{at.x,at.y-14.f,at.z,1},part,n);
    return r==1?(std::max)(0.f,part*14.5f-.5f):r==0?14.f:1.5f;   // 14 = nothing below for that far
}
inline bool Goal(UP p,const Vec& at,float ahead,Vec& goal) noexcept {
    if(Read<U8>(p+0xD1)==1){goal=Read<Vec>(p+0xE0);if(std::isfinite(goal.x+goal.y+goal.z))return true;}
    float fx{},fz{},rx{},rz{};
    if(ahead<=0||!undertaker_blink::Facing(p,fx,fz,rx,rz))return false;
    goal={at.x+fx*ahead,at.y,at.z+fz*ahead,1};return true;
}
enum class Carry:U32 {None,Wings,Raven,AirA,AirB};
constexpr const char* Name(Carry c) noexcept {return c==Carry::Raven?"JUMP_RAVEN":c==Carry::Wings?"JUMP_WING":"JUMP_AIR";}
inline Carry lifting{};
// A body looks along -(sin, cos) of its yaw. The game's own instant turn, with the place it has now (as undertaker_blink::Submit); the pose is checked against the body first.
bool Turn(UP p,const Vec& at,const Vec& goal) noexcept;
// 黑骑士's plunge, nobody locked: the nearest enemy ahead that can be seen. One that is off to the side counts as farther away.
constexpr float Ahead=.5f,Below=9.f,Above=4.f;   // cosine: 60 degrees to either side; m
inline float Rank(const Vec& at,float fx,float fz,const Vec& foe) noexcept {   // below 0: not one to go to
    const float x=foe.x-at.x,z=foe.z-at.z,y=foe.y-at.y,l=std::sqrt(x*x+z*z);
    if(!std::isfinite(x+y+z)||l>Lift::Far+Lift::Stop||y<-Below||y>Above)return -1.f;
    const float c=l>.5f?(x*fx+z*fz)/l:1.f;return c<Ahead?-1.f:l*(2.f-c);
}
inline Time Seek(UP p,const Vec& at) noexcept {
    float fx{},fz{},rx{},rz{},best=0;Time found=0;const UP world=sinner_native::World();if(!world||!undertaker_blink::Facing(p,fx,fz,rx,rz))return 0;
    __try{
        sinner_blight::Walk(world,[&](UP c){
            if(!c||c==p||Read<UP>(c)!=imageBase+sinner_native::EnemyVtable||blaidd::Friendly(Read<U8>(c+blaidd::kTeam)))return;
            Vec foe{};if(!Where(c,foe))return;const float r=Rank(at,fx,fz,foe);if(r<0||(found&&r>=best))return;
            const auto s=sinner_native::ReadActor(world,c);if(!s.valid||s.hp==0)return;
            float part{};undertaker_blink::Vec n{};if(undertaker_blink::Ray({at.x,at.y+1.2f,at.z,1},{foe.x,foe.y+1.2f,foe.z,1},part,n)==1)return;   // a wall or a floor between
            best=r;found=Read<Time>(c+8);
        });
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
    return found;
}
inline bool diving{};inline Time prey{},turnedAt{};inline Vec preyAt{};   // the enemy it goes to when nobody is locked: chosen once, as the plunge starts
inline void Raise(UP p,Carry kind,bool plunge) noexcept {
    __try{
        const UP ph=kind!=Carry::None?Read<UP>(Read<UP>(p+0x1b8)+0x68):0;
        const bool same=ph&&Read<UP>(ph+8)==p&&Read<UP>(ph+0x98)&&lifting==kind;
        if(lifting!=Carry::None&&!same&&logs.fetch_add(1)<200)Log("%s_END|t=%.2f|up=%.2f|ceiling=%u",Name(lifting),lift.t,lift.up,lift.blocked?1u:0u);
        if(!ph||Read<UP>(ph+8)!=p||!Read<UP>(ph+0x98)){
            if(diving&&logs.fetch_add(1)<200)Log("JUMP_WING_DIVE_END|t=%.2f|gone=%.2f",lift.t,lift.gone);
            diving=false;lifting=Carry::None;steered.store(0);return;
        }
        const Vec at=Read<Vec>(ph+0x70);Vec goal{};bool found=kind==Carry::Wings&&Goal(p,at,0.f,goal);   // only a lock counts
        const bool dive=plunge&&kind==Carry::Wings,first=dive&&!(same&&diving),locked=found;float ground=at.y,gone=0;bool there=false;
        if(first){prey=locked?0:Seek(p,at);turnedAt=0;preyAt=at;}
        if(dive&&!locked&&prey){const UP e=sinner_native::Resolve(sinner_native::World(),prey);Vec foe{};if(e&&Where(e,foe))preyAt=foe;goal=preyAt;found=true;}   // gone meanwhile: where it was last
        if(dive&&found){   // the ground where it comes down; none there (a cliff between) = the game's own way
            AcquireSRWLockShared(&lock);gone=same?lift.gone:0.f;ReleaseSRWLockShared(&lock);
            const float x=goal.x-at.x,z=goal.z-at.z,l=std::sqrt(x*x+z*z),go=l>.01f?(std::max)(0.f,(std::min)(l-Lift::Stop,Lift::Far-gone))/l:0.f;
            const Vec spot{at.x+x*go,(std::max)(at.y,goal.y)+.5f,at.z+z*go,1};const float under=HeightOver(spot);there=under<13.9f;ground=spot.y-under;
        }
        AcquireSRWLockExclusive(&lock);
        if(!same){lift=kind==Carry::Raven?Lift::AtOnce():kind==Carry::Wings?Lift{}:Lift::Air();physicsOf=ph;bolting=false;}
        lift.target=found&&(!dive||there||locked);if(found)lift.goal=goal;
        lift.dive=dive&&there;if(there)lift.ground=ground;
        ReleaseSRWLockExclusive(&lock);
        lifting=kind;steered.store(Read<UP>(ph+0x98),std::memory_order_release);
        if(dive&&there){   // the script turns to a locked enemy itself
            const Time now=GetTickCount64();float fx{},fz{},rx{},rz{};const float x=goal.x-at.x,z=goal.z-at.z,l=std::sqrt(x*x+z*z);bool turn=false;
            if(!locked&&l>.5f&&now-turnedAt>=150&&undertaker_blink::Facing(p,fx,fz,rx,rz)&&(x*fx+z*fz)/l<.95f){
                turnedAt=now;turn=Turn(p,at,goal);if(turn){AcquireSRWLockExclusive(&lock);lift.turned=3;ReleaseSRWLockExclusive(&lock);}
            }
            if(first&&logs.fetch_add(1)<200)Log("JUMP_WING_DIVE|lock=%u|dist=%.2f|over=%.2f|t=%.2f|turned=%u",locked?1u:0u,l,at.y-ground,lift.t,turn?1u:0u);
        }else if(first&&logs.fetch_add(1)<200)Log("JUMP_WING_DIVE|lock=%u|none=%u|cliff=%u",locked?1u:0u,found?0u:1u,found?1u:0u);
        if(diving&&!dive&&logs.fetch_add(1)<200){const float x=lift.goal.x-at.x,z=lift.goal.z-at.z;Log("JUMP_WING_DIVE_END|t=%.2f|gone=%.2f|left=%.2f",lift.t,lift.gone,std::sqrt(x*x+z*z));}
        diving=dive;
        if(!same&&logs.fetch_add(1)<200){
            if(kind!=Carry::Wings)Log("%s|vy=%.1f|over=%.2f",Name(kind),Read<float>(ph+0x134),HeightOver(at));
            else Log("JUMP_WING|lock=%u|dist=%.2f",found?1u:0u,found?std::sqrt((goal.x-at.x)*(goal.x-at.x)+(goal.z-at.z)*(goal.z-at.z)):0.f);
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){steered.store(0);lifting=Carry::None;}
}

// The enemy that was hit: where it stands now. Dead or gone: false, the last place stays.
inline float YawTo(float x,float z) noexcept {return std::atan2(-x,-z);}
bool Turn(UP p,const Vec& at,const Vec& goal) noexcept {
    const float x=goal.x-at.x,z=goal.z-at.z;float fx{},fz{},rx{},rz{};
    if(x*x+z*z<.01f||!undertaker_blink::Abi()||!undertaker_blink::Facing(p,fx,fz,rx,rz))return false;
    __try{
        const UP control=Read<UP>(Read<UP>(p+0x60)+0xd0);if(!control||Read<U8>(control+0x68))return false;
        alignas(16) undertaker_blink::Vec rotation{},place{at.x,at.y,at.z,1};Fn<void*(__fastcall*)(void*,undertaker_blink::Vec*)>(0x3ceb20)(reinterpret_cast<void*>(p),&rotation);
        if(!undertaker_blink::Finite(rotation)||std::cos(rotation.y-YawTo(fx,fz))<.95f)return false;
        rotation.y=YawTo(x,z);alignas(16) U8 context[0x40]{};
        Fn<void*(__fastcall*)(void*,const undertaker_blink::Vec*,const undertaker_blink::Vec*,U32,U32,float,float)>(0x3c3c60)(context,&place,&rotation,1,1,undertaker_blink::LockSeconds,1.f);
        Fn<void(__fastcall*)(void*,const void*)>(0x3c1e30)(reinterpret_cast<void*>(control),context);
        return Read<U8>(control+0x6a)!=0;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool boltOn{},boltTurned{},boltAgain{};inline UP boltPrey{};inline float boltAheadX{},boltAheadZ{};   // the enemy hit within the last second; the way of the leap when there is nobody
inline void Fly(UP p,bool on,U32 way) noexcept {
    __try{
        const UP ph=on?Read<UP>(Read<UP>(p+0x1b8)+0x68):0;
        if(!ph||Read<UP>(ph+8)!=p||!Read<UP>(ph+0x98)){
            if(boltOn&&logs.fetch_add(1)<200)Log("JUMP_BOLT_END|t=%.2f|dash=%.2f|leap=%.2f",bolt.t,bolt.gone,bolt.leapt);
            boltOn=false;steered.store(0);return;
        }
        const Vec at=Read<Vec>(ph+0x70);const bool first=!boltOn;
        if(first){
            float fx{},fz{},rx{},rz{};if(!undertaker_blink::Facing(p,fx,fz,rx,rz))return;
            const float a=float(way&7u)*.78539816f,x=std::cos(a)*fx+std::sin(a)*rx,z=std::cos(a)*fz+std::sin(a)*rz,l=std::sqrt(x*x+z*z);if(!(l>.5f))return;
            AcquireSRWLockExclusive(&lock);bolt=Bolt{};bolt.dx=x/l;bolt.dz=z/l;bolt.ground=at.y;bolting=true;physicsOf=ph;ReleaseSRWLockExclusive(&lock);
            boltOn=true;boltTurned=boltAgain=false;lifting=Carry::None;
            boltPrey=GetTickCount64()-struckAt.load()<=1000?victim.load():0;
            const bool back=(way&7u)==4u;boltAheadX=back?fx:x/l;boltAheadZ=back?fz:z/l;   // out backwards: the leap goes forward again
        }
        Vec goal{};bool found=Where(boltPrey,goal)||Goal(p,at,0.f,goal);
        AcquireSRWLockShared(&lock);Bolt b=bolt;ReleaseSRWLockShared(&lock);
        if(!found&&!b.target&&b.Leaping()){const float go=Bolt::Ahead+Bolt::Stop;goal={at.x+boltAheadX*go,at.y,at.z+boltAheadZ*go,1};found=true;}
        if(found){b.goal=goal;b.target=true;}
        float ground=at.y-HeightOver(at);
        if(b.target){   // the ground where it comes down: in front of the enemy, looked for from the higher of the two
            const float x=b.goal.x-at.x,z=b.goal.z-at.z,l=std::sqrt(x*x+z*z),go=l>.01f?std::clamp(l-Bolt::Stop,0.f,(std::max)(0.f,Bolt::Far-b.leapt))/l:0.f;   // or as far as it gets
            const Vec spot{at.x+x*go,(std::max)(at.y,b.goal.y)+.5f,at.z+z*go,1};const float under=HeightOver(spot);
            ground=under<13.9f?spot.y-under:b.goal.y;
        }
        AcquireSRWLockExclusive(&lock);
        if(found){bolt.goal=goal;bolt.target=true;}
        if(bolt.t<Bolt::Arrive)bolt.ground=ground;
        b=bolt;ReleaseSRWLockExclusive(&lock);
        steered.store(Read<UP>(ph+0x98),std::memory_order_release);
        if(first&&logs.fetch_add(1)<200)Log("JUMP_BOLT|way=%u|prey=%u|target=%u|dist=%.2f",way,boltPrey?1u:0u,b.target?1u:0u,std::sqrt((b.goal.x-at.x)*(b.goal.x-at.x)+(b.goal.z-at.z)*(b.goal.z-at.z)));
        if(!boltTurned&&b.Leaping()){
            boltTurned=true;const bool ok=b.target&&Turn(p,at,b.goal);
            if(logs.fetch_add(1)<200)Log("JUMP_BOLT_LEAP|turned=%u|dash=%.2f|dist=%.2f|up=%.2f",ok?1u:0u,b.gone,std::sqrt((b.goal.x-at.x)*(b.goal.x-at.x)+(b.goal.z-at.z)*(b.goal.z-at.z)),at.y-b.ground);
        }else if(boltTurned&&!boltAgain&&b.target&&b.t>=Bolt::Again){
            float fx{},fz{},rx{},rz{};const float x=b.goal.x-at.x,z=b.goal.z-at.z;
            if(b.t>=Bolt::Arrive||!undertaker_blink::Facing(p,fx,fz,rx,rz)||!Bolt::Astray(fx,fz,x,z))boltAgain=true;   // looks at it already, or too late
            else if(Turn(p,at,b.goal)){boltAgain=true;if(logs.fetch_add(1)<200)Log("JUMP_BOLT_AGAIN|t=%.2f|dist=%.2f|off=%.0f",b.t,std::sqrt(x*x+z*z),std::acos(std::clamp((fx*x+fz*z)/std::sqrt(x*x+z*z),-1.f,1.f))*57.29578f);}
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){steered.store(0);boltOn=false;}
}

// ---- each frame
struct Runtime {bool spent{},there{true};Blow blow{};Window leap{},raven{},airA{},airB{};bool ravenGone{};Cd stele{},hook{},duch{};};
inline Runtime rt{};inline U32 session{};
inline void Reset() noexcept {
    flipPaid=0;owner=0;hitter=0;blocked=0;leapt=0;landed=0;victim=0;struckAt=0;boltPrey=0;swinging=0;swung=0;ward=false;voided=0;voidUntil=0;hero_a::swift=0;stone=0;guards=false;leapUntil=0;ravenUntil=0;steered=0;lifting=Carry::None;boltOn=false;daneSwings=false;(void)Take();rt.blow={};rt.there=true;diving=false;prey=0;
}
inline void Signal(UP p,U32 id) noexcept {sinner_native::ApplyHere(p,id);}   // this machine only; the script takes it off
inline void Burst(UP p,Time now) noexcept {
    const Blow b=rt.blow;rt.blow={};const bool known=b.placed&&now-b.time<1000;Vec at=b.at,foe{};bool live=false;
    if(known)__try{const UP e=sinner_native::Resolve(sinner_native::World(),b.handle);live=e&&Where(e,foe);}__except(EXCEPTION_EXECUTE_HANDLER){live=false;}
    if(live)at={foe.x+b.on.x,foe.y+b.on.y,foe.z+b.on.z,1};
    const bool ok=known&&EmitBurst(p,DaneThere,at);if(!ok)Signal(p,DaneWave);   // never none: in front of the player, as with a heavy attack
    Vec me{};(void)Where(p,me);if(logs.fetch_add(1)<200)Log("JUMP_DANE_BURST|known=%u|ok=%u|live=%u|touch=%u|dist=%.2f|up=%.2f|after=%llu",known?1u:0u,ok?1u:0u,live?1u:0u,b.touch?1u:0u,std::sqrt((at.x-me.x)*(at.x-me.x)+(at.z-me.z)*(at.z-me.z)),at.y-me.y,known?now-b.time:0ull);
}
inline void Frame(UP p,Time now) noexcept {
    const U32 gen=ability_roots::session.load();if(gen!=session){session=gen;rt={};Reset();}
    if(!p||!Live(p)||Read<U8>(p+0x710,255)!=0){Reset();return;}
    const U32 ids[]={Exile,Knight,Godfrey,Gargoyle,NodeHook,Stele,LeapGuard,HookPaid,KnightLift,Raven,RavenRise,Death,BoltFly,BoltDir1,BoltDir2,BoltDir4,Duchess,Dane,DaneSwing,DaneArt,BirdHold,BirdSwing,Bird,AirA,AirB,DaneThere,KnightDive};
    constexpr U32 N=sizeof ids/sizeof ids[0];U8 have[N]{};
    if(!Present(p,ids,N,have,nullptr,true)){Reset();return;}
    const bool exile=have[0]!=0,knight=have[1]!=0,godfrey=have[2]!=0,garg=have[3]!=0,hook=have[4]!=0,stele=have[5]!=0,raven=have[9]!=0,death=have[11]!=0,duch=have[16]!=0,dane=have[17]!=0,nest=have[20]!=0,bird=have[22]!=0,airA=garg&&have[23],airB=garg&&have[24];
    if(!(dane||bird||nest||duch||death||exile||knight||godfrey||garg||hook||stele||raven)){if(owner.load())Reset();return;}
    if(p!=owner.load())flipPaid=0;
    FlipFrame(p,now);
    owner=p;guards=exile;stone=garg?p:0;hitter=godfrey||hook||stele||death||duch||dane||bird||nest?p:0;
    swinging=(dane&&have[18])||(nest&&have[21])?p:0;daneSwings=dane&&have[18];hero_a::swift=dane&&have[19]?p:0;
    leapUntil=(std::max)({rt.leap.Sample(garg&&have[6],now,300),rt.airA.Sample(airA,now,300),rt.airB.Sample(airB,now,300)});ravenUntil=rt.raven.Sample(raven&&have[10],now,600);
    {const U32 id[]={RavenWard};U8 on[1]{};const bool warded=raven&&Present(p,id,1,on,nullptr,true)&&on[0];   // used up until the script has taken the row off
     if(!warded)rt.spent=false;
     if(voided.exchange(0)==p){rt.spent=true;Signal(p,SigVoid);}
     ward=warded&&!rt.spent;}
    if(blocked.exchange(0)==p&&exile)Signal(p,SigGuard);
    if(leapt.exchange(0)==p&&garg)Signal(p,SigLeap);
    const bool there=dane&&have[25];if(there&&!rt.there)Burst(p,now);rt.there=there;   // before the next hit takes the place of the one the script answers
    if(swung.exchange(0)==p){const Blow b=Take();if(b.time)rt.blow=b;Signal(p,SigSwing);}
    if(landed.exchange(0)==p){
        Signal(p,SigHit);const UP mod=skillcharge::Module(p);
        if(stele&&rt.stele.Enter(now,2000)){hero_a::Refund(mod,1.2f,0.f);if(logs.fetch_add(1)<200)Log("JUMP_STELE|counter=1.2");}
        if(duch&&rt.duch.Enter(now,2500)){hero_a::Refund(mod,1.8f,0.f);if(logs.fetch_add(1)<200)Log("JUMP_DUCHESS|restage=1.8");}
        if(hook&&have[7]&&rt.hook.Enter(now,6000)){hero_a::Refund(mod,3.f,.04f);if(logs.fetch_add(1)<200)Log("JUMP_HOOK|claw=3|gauge=4");}
    }
    const bool fly=death&&have[12],rise=now<ravenUntil.load();   // the row stays until the landing, the rise is the window's
    rt.ravenGone=rise&&(rt.ravenGone||fly);   // 死骑士's bolt out of a rise ends it for good
    if(fly||boltOn)Fly(p,fly,(have[13]?1u:0u)|(have[14]?2u:0u)|(have[15]?4u:0u));
    if(!fly)Raise(p,airA?Carry::AirA:airB?Carry::AirB:rise&&!rt.ravenGone?Carry::Raven:knight&&have[8]?Carry::Wings:Carry::None,knight&&have[26]);
}
#ifdef NATIVE_SELFTEST
inline std::array<U8,0x1d0> testRow{};
inline void __fastcall TestLookup(::ut_quake::RowRef* r,int table,int id) noexcept {r->table=table;r->id=id;r->row=id==7?reinterpret_cast<UP>(testRow.data()):0;}
inline bool TestNegate() noexcept {
    std::array<U8,0x20> module{};std::array<U8,0x2c0> hit{};const UP me=0x10010,foe=0x10020,m=reinterpret_cast<UP>(module.data()),h=reinterpret_cast<UP>(hit.data());
    const auto put=[](auto& a,std::size_t at,auto v){memcpy(a.data()+at,&v,sizeof v);};const auto kept=::ut_quake::lookup;::ut_quake::lookup=&TestLookup;
    const auto blow=[&](UP struck,UP by,int kind,int id,int table,U8 parried,std::size_t field,std::uint16_t value,bool set){
        testRow={};put(testRow,field,value);put(module,8,struck);put(hit,0x34,kind);put(hit,0x40,id);put(hit,0x44,table);put(hit,0x2b8,parried);
        voidUntil=0;voided=0;ward=set;const bool gone=Negate(m,by,h);const bool told=voided.load()==me;return gone==told&&gone!=ward.load()&&(set||!gone)?gone?1:0:!gone&&set==ward.load()?0:-1;};
    owner=me;bool ok=true;
    for(const std::size_t f:{0x50u,0x52u,0x54u,0x56u,0x188u,0x3eu,0x186u})ok=ok&&blow(me,foe,0,7,0,0,f,120,true)==1;     // any kind of damage
    ok=ok&&blow(me,foe,0,7,1,0,0x3e,100,true)==1&&blow(me,0,0,7,0,0,0x50,120,true)==1&&blow(me,foe,0,7,0,0,0x7d,1,true)==1;   // an invader's, nobody's, a hand that takes hold
    ok=ok&&blow(me,foe,0,7,0,0,0x58,50,true)==0&&blow(me,foe,0,8,0,0,0x50,120,true)==0;                                      // nothing but stamina; no such row
    ok=ok&&blow(foe,me,0,7,1,0,0x50,120,true)==0&&blow(me,me,0,7,1,0,0x50,120,true)==0;                                      // somebody else is hit; by the player's own hand
    ok=ok&&blow(me,foe,0x40,7,1,0,0x50,120,true)==0&&blow(me,foe,0,7,1,1,0x50,120,true)==0;                                  // the player's own attack is parried
    ok=ok&&blow(me,foe,0,7,0,0,0x50,120,false)==0;                                                                           // not ready
    ok=ok&&blow(me,foe,0,7,0,0,0x50,120,true)==1&&Negate(m,foe,h)&&!ward.load();                                             // the rest of the volley goes with it
    voidUntil=GetTickCount64();ok=ok&&!Negate(m,foe,h);                                                                      // and that is all
    owner=0;ward=true;voidUntil=0;ok=ok&&!Negate(m,foe,h);Reset();::ut_quake::lookup=kept;if(!ok)puts("JUMP_RAVEN_VOID_FAIL");return ok&&!ward.load();
}
inline bool TestBurst() noexcept {
    const auto near_=[](const Vec& a,float x,float y,float z){return std::fabs(a.x-x)<.01f&&std::fabs(a.y-y)<.01f&&std::fabs(a.z-z)<.01f;};
    bool ok=near_(BurstPoint({0,0,0,1},{0,0,-10,1},1.8f,.4f),0,1.2f,-9.6f);                                                                  // a man 10 m off: on his front
    ok=ok&&near_(BurstPoint({0,5,0,1},{8,0,0,1},1.8f,.4f),7.6f,1.26f,0)&&near_(BurstPoint({0,-5,0,1},{8,0,0,1},1.8f,.4f),7.6f,1.2f,0);       // from above, from below: still on him
    ok=ok&&near_(BurstPoint({0,0,0,1},{0,0,6,1},9.f,3.f),0,1.2f,3)&&near_(BurstPoint({0,3,0,1},{0,0,6,1},9.f,3.f),0,4.2f,3);                 // a giant: the leg in front, or as high as the player is
    ok=ok&&near_(BurstPoint({0,0,0,1},{0,0,2,1},9.f,5.f),0,1.2f,1)&&near_(BurstPoint({0,0,0,1},{0,0,.5f,1},9.f,5.f),0,1.2f,.5f);             // under it: never behind the player
    ok=ok&&near_(BurstPoint({0,0,0,1},{0,0,5,1},.6f,.3f),0,.42f,4.7f)&&near_(BurstPoint({0,0,0,1},{0,0,5,1},0,0),0,1.2f,5);                  // a rat; nothing known of the body
    ok=ok&&OnBody({1,1,1,1},{0,0,0,1},1.8f,.4f)&&OnBody({5,8,0,1},{0,0,0,1},9.f,3.f)&&!OnBody({8,14,0,1},{0,0,0,1},9.f,3.f)&&!OnBody({0,6,0,1},{0,0,0,1},1.8f,.4f)&&!OnBody({0,0,0,1},{300,20,-80,1},9.f,3.f)&&!OnBody({0,-4,0,1},{0,0,0,1},1.8f,.4f)&&!OnBody({NAN,0,0,1},{0,0,0,1},1.8f,.4f);
    ok=ok&&Swing(100,false)&&!Swing(DaneWave,true)&&!Swing(8974168,true)&&!Swing(9777400,true)&&Swing(9777440,true)&&Swing(9777474,true)&&!Swing(9777440,false);
    (void)Take();AcquireSRWLockExclusive(&blowLock);lastBlow.time=5;lastBlow.handle=7;ReleaseSRWLockExclusive(&blowLock);const Blow b=Take();Keep(0,0,0);const Blow lost=Take();ok=ok&&b.time==5&&b.handle==7&&lost.time&&!lost.placed&&!Take().time&&Runtime{}.there;
    if(!ok)puts("JUMP_DANE_BURST_FAIL");return ok;
}
inline bool Test() noexcept {
    {
        flipPaid=0;
        bool ok=CreditJump(1267200,1000)&&!CreditJump(1267060,1210)&&!CreditJump(1267060,1250);
        ok=ok&&CreditJump(123456,1260)&&!CreditJump(1267060,8000);
        for(int id:{318500020,318500021,318500022,318500023,318500030}){
            ok=ok&&FlipWindup(id,.1f)&&!FlipWindup(id,.76f);
            flipPaid=0;
            ok=ok&&CreditJump(1267062,9000)&&!CreditJump(1267221,9001);
        }
        ok=ok&&!FlipWindup(318500031,.1f)&&!FlipWindup(318500025,.1f)&&!FlipWindup(318500042,.1f);
        flipPaid=0;
        if(!ok)return false;
        for(int clipId:{318500060,318500061,318500062,318500063,318500070}) {
            if(!FlipWindup(clipId,.1f)||FlipWindup(clipId,.76f)||FlipWindup(318500071,.1f))return false;
            const U32 wave=1267160u+(clipId==318500061?1u:clipId==318500062?2u:0u);
            for(U32 blade=1267300u;blade<=1267321u;++blade){
                flipPaid=0;
                if(!CreditJump(blade,1000)||CreditJump(wave,clipId==318500070?8000:1210)||CreditJump(blade,8010))return false;
                flipPaid=0;
                if(!CreditJump(wave,9000)||CreditJump(blade,9001)||CreditJump(wave,9010))return false;
            }
        }
        flipPaid=0;
        puts("WY_FLIP_JUMP_PASS|22_blades|3_waves|wolf|air_landing|both_orders");
        puts("WY_14_PASS|blade_wave|wave_blade|multi_target|air_land|unrelated");
    }
    if(!TestNegate()||!TestBurst())return false;
    Window w{};if(w.Sample(false,100,300)||w.Sample(true,200,300)!=500||w.Sample(true,500,300)!=500||w.Sample(false,510,300)||w.Sample(true,900,300)!=1200)return false;
    {Window a{},b{};const auto end=[&](bool x,bool y,Time t){const Time i=a.Sample(x,t,300),j=b.Sample(y,t,300);return (std::max)(i,j);};                 // extra jump after extra jump: each its own 0.3 s
     if(end(true,false,1000)!=1300||end(true,false,1216)!=1300||end(false,true,1233)!=1533||end(false,true,1450)!=1533||end(true,false,1466)!=1766||end(false,false,1480))return false;}
    if(!RollClip(27010)||!RollClip(185027240)||RollClip(26999)||RollClip(28000)||RollClip(907571010)||RollClip(-1))return false;
    Cd c{};if(!c.Enter(1000,2000)||c.Enter(2999,2000)||!c.Enter(3000,2000))return false;
    // 黑骑士的盟誓: 0.2 s on the ground, the clip's 9 m/s, then the lift; the game's part here is gravity and the ground
    struct Flown {float top,air,left,most;};
    const auto fly=[](float dt,float pull,float speed,float ahead,bool aim,float ceiling) noexcept {
        Lift l{};l.goal={0,0,-ahead,1};l.target=aim;Vec at{0,0,0,1},v{};Flown f{};bool off=false,down=false;
        for(float t=0;t<4.f&&!down;t+=dt){
            if(!off&&t>=.2f-1e-4f){off=true;v.y=9.f;}else v.y=off?v.y-pull*dt:0.f;
            v.x=0;v.z=off?-speed:0.f;const Vec was=v;if(!l.Step(at,dt,v))v=was;
            at.y+=v.y*dt;at.z+=v.z*dt;f.most=(std::max)(f.most,v.y);
            if(at.y>ceiling)at.y=ceiling;
            f.top=(std::max)(f.top,at.y);if(off)f.air+=dt;
            if(off&&at.y<=0){at.y=0;down=true;}
        }
        f.left=at.z+ahead;return f;
    };
    const float High=Lift{}.High,Rise=Lift{}.Rise;
    for(const float dt:{1.f/30,1.f/60,1.f/144})for(const float pull:{15.f,20.f}){
        const Flown free=fly(dt,pull,7.f,0.f,false,99.f),low=fly(dt,pull,7.f,0.f,false,3.f);
        if(std::fabs(free.top-High)>.05f||free.most>12.3f||std::fabs(free.left+7.f*free.air)>.01f||std::fabs(free.air-Rise-std::sqrt(2.f*High/pull))>2.5f*dt){printf("JUMP_WING|dt=%.4f|pull=%.0f|top=%.2f|air=%.2f|most=%.1f|z=%.2f\n",dt,pull,free.top,free.air,free.most,free.left);return false;}
        if(low.top!=3.f||low.air>free.air-.35f){printf("JUMP_WING_CEILING|dt=%.4f|pull=%.0f|top=%.2f|air=%.2f|free=%.2f\n",dt,pull,low.top,low.air,free.air);return false;}
        for(const float speed:{0.f,4.3f,8.f})for(const float ahead:{.8f,3.f,7.f,30.f}){   // locked: down in front of it, or as far as the jump goes; never past it
            const Flown f=fly(dt,pull,speed,ahead,true,99.f);const float want=(std::max)((std::min)(ahead,Lift::Stop),ahead-speed*f.air);
            if(f.left<want-.05f||f.left>want+(speed>0?.45f:.05f)){printf("JUMP_WING_LOCK|dt=%.4f|pull=%.0f|speed=%.1f|ahead=%.1f|left=%.2f|want=%.2f\n",dt,pull,speed,ahead,f.left,want);return false;}
        }
    }
    {Lift l{};Vec v{3,2,1,0};if(l.Step({},.016f,v)||l.t>=0||v.x!=3||v.y!=2)return false;                                              // not off the ground yet: the game's own
     v={3,9,1,0};if(!l.Step({},.016f,v)||v.x!=3||v.z!=1||v.y<11.f)return false;                                                         // no lock: the way along stays
     if(l.Step({},0.f,v)||l.Step({},.2f,v)||l.Step({},NAN,v))return false;
     l.t=1.f;v={3,-5,1,0};if(l.Step({},.016f,v)||v.y!=-5)return false;}                                                                 // past the top: the game's own fall
    // 黑骑士's plunge: begun at any height of the jump, whatever the clip or the stick does, onto an enemy that stands or walks: down in front of it; one too far off: Far on the way to it
    for(const float dt:{1.f/30,1.f/60,1.f/144})for(const float pull:{15.f,20.f})for(const float begin:{.05f,.4f,.85f,1.1f,1.35f})for(const float ahead:{.6f,3.f,7.f,9.5f,20.f})for(const float side:{-.9f,0.f,.9f})for(const float walk:{0.f,3.f})for(const float floor_:{0.f,-2.f})for(const float stick:{0.f,4.3f}){
        Lift l{};Vec at{0,0,0,1},v{},foe{};float air=0,left=0,start=0,rest=0,high=0;bool off=false,down=false;
        for(float t=0;t<4.f&&!down;t+=dt){
            if(!off&&t>=.2f-1e-4f){off=true;v.y=9.f;}else v.y=off?v.y-pull*dt:0.f;
            v.x=off?stick:0.f;v.z=0;if(off)air+=dt;
            const bool on=off&&air>=begin;
            if(on&&!l.dive){foe={at.x+std::sin(side)*ahead,floor_,at.z-std::cos(side)*ahead,1};start=ahead;high=at.y;}
            if(on){foe.x+=walk*dt;l.dive=l.target=true;l.goal=foe;l.ground=floor_;}
            const Vec was=v;if(!l.Step(at,dt,v))v=was;
            if(on&&rest==0)rest=(std::max)(dt,l.Rest(at,v.y));
            if(on&&v.x*v.x+v.z*v.z>Lift::Fast*Lift::Fast+.1f){printf("JUMP_DIVE_FAST|%.1f,%.1f\n",v.x,v.z);return false;}
            at.x+=v.x*dt;at.y+=v.y*dt;at.z+=v.z*dt;
            if(off&&v.y<0&&at.y<=(on?floor_:0.f)){at.y=on?floor_:0.f;down=true;}
        }
        if(!l.dive)continue;   // down before it began
        left=std::sqrt((foe.x-at.x)*(foe.x-at.x)+(foe.z-at.z)*(foe.z-at.z));
        const float need=start-Lift::Stop,can=(std::min)(Lift::Far,Lift::Fast*rest);const bool near_=need+walk*(rest+.3f)<=can*.9f;
        if(near_?(start>=Lift::Stop&&walk==0?left<Lift::Stop-.1f||left>Lift::Stop+.35f:left>Lift::Stop+1.3f):l.gone>Lift::Far+.6f||(walk==0&&l.gone<(std::min)(need,can)*.75f)){
            printf("JUMP_DIVE|dt=%.4f|pull=%.0f|begin=%.2f|ahead=%.1f|side=%.1f|walk=%.0f|floor=%.0f|stick=%.1f|high=%.2f|rest=%.2f|gone=%.2f|left=%.2f\n",dt,pull,begin,ahead,side,walk,floor_,stick,high,rest,l.gone,left);return false;}
    }
    {Lift l{};l.t=1.2f;l.dive=l.target=true;l.goal={0,0,-5,1};l.fell=-6.f;l.turned=1;Vec v{0,0,0,0};if(!l.Step({0,3,0,1},.016f,v)||v.y>-6.f||v.z>=0)return false;                   // a turn on the way down does not stop the fall
     v={0,-8,0,0};if(!l.Step({0,3,0,1},.016f,v)||v.y!=-8.f)return false;}
    if(Rank({0,5,0,1},0,-1,{0,0,-6,1})<0||Rank({0,5,0,1},0,-1,{0,0,6,1})>=0||Rank({0,5,0,1},0,-1,{0,0,-11,1})>=0||Rank({0,5,0,1},0,-1,{5,0,-1,1})>=0||Rank({0,5,0,1},0,-1,{0,-6,-3,1})>=0
       ||!(Rank({0,5,0,1},0,-1,{0,0,-4,1})<Rank({0,5,0,1},0,-1,{3,0,-2.9f,1}))||Rank({0,5,0,1},0,-1,{0,0,.2f,1})<0)return false;                                              // ahead, behind, too far, beside, too deep, straight before slanting, underfoot
    // 鸦山的庇护: hit on the ground, near it or high up, rising or coming down hard: up at once, 3.5 m over that place after 0.5 s, whatever the clip pushes in between; the fall is the game's again
    // 石像鬼的觉悟's extra jump: the same, 2 m in 0.45 s
    for(const bool air:{false,true})for(const float dt:{1.f/30,1.f/60,1.f/144})for(const float pull:{15.f,20.f})for(const float start:{0.f,.1f,2.f,6.f})for(const float before:{9.f,0.f,-6.f,-20.f})for(const float ceiling:{99.f,1.5f}){
        Lift l=air?Lift::Air():Lift::AtOnce();Vec at{0,start,0,1},v{4.3f,before,0,0};float low=start,top=start,when=0,down=-1;bool pushed=false,along=true;
        for(float t=0;t<4.f&&down<0;t+=dt){
            if(!pushed&&t>=.2f-1e-4f){pushed=true;v.y=9.f;}else v.y-=pull*dt;
            const Vec was=v;if(!l.Step(at,dt,v))v=was;along=along&&v.x==4.3f&&v.z==0;
            at.y+=v.y*dt;if(at.y>start+ceiling)at.y=start+ceiling;low=(std::min)(low,t<l.Rise-.05f?at.y:low);if(at.y>top){top=at.y;when=t+dt;}
            if(t>.45f&&at.y<=0)down=t+dt;
        }
        const float want=(std::min)(l.High,ceiling);
        if(low<start||std::fabs(top-start-want)>.05f||(ceiling>9.f&&std::fabs(when-l.Rise)>dt+.01f)||!along||down<0||(ceiling<9.f&&!l.blocked)){
            printf("JUMP_LIFT|air=%d|dt=%.4f|pull=%.0f|start=%.1f|before=%.0f|ceiling=%.1f|low=%.2f|top=%.2f|when=%.2f|down=%.2f\n",int(air),dt,pull,start,before,ceiling,low,top,when,down);return false;}
    }
    // 死骑士的巡游: any way out, near or far, level or not: 5 m in 0.35 s, off the ground, then down in front of the enemy on the blow
    for(const float dt:{1.f/30,1.f/60,1.f/144})for(int k=0;k<8;++k)for(const float near_:{1.2f,2.5f,6.f,10.f,20.f})for(const float start:{0.f,.6f,2.5f,6.f})for(const float floor_:{0.f,.8f,-2.f}){
        const float a=float(k)*.78539816f;Bolt b{};b.dx=std::sin(a);b.dz=-std::cos(a);b.goal={0,floor_,-near_,1};b.target=true;b.ground=floor_;
        Vec at{0,start,0,1},push{};float dash=0,low=99,down=-1,top=0;
        for(float t=0;t<1.6f;t+=dt){
            push.y-=15.f*dt;const Vec was=push;if(!b.Step(at,dt,push))push=was;
            const bool leap=b.t>Bolt::Dash+dt;at.x+=push.x*dt;at.y+=push.y*dt;at.z+=push.z*dt;top=(std::max)(top,std::fabs(push.y));
            if(b.t<=Bolt::Dash+dt*.5f){dash=std::sqrt(at.x*at.x+at.z*at.z);low=at.y-start;}
            if(leap&&push.y<0&&at.y<=floor_+.02f){   // coming down: a higher floor is only there where the enemy stands
                    at.y=floor_;push.y=0;if(down<0)down=t+dt;}
        }
        const float ex=at.x,ez=at.z+near_,end=std::sqrt(ex*ex+ez*ez),far_=std::sqrt((5*b.dx)*(5*b.dx)+(5*b.dz+near_)*(5*b.dz+near_)),want=far_-(std::min)(Bolt::Far,(std::max)(0.f,far_-Bolt::Stop));
        if(std::fabs(dash-5.f)>.3f||low<.3f||std::fabs(down-Bolt::Arrive)>.07f||std::fabs(end-want)>.15f){printf("JUMP_BOLT|dt=%.4f|k=%d|near=%.1f|start=%.1f|floor=%.1f|dash=%.2f|low=%.2f|down=%.3f|end=%.2f|want=%.2f|top=%.1f\n",dt,k,near_,start,floor_,dash,low,down,end,want,top);return false;}
    }
    // the same with an enemy that walks off sideways at 4 m/s: still down in front of it, from a bolt back out of 8 m
    for(const float dt:{1.f/30,1.f/60,1.f/144}){
        Bolt b{};b.dz=1;b.target=true;b.goal={0,0,-8,1};Vec at{0,0,0,1},push{};
        for(float t=0;t<Bolt::Arrive;t+=dt){b.goal.x=4.f*t;push.y-=15.f*dt;const Vec was=push;if(!b.Step(at,dt,push))push=was;at.x+=push.x*dt;at.y=(std::max)(0.f,at.y+push.y*dt);at.z+=push.z*dt;}
        const float x=at.x-b.goal.x,z=at.z-b.goal.z,end=std::sqrt(x*x+z*z);if(std::fabs(end-Bolt::Stop)>.2f||std::fabs(b.gone-5.f)>.3f){printf("JUMP_BOLT_WALK|dt=%.4f|end=%.2f|dash=%.2f|leap=%.2f\n",dt,end,b.gone,b.leapt);return false;}
    }
    if(Bolt::Astray(0,-1,0,-3)||Bolt::Astray(0,-1,.2f,-3)||!Bolt::Astray(0,-1,.5f,-3)||!Bolt::Astray(0,-1,0,3)||Bolt::Astray(0,-1,.4f,0))return false;   // 4 degrees, 9 degrees, behind, too near to tell
    Bolt still{};still.t=.5f;Vec u{3,-9,1,0};if(!still.Step({0,1,0,1},.016f,u)||u.x!=0||u.z!=0)return false;                       // nobody to go to: up and down where it is
    if(still.Step({},0.f,u)||still.Step({},.2f,u)||still.Step({},NAN,u))return false;
    if(std::fabs(YawTo(0,-1))>1e-4f||std::fabs(YawTo(-1,0)-1.5707963f)>1e-4f)return false;                                          // looks along -(sin, cos)
    if(!JumpAttack(BoltPillar))return false;
    puts("JUMP_CARDS_PASS|raven_void|dane_burst|window|cooldown|wing_height|wing_ceiling|wing_lock|wing_dive|raven_rise|extra_jump|bolt_dash|bolt_leap|bolt_landing|yaw");return true;
}
#endif
} // namespace jump_cards

// Inside relic_sys. One contact has one category even if the attack carries multiple damage bonuses.
namespace morgott {
using Time=std::uint64_t;
using Point=hawk::Point;
constexpr U32 Card=8975300, Sound=41004020;
// hit's class. Classes follow the move: light, heavy, dash, roll or backstep, jump,
// guard counter, spell, weapon skill, character skill, art. Classes have no cooldown,
// each of the three weapons has its own 6 s. The rain falls once knife, hammer
// and lance have all landed within 6 s.
constexpr Time WeaponCooldown=6000, RainWindow=6000, RainCooldown=12000;
enum Kind : U8 { Light, Heavy, Spell, Weapon, Skill, Art, Dash, Evade, Jump, Counter, Invalid };
#include "OmenHeavy.inc"
struct Tags {
 bool melee{},bow{},spell{},weapon{},skill{},art{},charged{},counter{},dash{},evade{},jump{},mist{};
 void Add(U8 tag) noexcept {
    switch(tag){
    case 130:melee=true;break;
    case 105:bow=true;break;
    case 100:charged=true;break;
    case 103:counter=true;break;
    case 102:jump=true;break;
    case 127:dash=true;break;
    case 128:case 129:case 146:evade=true;break;   // roll, backstep, backstep of ERR rows
    case 126:mist=true;break;                       // dash on ERR weapon rows, mist elsewhere
    case 111:case 112:weapon=true;break;
    case 122:skill=true;break;
    case 123:art=true;break;
    }
 }
 Kind Pick() const noexcept {
    if(art)return Art;
    if(skill)return Skill;
    if(weapon)return Weapon;
    if(spell)return Spell;
    if(!melee&&!bow)return Invalid;
    if(counter)return Counter;
    if(jump)return Jump;
    if(evade)return Evade;
    if(dash||(mist&&melee))return Dash;
    return charged?Heavy:Light;
 }
};
// Judge suffixes of the heavy inputs, as GeneralAbilities::Heavy (R2, charged,
// dash and jump heavies for one and two hands). Bow judge rows follow it too.
inline bool HeavyJudge(U32 id) noexcept {
 if(std::binary_search(std::begin(HeavyIds),std::end(HeavyIds),id))return true;
 if(std::binary_search(std::begin(LightIds),std::end(LightIds),id))return false;
 const U32 s=id%1000;
 return (s>=100&&s<120)||(s>=125&&s<130)||(s>=160&&s<170)||
    (s>=300&&s<320)||(s>=325&&s<330)||(s>=360&&s<370);
}
inline bool Own(U32 a) noexcept {return a-Card<4;}
inline bool Contact(const resolve_observer_policy::Evidence& e,int damage,bool own=false) noexcept {
 return Own(e.attack)==own&&e.attack!=~0u&&e.domain==1&&e.attacker==e.ownerBefore.player&&
    resolve_observer_policy::Decide(e).eligible&&
    (e.after.hp<e.before.hp||(damage>0&&damage<=100000000));
}
inline Kind Classify(U32 id,U8 source) noexcept {
 if(!id||Own(id)||id==~0u||ut_burst::Lookup(id))return Invalid;
 Tags t{};
 const UP row=ut_quake::lookup&&ut_quake::Verified()?ut_quake::Row(ut_quake::PcTable,int(id)):0;
 if(row)for(auto off:{ut_quake::Sub1,ut_quake::Sub2,ut_quake::Sub3,ut_quake::Sub4,ut_quake::Sub5})
    t.Add(Read<U8>(row+off));
 if(t.art||t.skill||t.weapon)return t.Pick();
 t.spell=source==3||source==4||quest::SpellAttack(id)||recluse_latent::IsSpellCopyAtk(id);
 t.bow=t.bow||quest::ArrowAttack(id);
 if(!t.melee&&!t.spell&&!t.bow)t.weapon=quest::SkillAttack(id);
 const Kind k=t.Pick();
 return k==Light&&HeavyJudge(id)?Heavy:k;
}
// The holder draws a complete cast. Whole centimetres and tenths of a degree
// are also the simulation inputs, so receiving peers never need a random seed.
// blades one after another within 0.25 s, frame[] relative to the wave. Then
// single blades keep dropping with a trail of light, as c2130's 621354 does: frame[] is
// absolute there. Every third of them lands beside the target. Those are 0.2 s apart like
// the original and carry the damage; their radius covers the whole ground of the rain.
constexpr int Waves=1,PerWave=8,Fall=Waves*PerWave,Tail=36,Blades=Fall+Tail;
constexpr int WaveFrames=30,TailFirst=18,TailStep=4;
static_assert(!(Tail%3)&&TailFirst+TailStep*Tail<256);
// Distance from the target in cm: blade 0, blades 3 and 6, the five outer blades; the tail near and far.
constexpr int Band[][2]={{49,65},{89,105},{199,241},{29,91},{129,241}};
constexpr int BandOf(int i) noexcept {const int j=i%PerWave;return i>=Fall?((i-Fall)%3?4:3):!j?0:j%3?2:1;}
struct Scatter {
 std::int16_t turn{},x[Blades]{},z[Blades]{};
 U8 frame[Blades]{};
};
static_assert(sizeof(Scatter)==2+5*Blades);
struct Cast {
 Point foot{};float x{},z{};U32 slot{};bool rain{};Scatter plan{};
};
constexpr int Range[]={250,470,520};
constexpr float Radians=.001745329252f;
inline int Gap(int a,int b) noexcept {return std::abs((a-b+5400)%3600-1800);}
inline bool InBand(int angle,U32 k) noexcept {
 return k<3&&(std::abs(angle)<=Range[k]||std::abs(angle-1800)<=Range[k]);
}
inline bool Check(const Scatter& plan,U32 slot,bool rain) noexcept {
 if(slot>=6||!InBand(plan.turn,slot%3))return false;
 for(int i=0;i<Blades;++i){
    const int x=plan.x[i],z=plan.z[i],t=plan.frame[i];
    if(!rain){if(x||z||t)return false;continue;}
    if(std::abs(x)>241||std::abs(z)>241)return false;
    const int d=x*x+z*z;const auto& band=Band[BandOf(i)];
    if(d<band[0]*band[0]||d>band[1]*band[1])return false;
    // Blade j falls at frame 2j or 2j+1. A damage row lives 0.2 s; the next wave uses it 29 frames later.
    const int j=i%PerWave,first=i<Fall?2*j:TailFirst+TailStep*(i-Fall);
    if(t<first||t>first+(i<Fall&&!j?0:1))return false;
 }
 return true;
}
struct Draw {
 Rng random{};
 int last[3]{},previous[3]{},depth[3]{};
 double Unit() noexcept {return double(random.Next())/4294967296.;}
 int Angle(U32 k) noexcept {
    int a=0;
    for(int it=0;it<=12;++it){
        const bool back=it==12?last[k]<900:Unit()<.5;
        a=(back?1800:0)+int(std::round((2*Unit()-1)*Range[k]));
        if((!depth[k]||Gap(a,last[k])>=340)&&(depth[k]<2||Gap(a,previous[k])>=140))break;
    }
    previous[k]=last[k];last[k]=a;if(depth[k]<2)++depth[k];
    return a;
 }
 void Plan(Cast& c) noexcept {
    if(!random.s)random.Seed();
    auto& out=c.plan;out={};out.turn=std::int16_t(Angle(c.slot%3));
    if(!c.rain)return;
    // Keep each blade's position on the wire, never scatter again on a peer.
    const double circle=6.283185307179586,base=circle*Unit(),inner=base+circle*(.08+.04*Unit());
    for(int w=0;w<Waves;++w){
       // Every wave is turned, so no blade falls onto one that still stands.
       const double turn=double(w*(Waves>3?2:1)%Waves)/Waves,reach=210.+20.*Unit();
       for(int j=0;j<PerWave;++j){
          const int i=w*PerWave+j,b=BandOf(i);
          const double phi=(b<2?inner+circle*(j/3+turn)/3.:base+circle*(j-1-j/3+turn)/5.)+circle*(Unit()-.5)/36.;
          const double r=b<2?(b?90.:50.)+14.*Unit():reach+(Unit()-.5)*20.;
          out.frame[i]=U8(2*j+(j?random(2):0));
          out.x[i]=std::int16_t(std::round(r*std::sin(phi)));
          out.z[i]=std::int16_t(std::round(r*std::cos(phi)));
       }
    }
    const double spin=circle*Unit();
    for(int k=0;k<Tail;++k){
       const double phi=spin+k*2.39996+(Unit()-.5)*.3,r=k%3?130.+110.*Unit():30.+60.*Unit();
       out.frame[Fall+k]=U8(TailFirst+TailStep*k+random(2));
       out.x[Fall+k]=std::int16_t(std::round(r*std::sin(phi)));
       out.z[Fall+k]=std::int16_t(std::round(r*std::cos(phi)));
    }
 }
};
inline Draw draws{};
struct Cycle {
 Time cool[3]{},landed[3]{},ready{};U32 turn{};Kind last{Invalid};
 // Any change of class calls the next weapon at once if that weapon is ready. The
 // turn is a fixed rotation, so the next weapon is always the first one to recover.
 // Every hit becomes the new "previous" class, also while all three are cooling.
 bool Hit(Kind k,Time now,Cast& c) noexcept {
    if(k>=Invalid)return false;
    const Kind before=last;last=k;
    if(before==Invalid||before==k||now<cool[turn%3])return false;
    cool[turn%3]=now+WeaponCooldown;c.slot=turn;turn=(turn+1)%6;c.rain=false;
    return true;
 }
 // Knife, hammer and lance hits (weapon 0-2). Hits during the rain cooldown
 // are not counted. True when all three landed within RainWindow.
 bool Land(U32 weapon,Time now) noexcept {
    if(weapon>=3||now<ready)return false;
    landed[weapon]=now;
    Time oldest=now;
    for(auto t:landed){if(!t)return false;oldest=std::min(oldest,t);}
    if(now-oldest>RainWindow)return false;
    ready=now+RainCooldown;for(auto& t:landed)t=0;
    return true;
 }
};
struct ContactQueue {Cycle cycle{};Cast wait[6]{};U32 count{};UP player{};U32 map{};};
inline SRWLOCK lock=SRWLOCK_INIT;
inline ContactQueue q{};
inline bool Held(UP p) noexcept {
 U8 held=0;
 return p&&Present(p,&Card,1,&held,nullptr,true)&&held;
}
inline std::atomic<unsigned> traced{};
inline bool AimAt(UP p,UP victim,Cast& c) noexcept {
 Point from{};
 if(!::fate_signals::GetPosition(p,from)||!::fate_signals::GetPosition(victim,c.foot))return false;
 const float x=c.foot.x-from.x,z=c.foot.z-from.z,len=std::sqrt(x*x+z*z);
 c.x=len>.01f?x/len:0;c.z=len>.01f?z/len:1;
 return true;
}
inline void Observe(const resolve_observer_policy::Evidence& e,Time at) noexcept {
 const UP p=e.attacker;
 if(!p)return;
 const int damage=Read<int>(e.hitData+0x280);
 const U32 weapon=e.attack-Card;
 if(weapon<3){
    // The rain starts where the hit that completed the three weapons landed.
    if(!Contact(e,damage,true)||!Held(p))return;
    Cast c{};if(!AimAt(p,e.before.actor,c))return;
    c.slot=weapon;c.rain=true;
    const U32 map=ReadRewardMap();bool rain=false;
    AcquireSRWLockExclusive(&lock);
    if(q.player!=p||q.map!=map){q={};q.player=p;q.map=map;}
    if(q.count<6&&q.cycle.Land(weapon,at)){q.wait[q.count++]=c;rain=true;}
    ReleaseSRWLockExclusive(&lock);
    if(traced.fetch_add(1)<160)Log("OMEN_LAND|weapon=%u|rain=%u",weapon,unsigned(rain));
    return;
 }
 if(Own(e.attack)||!Contact(e,damage)||!Held(p))return;
 const Kind k=Classify(e.attack,Read<U8>(e.hitData+0x122));if(k==Invalid)return;
 Cast c{};if(!AimAt(p,e.before.actor,c))return;
 const U32 map=ReadRewardMap();bool fired=false;
 AcquireSRWLockExclusive(&lock);
 if(q.player!=p||q.map!=map){q={};q.player=p;q.map=map;}
 if(q.count<6&&q.cycle.Hit(k,at,c)){q.wait[q.count++]=c;fired=true;}
 ReleaseSRWLockExclusive(&lock);
 if(traced.fetch_add(1)<160)Log("OMEN_KIND|attack=%u|kind=%u|weapon=%u",e.attack,unsigned(k),unsigned(fired));
}
struct Offset {float x,z;};
constexpr Offset Tip{.38f,0.f};
constexpr U32 Windup[]={8,20,15,18};
constexpr Time RainDelayMs=1000;
constexpr U32 GroundFrames=60;
// Small copies of the c2130 sword (3.03 m at 1.0). The FXRs 41004013/17/18/16 are
// exported at the same scale. Hover origin, buried depth and speed follow from it;
// the flight speed is also initVellocity of Bullet 8975460-8975471.
constexpr float BladeSize=.38f;
constexpr U32 DropFrames=5;
constexpr float HoverHeight=2.05f+2.25f*BladeSize,GripHeight=.62f*BladeSize;
constexpr float DropSpeed=(HoverHeight-GripHeight)*60.f/float(DropFrames);
constexpr U32 RainFade=41004016;
// One blade of 621354: seen 0.1 s after the request, on the ground after 0.3 s, gone after 1.2 s.
constexpr U32 TailDrop=41004019,TailLead=18;
// Blades stand at slightly different depths, as the original +/- 0.25 m.
constexpr float Lift(U32 slot) noexcept {return .04f*float(((slot-6)*5)%8)*BladeSize;}
constexpr U32 ImpactFrames[]={26,36,32,18+DropFrames};
inline Point Place(const Cast& c,Offset v) noexcept {
 return {c.foot.x+v.x*c.z+v.z*c.x,c.foot.y,c.foot.z+v.z*c.z-v.x*c.x,1};
}
// The game-only WASAPI track in the training arena lagged visible contact
// by 0..13 s. Submit the flight and impact voices six frames early.
constexpr U32 AudioFront=6;
constexpr U32 BeginFx[]={621300,621303,621302,41004013};
struct Strike {
 Point at{};float x{},z{};Time start{};U32 kind{},slot{},phase{},lightPhase{};UP models[3]{};
 Time gatherAt{}; // Rain only. start is the individual blade clock, not the summoning clock.
 U32 wave{},tail{}; // tail: 1 only falls, 2 also sounds and hurts.
 // Each edge is consumed once even when multiple events fall within one update.
 template<class Show,class Play,class Hurt>
 bool Advance(Time now,bool mine,Show show,Play play,Hurt hurt) noexcept {
    if(tail){
        const Time ran=now<start?0:(now-start)*60;
        if(!phase&&ran>=1000u*(ImpactFrames[3]-AudioFront)){++phase;if(tail==2)play(13+(slot-6)%4);}
        if(phase==1&&ran>=1000u*ImpactFrames[3]){phase=5;if(mine&&tail==2)hurt(slot);}
        return phase==5;
    }
    const Time showAt=kind==3?gatherAt:start;
    if(now<showAt)return false;
    const U32 hit=ImpactFrames[kind],windup=Windup[kind];
    if(!phase){
        ++phase;show(BeginFx[kind]);
        if(kind<3)play(kind?1u:0u);
    }
    if(phase==1&&(kind!=3||(now-showAt)*60>=4000)){
        ++phase;if(kind==3&&slot==6&&!wave)play(11u);
    }
    if(now<start)return false;
    const Time elapsed=(now-start)*60;
    if(phase==2&&elapsed>=1000u*(windup-AudioFront)){
        ++phase;play(kind==3?12u:2+kind);
    }
    if(phase==3&&elapsed>=1000u*(hit-AudioFront)){
        ++phase;play(kind==3?13+(slot-6)%4:kind==0?5+slot/3:kind==1?8u:9u);
    }
    if(phase==4&&elapsed>=1000u*hit){
        ++phase;
        if(mine)hurt(slot);
    }
    return phase==5;
 }
};
inline Strike Build(const Cast& c,int sword,Time now) noexcept {
 const bool rain=sword>=0;
 const U32 k=rain?3u:c.slot%3;
 if(rain){
    const Offset delta{float(c.plan.x[sword])*.01f,float(c.plan.z[sword])*.01f};
    if(sword>=Fall){
       const U32 i=U32(sword-Fall);
       Strike blade{Place(c,delta),c.x,c.z,now+RainDelayMs+(U32(c.plan.frame[sword])*1000+30)/60,k,6+(i/3)%8};
       blade.gatherAt=blade.start;blade.tail=i%3?1:2;
       return blade;
    }
    const U32 j=U32(sword)%PerWave,w=U32(sword)/PerWave;
    // 621361 emits at 33 ms intervals. The eight positions of a wave remain
    // visible together before 2130064's individual falls begin.
    Strike blade{Place(c,delta),c.x,c.z,now+RainDelayMs+((w*WaveFrames+U32(c.plan.frame[sword]))*1000+30)/60,k,6+j};
    blade.gatherAt=now+w*WaveFrames*1000/60+(j*1000+15)/30;blade.wave=w;
    return blade;
 }
 const float rad=float(c.plan.turn)*Radians,sn=std::sin(rad),cs=std::cos(rad);
 Cast rotated=c;
 rotated.x=c.x*cs+c.z*sn;rotated.z=c.z*cs-c.x*sn;
 return {k==2?Place(rotated,Tip):c.foot,rotated.x,rotated.z,now,k,c.slot};
}
struct Batch {
 static constexpr U32 Room=6+Blades;
 Strike jobs[Room]{};U32 n{};
 // A rain cast is the rain alone: it follows the three weapons, never adds one.
 void Add(const Cast& c,Time now) noexcept {
    if(n+(c.rain?U32(Blades):1u)>Room)return;
    if(!c.rain)jobs[n++]=Build(c,-1,now);
    else for(int i=0;i<Blades;++i)jobs[n++]=Build(c,i,now);
 }
};
inline void Clear(Batch&) noexcept;
struct Remote {Batch batch{};Time sender{},lobby{},stamp{};U32 seq{};};
inline Batch local{};
inline Remote remote[5]{};
inline UP actor{};
inline U32 area{},seq{};
#pragma pack(push,1)
struct Msg {
 peers::Head h;U32 version,map,slot,rain;float x,y,z,dx,dz;
 float footX,footY,footZ;
 std::int16_t turn,xCm[Blades],zCm[Blades];U8 frame[Blades];
};
#pragma pack(pop)
static_assert(sizeof(Msg)<=peers::kRecvMax);
constexpr U32 Version=0x4d4f4706; // v6: eight blades, then 36 single ones
inline U32 ImpactKey(U32 k) noexcept {return k==3?13:k==2?9:k==1?8:5;}
inline Msg Encode(const Cast& c,Point p,peers::Head h,U32 map) noexcept {
 Msg m{};m.h=h;m.version=Version;m.map=map;m.slot=c.slot;m.rain=U32(c.rain);
 m.x=c.foot.x-p.x;m.y=c.foot.y-p.y;m.z=c.foot.z-p.z;m.dx=c.x;m.dz=c.z;
 m.footX=c.foot.x;m.footY=c.foot.y;m.footZ=c.foot.z;
 m.turn=c.plan.turn;
 for(int i=0;i<Blades;++i){m.xCm[i]=c.plan.x[i];m.zCm[i]=c.plan.z[i];m.frame[i]=c.plan.frame[i];}
 return m;
}
inline Scatter DecodePlan(const Msg& m) noexcept {
 Scatter a{};a.turn=m.turn;
 for(int i=0;i<Blades;++i){a.x[i]=m.xCm[i];a.z[i]=m.zCm[i];a.frame[i]=m.frame[i];}
 return a;
}
inline bool Valid(const Msg& m) noexcept {
 return m.version==Version&&m.h.seq&&m.slot<6&&m.rain<=1&&
    m.x*m.x+m.y*m.y+m.z*m.z<40000.f&&std::fabs(m.dx*m.dx+m.dz*m.dz-1.f)<.001f&&
    ::fate_signals::Valid({m.footX,m.footY,m.footZ,1})&&Check(DecodePlan(m),m.slot,m.rain!=0);
}
inline Cast Decode(const Msg& m,Point p) noexcept {
 // Use the exact cast centre despite the caster's movement in transit.
 // A different streamed map origin requires the player-relative coordinates.
 const Point raw{m.footX,m.footY,m.footZ,1},relative{p.x+m.x,p.y+m.y,p.z+m.z,1};
 return {::fate_signals::Distance2(raw,relative)<64.f?raw:relative,m.dx,m.dz,m.slot,m.rain!=0,DecodePlan(m)};
}
inline void Tell(const Cast& c,Point p) noexcept {
 const auto& room=sinner_invasion::coop::party;
 if(!room.lobby||room.count<2||room.lobby!=peers::s.lobby||!room.self)return;
 auto m=Encode(c,p,peers::Make(peers::TMorgott,room,++seq),area);
 if(Valid(m))peers::SendAll(room,&m,sizeof m);
}
// Our own character draws a teammate's cast, so GameplayFixes files it under our own effects: ask it for the teammates' column (FB-3404f6b0's
// second report). Asked once per cast; an older GameplayFixes has no answer and nothing changes.
inline bool HidePeers() noexcept {
 const HMODULE mod=GetModuleHandleW(L"NightreignGameplayFixes.dll");
 const auto fn=mod?reinterpret_cast<int(*)()>(GetProcAddress(mod,"EldenNR_TeamAbilityHiddenV1")):nullptr;
 return fn&&fn()==1;
}
inline bool Take(Time from,const U8* buf,int len,Time now) noexcept {
 if(!actor||!from||len!=int(sizeof(Msg)))return false;
 Msg m{};memcpy(&m,buf,sizeof m);
 if(!Valid(m)||m.map!=area||area!=ReadRewardMap())return false;
 Remote* pick=nullptr;
 for(auto& r:remote){
    if(r.sender==from&&r.lobby==m.h.lobby){
       if(now-r.stamp<15000&&m.h.seq<=r.seq)return false;
       pick=&r;break;
    }
    if(!r.sender||r.lobby!=m.h.lobby||now-r.stamp>=15000)pick=&r;
 }
 if(!pick)return false;
 Point p{};const UP who=hawk::FindActor(from);
 if(!who||!::fate_signals::GetPosition(who,p))return false;
 if(pick->sender!=from||pick->lobby!=m.h.lobby){Clear(pick->batch);*pick={};}
 pick->sender=from;pick->lobby=m.h.lobby;pick->seq=m.h.seq;pick->stamp=now;
 const U32 first=pick->batch.n;pick->batch.Add(Decode(m,p),now);
 if(first<pick->batch.n&&HidePeers())for(U32 i=first;i<pick->batch.n;++i)pick->batch.jobs[i].lightPhase=4;   // the picture is over, sound and timing go on
 return true;
}
inline bool Upcoming(const Batch& batch,U32 key,Time now) noexcept {
 for(U32 i=0;i<batch.n;++i){
    const auto& j=batch.jobs[i];
    if(ImpactKey(j.kind)!=key||j.tail==1)continue;
    const Time impact=j.start+(ImpactFrames[j.kind]*1000+30)/60;
    if(impact>=now&&impact-now<=100)return true;
 }
 return false;
}
// Sound-only FXRs remain independent of the replaceable weapon FXRs.
struct Voice {Point at{};Time until{};U32 key{};bool own{};};
inline Voice voices[32]{};
inline U32 voiceIndex{},knifeTone{};
inline std::atomic<unsigned> voiced{0};
inline U32 SoundId(U32 id,U32 kind,bool mine,bool group) noexcept {
 if(!mine)return kind==3?30u:17u+kind;
 if(id>=5&&id<=7)id=5+(knifeTone++%3);
 return id+(group?20u:0u);
}
inline void Play(UP p,const Strike& j,U32 id,Time now,bool mine) noexcept {
 const U32 key=id>=13?13:id>=5&&id<=7?5:id;
 if(!mine&&(id<5||id==11||id==12||Upcoming(local,key,now+AudioFront*1000/60)))return;
 for(auto& v:voices)if(v.until>now&&(!mine||v.own)&&v.key==key&&
    ((!mine&&(j.kind==3||v.own))||::fate_signals::Distance2(v.at,j.at)<16.f))return;
 voices[voiceIndex++%32]={j.at,now+(mine?110:150),key,mine};
 const bool group=sinner_invasion::coop::party.count>1;
 const U32 sound=SoundId(id,j.kind,mine,group);
 Point origin=j.at;
 if(id<=4&&(j.kind==0||j.kind==2)){
    const float side=j.kind==0?6.2f:-2.2f;
    origin.x+=j.z*side;origin.z-=j.x*side;
 }
 auto handle=hawk::Show(p,Sound+sound,origin,j.x,j.z);
 if(voiced.fetch_add(1)<60)Log("OMEN_VOICE|id=%u|ok=%u|mine=%u|party=%u",sound,unsigned(handle!=0),unsigned(mine),unsigned(group));
 hawk::Drop(handle,false);
}
// c2130 a000_003007, L_Hammer and FLVER dummy 330, relative to 35 at
// the original 2130480 shockwave. Entries are sampled transforms, no FXR animation.
struct HammerFrame {Point p;float yaw,pitch,roll;};
constexpr HammerFrame Hammer[]={
 {{1.9187358f,0.7141461f,5.4100360f,1},1.2018509f,-1.0472429f,-2.1112395f},
 {{1.9063583f,0.7418730f,5.4073300f,1},1.1772397f,-1.0651687f,-2.1334766f},
 {{1.8939809f,0.7695998f,5.4046240f,1},1.1509642f,-1.0828104f,-2.1573890f},
 {{1.8816034f,0.7973266f,5.4019180f,1},1.1228675f,-1.1001359f,-2.1831328f},
 {{1.8692259f,0.8250535f,5.3992120f,1},1.0927791f,-1.1171089f,-2.2108780f},
 {{1.9118469f,0.9582957f,5.3550131f,1},1.0374099f,-1.0920238f,-2.2249745f},
 {{1.9544680f,1.0915380f,5.3108141f,1},0.9853283f,-1.0666347f,-2.2355282f},
 {{1.9970890f,1.2247803f,5.2666152f,1},0.9360644f,-1.0410262f,-2.2429904f},
 {{2.0397100f,1.3580225f,5.2224163f,1},0.8892188f,-1.0152702f,-2.2477421f},
 {{2.0834691f,1.5146394f,5.1730439f,1},0.8417591f,-0.9810224f,-2.2454128f},
 {{2.1272282f,1.6712562f,5.1236715f,1},0.7964455f,-0.9468700f,-2.2404173f},
 {{2.1709873f,1.8278731f,5.0742991f,1},0.7528775f,-0.9128777f,-2.2331202f},
 {{2.2147464f,1.9844899f,5.0249267f,1},0.7107293f,-0.8791035f,-2.2238116f},
 {{2.2633008f,2.1322481f,4.9852378f,1},0.6816335f,-0.8348371f,-2.2110015f},
 {{2.3118552f,2.2800063f,4.9455488f,1},0.6530601f,-0.7908308f,-2.1969497f},
 {{2.3604097f,2.4277646f,4.9058598f,1},0.6248348f,-0.7471164f,-2.1817744f},
 {{2.4089641f,2.5755228f,4.8661708f,1},0.5968124f,-0.7037259f,-2.1655623f},
 {{2.5116432f,2.6854191f,4.8670384f,1},0.6217050f,-0.6065428f,-2.1474651f},
 {{2.6143223f,2.7953154f,4.8679059f,1},0.6431150f,-0.5090548f,-2.1332058f},
 {{2.7170014f,2.9052118f,4.8687734f,1},0.6619968f,-0.4113434f,-2.1218970f},
 {{2.8196805f,3.0151081f,4.8696409f,1},0.6790300f,-0.3134663f,-2.1129383f},
 {{2.9121572f,3.1959532f,4.6070494f,1},0.7107491f,-0.1778678f,-2.0889718f},
 {{3.0046340f,3.3767983f,4.3444578f,1},0.7387455f,-0.0416377f,-2.0696641f},
 {{3.0971107f,3.5576434f,4.0818662f,1},0.7642059f,0.0950555f,-2.0541117f},
 {{3.1895875f,3.7384885f,3.8192746f,1},0.7880685f,0.2320898f,-2.0417730f},
 {{3.0971815f,3.9520612f,3.1439917f,1},0.9158274f,0.5193494f,-2.2191185f},
 {{3.0047756f,4.1656340f,2.4687089f,1},1.1402894f,0.7741652f,-2.4857691f},
 {{2.9123697f,4.3792067f,1.7934260f,1},1.5346763f,0.9538936f,-2.9184545f},
 {{2.8199638f,4.5927794f,1.1181432f,1},2.0857693f,0.9843362f,2.7767638f},
 {{2.4949447f,4.2143307f,0.8314331f,1},2.3976269f,0.8985855f,2.4800280f},
 {{2.1699257f,3.8358820f,0.5447231f,1},2.6293695f,0.7693542f,2.2640073f},
 {{1.8449066f,3.4574333f,0.2580130f,1},2.7974892f,0.6141513f,2.1126061f},
 {{1.5198875f,3.0789846f,-0.0286971f,1},2.9230254f,0.4437184f,2.0052799f},
 {{1.1990388f,2.5832138f,-0.0373636f,1},3.0009686f,0.3091469f,1.9588658f},
 {{0.8781901f,2.0874431f,-0.0460302f,1},3.0699639f,0.1717797f,1.9247052f},
 {{0.5573415f,1.5916723f,-0.0546968f,1},3.1332733f,0.0325249f,1.9005473f},
 {{0.2364928f,1.0959015f,-0.0633634f,1},-3.0896545f,-0.1079452f,1.8851412f},
 {{0.2403402f,1.0740202f,-0.0703335f,1},-3.0611024f,-0.1162044f,1.9103660f},
 {{0.2441876f,1.0521389f,-0.0773037f,1},-3.0323223f,-0.1237418f,1.9358422f},
 {{0.2258180f,1.0996506f,-0.0877623f,1},-3.0187702f,-0.1421535f,1.9386730f},
 {{0.2055970f,1.1529450f,-0.0985115f,1},-3.0064442f,-0.1614918f,1.9398400f},
 {{0.1818616f,1.2128255f,-0.1060277f,1},-2.9956747f,-0.1861073f,1.9391860f},
 {{0.1574874f,1.2739036f,-0.1129559f,1},-2.9851689f,-0.2116923f,1.9384234f},
 {{0.1309200f,1.3338073f,-0.1185588f,1},-2.9756923f,-0.2319778f,1.9367798f},
 {{0.1036946f,1.3933587f,-0.1237641f,1},-2.9665274f,-0.2506869f,1.9349702f},
 {{0.0783124f,1.4285090f,-0.1258028f,1},-2.9597361f,-0.2619935f,1.9331299f},
 {{0.0537494f,1.4528145f,-0.1264341f,1},-2.9540052f,-0.2700144f,1.9312637f},
 {{0.0280662f,1.4487300f,-0.1250497f,1},-2.9494051f,-0.2674949f,1.9310519f},
 {{0.0016829f,1.4269017f,-0.1224055f,1},-2.9455243f,-0.2583808f,1.9318240f},
 {{-0.0235104f,1.3879123f,-0.1176084f,1},-2.9437186f,-0.2428608f,1.9316431f},
 {{-0.0476837f,1.3342134f,-0.1109658f,1},-2.9436651f,-0.2218519f,1.9306724f},
 {{-0.0706200f,1.2759991f,-0.1030714f,1},-2.9441455f,-0.1989491f,1.9293096f},
 {{-0.0921131f,1.2125169f,-0.0937165f,1},-2.9452293f,-0.1738352f,1.9275132f},
 {{-0.1129410f,1.1545646f,-0.0846655f,1},-2.9459938f,-0.1502522f,1.9263050f},
 {{-0.1327044f,1.1054601f,-0.0761006f,1},-2.9463071f,-0.1291210f,1.9259978f},
 {{-0.1464962f,1.0704960f,-0.0699451f,1},-2.9464616f,-0.1148456f,1.9265769f},
 {{-0.1468516f,1.0673477f,-0.0692109f,1},-2.9462710f,-0.1159954f,1.9291363f},
 {{-0.1477748f,1.0658747f,-0.0687002f,1},-2.9462119f,-0.1166112f,1.9304322f},
 {{-0.1505907f,1.0699863f,-0.0689350f,1},-2.9465982f,-0.1154479f,1.9275149f},
 {{-0.1533996f,1.0736485f,-0.0690452f,1},-2.9470021f,-0.1144539f,1.9246687f},
 {{-0.1561690f,1.0748391f,-0.0684703f,1},-2.9475208f,-0.1143962f,1.9222089f},
 {{-0.1586599f,1.0761799f,-0.0680266f,1},-2.9481395f,-0.1142674f,1.9197745f},
 {{-0.1578069f,1.0793243f,-0.0691586f,1},-2.9499589f,-0.1132995f,1.9176449f},
 {{-0.1569539f,1.0824686f,-0.0702906f,1},-2.9517759f,-0.1123277f,1.9155174f},
};
inline hawk::Pose Swing(const Strike& j,float frame) noexcept {
 const float at=std::clamp(frame,0.f,float(std::size(Hammer)-1));
 const auto i=U32(at);const float u=at-float(i);const auto& a=Hammer[i];const auto& b=Hammer[std::min(i+1,U32(std::size(Hammer)-1))];
 const auto localPos=hawk::Add(a.p,hawk::Diff(b.p,a.p),u);
 const float yaw=std::atan2(j.x,j.z);
 return {hawk::Add(j.at,hawk::Turn(localPos,yaw)),yaw+a.yaw+hawk::Short(b.yaw-a.yaw)*u,
         a.pitch+hawk::Short(b.pitch-a.pitch)*u,a.roll+hawk::Short(b.roll-a.roll)*u};
}
inline void Shoot(UP p,U32 kind,const hawk::Pose& pose,Time now) noexcept {
 if(!quest::jiahao::cam::spawnHooked.load())return;
 const auto id=jiahao_spawn::ArmLight(Read<UP>(p+8),kind,pose.pos,std::sin(pose.yaw),std::cos(pose.yaw),pose.pitch,now);
 if(id)sinner_native::ApplyHere(p,id);
}
inline void PoseFx(UP p,UP& h,U32 fx,const hawk::Pose& pose) noexcept {
 if(!h)h=hawk::Show(p,fx,pose.pos,std::sin(pose.yaw),std::cos(pose.yaw));
 if(h)hawk::Place(h,fx,pose);
}
inline void Stop(Strike& j) noexcept {for(auto& h:j.models)hawk::Drop(h,true);}
inline void Clear(Batch& b) noexcept {for(U32 i=0;i<b.n;++i)Stop(b.jobs[i]);b={};}
inline hawk::Pose Aim(const Strike& j,int blade=0) noexcept {
 const float baseYaw=std::atan2(j.x,j.z);
 if(j.kind==0){
    const auto target=hawk::Add(j.at,hawk::Turn({0,1.36f,-.17f,0},baseYaw));
    const float yaw=baseYaw-.158f*float(blade);
    const auto hit=hawk::Add(target,hawk::Turn({float(blade)*.46f,0,0,0},baseYaw));
    return {hit,yaw,-.305f+float(blade)*.092f,1.57079633f};
 }
 if(j.kind==2)return {j.at,baseYaw,-1.22173f,0};
 return {j.at,baseYaw,-1.57079633f,0};
}
inline hawk::Pose Birth(const Strike& j,int blade=0) noexcept {
 auto pose=Aim(j,blade);


 pose.pos=hawk::Add(pose.pos,pose.Rotate({0,0,1,0}),j.kind==0?-7.2f:-7.93f);
 return pose;
}
inline void Burst(UP p,U32 fx,hawk::Pose pose) noexcept {
 UP h=0;PoseFx(p,h,fx,pose);hawk::Drop(h,false);
}
// The native 0.30 s rise belongs to the formation, not eight separate launches.
// Stage 1 stays on one handle until release. The two visual Bullet rows are
// No Target. The only damage call remains in Strike::Advance on the owner's clock.
template<class Form,class Release,class Land,class Fade>
inline void RainSteps(Strike& j,Time now,Form form,Release release,Land land,Fade fade) noexcept {
 if(now<j.gatherAt)return;
 if(!j.lightPhase){j.lightPhase=1;form();}
 if(now<j.start)return;
 const Time elapsed=(now-j.start)*60;
 if(j.lightPhase==1&&elapsed>=1000u*Windup[3]){
    j.lightPhase=2;release();
 }
 if(j.lightPhase==2&&elapsed>=1000u*ImpactFrames[3]){
    j.lightPhase=3;land();
 }
 // 41004016 (621306 at BladeSize) sheds fragments 12 frames after it is requested.
 if(j.lightPhase==3&&elapsed>=1000u*(ImpactFrames[3]+GroundFrames-12)){
    j.lightPhase=5;fade();
 }
 if(j.lightPhase==5&&elapsed>=1000u*(ImpactFrames[3]+GroundFrames))j.lightPhase=4;
}
inline hawk::Pose SwordPose(const Strike& j,float height) noexcept {
 auto pose=Aim(j);pose.pos.y+=height;return pose;
}
template<class Drop>
inline void TailStart(Strike& j,Time now,Drop drop) noexcept {
 if(j.lightPhase||now<j.start||(now-j.start)*60<1000u*(ImpactFrames[3]-TailLead))return;
 j.lightPhase=4;drop();
}
inline void RainLight(UP p,Strike& j,Time now) noexcept {
 if(j.tail){TailStart(j,now,[&](){Burst(p,TailDrop,SwordPose(j,0));});return;}
 RainSteps(j,now,
    [&](){PoseFx(p,j.models[0],BeginFx[3],SwordPose(j,HoverHeight+Lift(j.slot)));},
    [&](){Stop(j);Shoot(p,5,SwordPose(j,HoverHeight+Lift(j.slot)),now);},
    [&](){Shoot(p,6,SwordPose(j,Lift(j.slot)),now);},
    [&](){Burst(p,RainFade,SwordPose(j,GripHeight+Lift(j.slot)));});
}
inline void CastLight(UP p,Strike& j,Time now) noexcept {
 if(j.lightPhase==4)return;
 if(j.kind==3){RainLight(p,j,now);return;}
 const U32 k=j.kind;
 const float f=float(now-j.start)*.06f;
 if(!j.lightPhase){
    j.lightPhase=1;
    if(k==0)for(int i=0;i<3;++i)PoseFx(p,j.models[i],621300,Birth(j,i-1));
    if(k==2){
       // 621330 nests its model at -4.25 + 2.20 along the trajectory.
       // Put 621302 at that grip before throwing so the tip does not jump back.
       auto grip=Birth(j);grip.pos=hawk::Add(grip.pos,grip.Rotate({0,0,1,0}),-2.05f);
       PoseFx(p,j.models[0],BeginFx[k],grip);
    }
 }
 if(k==1){
    const auto pose=Swing(j,f);
    if(f<63)PoseFx(p,j.models[0],621303,pose);
    if(f>=25&&f<36){
       const auto head=hawk::Add(pose.pos,pose.Rotate({-.775f,0,.0286f,0}));
       PoseFx(p,j.models[1],621315,{head,pose.yaw,pose.pitch,pose.bank});
    }
 }
 if(j.lightPhase==1&&f>=Windup[k]){
    j.lightPhase=2;
    if(k!=1){
       if(k!=2)Stop(j);
       if(k==0)for(int i=0;i<3;++i)Shoot(p,U32(i),Birth(j,i-1),now);
       else Shoot(p,4,Birth(j),now);
    }
 }
 if(k==2&&j.lightPhase==2&&f>=Windup[k]+1.5f)Stop(j);
 if(j.lightPhase==2&&f>=ImpactFrames[k]){
    j.lightPhase=3;
    if(k==0)for(int i=-1;i<=1;++i)Burst(p,621321,Aim(j,i));
    if(k==1){
       hawk::Drop(j.models[1],true);
       Shoot(p,3,{j.at,std::atan2(j.x,j.z),0,0},now);
    }
    if(k==2){
       auto end=Aim(j);
       Burst(p,621331,end);
       end.pos=hawk::Add(end.pos,end.Rotate({0,0,1,0}),-1.93f);
       PoseFx(p,j.models[0],621302,end);
    }
 }
 constexpr U32 retire[]={26,63,59};
 // The native release nodes wait 0.2 s (TAE 3007: 2.30 through 2.50).
 if(j.lightPhase==3&&k&&f>=retire[k]-12){
    j.lightPhase=5;
    if(k==1)Burst(p,621308,Swing(j,63));
    if(k==2){auto end=Aim(j);end.pos=hawk::Add(end.pos,end.Rotate({0,0,1,0}),-1.93f);Burst(p,621307,end);}
 }
 if((j.lightPhase==3||j.lightPhase==5)&&f>=retire[k]){Stop(j);j.lightPhase=4;}
}


inline void Advance(UP p,Batch& batch,Time now,bool mine) noexcept {
 U32 left=0;
 for(U32 i=0;i<batch.n;++i){
    auto& j=batch.jobs[i];
    const bool done=j.Advance(now,mine,
        [&](U32){CastLight(p,j,now);},
        [&](U32 id){Play(p,j,id,now,mine);},
        [&](U32 slot){
           if(!quest::jiahao::cam::spawnHooked.load())return;
           auto pos=j.at;
           if(j.kind==0){
               // Contact point authored in preview-v4, relative to the target's feet.
               pos.x-=.17f*j.x;pos.z-=.17f*j.z;pos.y+=1.36f;
           }
           jiahao_spawn::OmenArm(Read<UP>(p+8),slot,pos,now);
           sinner_native::ApplyHere(p,Card+1+slot);
        });
    if(now>=j.start)CastLight(p,j,now);
    if(!done||j.lightPhase!=4)batch.jobs[left++]=j;
 }
 batch.n=left;
}
inline void Frame(UP p,Time now) noexcept {
 const U32 map=ReadRewardMap();
 if(p!=actor||map!=area){
    actor=p;area=map;Clear(local);
    for(auto& r:remote){Clear(r.batch);r={};}
    for(auto& v:voices)v={};
    knifeTone=0;draws={};
 }
 const bool live=p&&::fate_signals::Alive(p)&&Held(p);
 Cast wait[6]{};U32 n=0;
 AcquireSRWLockExclusive(&lock);
 if(!live||q.player!=p||q.map!=map)q={};
 else{n=q.count;for(U32 i=0;i<n;++i)wait[i]=q.wait[i];q.count=0;}
 ReleaseSRWLockExclusive(&lock);
 if(!live)Clear(local);
 if(!p)return;
 if(n){
    Point pos{};const bool ok=::fate_signals::GetPosition(p,pos);
    for(U32 i=0;i<n;++i){draws.Plan(wait[i]);local.Add(wait[i],now);if(ok)Tell(wait[i],pos);}
 }
 Advance(p,local,now,true);
 for(auto& r:remote)if(r.sender){
    if(r.lobby!=sinner_invasion::coop::party.lobby||!sinner_invasion::coop::Member(r.sender)){Clear(r.batch);r={};continue;}
    Advance(p,r.batch,now,false);
 }
}
} // morgott

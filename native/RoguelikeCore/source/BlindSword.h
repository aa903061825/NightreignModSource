#pragma once
// Private visual actors never own attack events. Only the owner's guard counter
// emits a bullet. Release bonuses travel in the owner's final settlement.
namespace blind_sword {
namespace PC=player_clone;
namespace SN=sinner_native;
namespace R=relic_sys;
namespace P=R::peers;
namespace C=sinner_invasion::coop;
using Time=std::uint64_t;
constexpr U32 Card=8975200, Receipt=Card+6, Action=906575200;
constexpr U32 Cleanse[]={604001,604003,604005,604007,604009,604011,604013};

#include "BlindClips.generated.h"
// Three nodes: the counter, the follow, and the cleanse with tenacity after a release.
constexpr U32 Talent=8975207,FollowTalent=8975208,CleanseTalent=8975209;
// Strength + skill without Reeds plays W_ExecutorMindBaseWheel, a376_571160. Only the
// started clip proves it: 9778621 is shared with Raise and 9789008 refreshes on a timer.
// Same motion as Raise (both import a376_571103), hit 0.80-0.93 s, same attack row 600000350
// (judge 6350: BehaviorParam_PC 20063500 does not exist, the lookup falls back to 600000350).
constexpr int WheelAnim=571160;
constexpr U32 WheelLanded=933;   // clip ms, so slowed or hit-stopped swings still count
constexpr Time WheelRearm=1700;
// The skill before the blade is unsealed: a907_571025, judge 6355, hit 0.83-0.97 s. It carries
// neither 707040 nor 707052, so only the started clip proves it. Same motion as 571020.
constexpr int SealedAnim=571025;
constexpr Time SealedRearm=900;
constexpr U32 ReleaseAtk=600000350,SealedAtk=600000355;
constexpr int Blade=60700000, Dark=60710000;
constexpr float Pi=3.14159265f;
struct Signals {
    U8 perfect{},tech{},spent{},drawn{},malenia{},reeds{},nativeHand{},empowered{},peace{},first{},second{};
    U8 wheel{},sealed{},held{};U32 clip{},wheelMs{};
    U8 Route(U8 ongoing) const noexcept {
        if(malenia)return 0;
        if(reeds&&nativeHand&&empowered){
            if(second)return Follow;
            if(first)return Strength;
            if(peace)return Peace;
            return ongoing>=Peace?ongoing:0;
        }
        // The two clips belong to the native blade. Only a held Suncatcher (contexts 2 and 3) borrows them.
        if(!reeds&&wheel&&!held)return Wheel;
        if(sealed&&!held&&!tech)return Sealed;
        return tech&&(drawn||ongoing==Normal)?Normal:0;
    }
};
// One clip in the animation queue. Playing = its time moved within the last 100 ms. Time jumping back is
// another press of the same clip. Going on from where it stopped is a long hit stop, not a press.
struct ClipWatch {
    float at{-1.f};Time moved{};U32 serial{};bool playing{};
    bool Sample(bool queued,float t,Time now) noexcept {
        if(queued&&t!=at){
            if(at<0||t+.05f<at||(!playing&&t>at+.5f))++serial;
            at=t;moved=now;playing=true;
        }else if(playing&&now-moved>100)playing=false;
        return playing;
    }
};
inline ClipWatch wheelClip{},sealedClip{};
// producer across all layers, not just the last layer or the 571020 suffix.
// Preserve the old detection if the queue cannot identify the clip.
inline bool WaterfowlWindup(UP player) noexcept {
    const UP ta=sinner_invasion::TimeAct(player);
    if(!ta)return false;
    const U32 w=Read<U32>(ta+0xe8,99);
    if(w>=10)return false;
    for(U32 back=1;back<=10;++back){
        const int id=Read<int>(ta+0x20+((w+10-back)%10)*0x14,-1);
        if(id==907571020||id==376571102)return false;
        if(id==375571020||id==375591620)return true;
    }
    return false;
}
inline Signals ReadSignals(UP player,Time now) noexcept {
    // ExecutorMindDispatch(1/5/7) only. 3 and 4 are the sealed forms.
    constexpr U32 ids[]={Receipt,707040,707052,707060,1262500,9778630,9778680,9778649,9789001,9789005,9789007,9778681,9778682};
    U8 f[13]{};
    if(!R::Present(player,ids,13,f,nullptr,true))return {};
    Signals s{f[0],f[1],f[2],f[3],f[4],f[5],f[6],f[7],f[8],f[9],f[10]};
    s.held=f[11]|f[12];
    float at{};
    // The queue writes at. Read it only after the call, not in a sibling argument.
    const bool wheel=sinner_invasion::AnimQueued(player,WheelAnim,WheelAnim+1,&at);
    s.wheel=wheelClip.Sample(wheel,at,now);
    at=0;
    const bool sealedQueued=sinner_invasion::AnimQueued(player,SealedAnim,SealedAnim+1,&at);
    s.sealed=sealedClip.Sample(sealedQueued,at,now);
    if(s.tech&&!s.malenia&&WaterfowlWindup(player))s.malenia=1;
    s.clip=sealedClip.serial;
    s.wheelMs=wheelClip.at>0?U32(wheelClip.at*1000.f):0;
    return s;
}
struct Result {U8 cut{};bool purify{},tenacity{};};
// Purify comes with the swing of a real release, never with the sealed skill or a cancelled wind-up.
// 707052 is not enough: HKS also adds it when a release is interrupted (ExecutorMindConsumeRelease).
constexpr Time ReleaseSwing=500,ReleaseLeft=800;
struct Mind {
    U8 route{};
    bool done{};U8 spentRun{};
    Time ready{},wheelReady{},sealedAt{},cutAt{};
    U32 clip{};
    void Drop() noexcept {route=0;done=false;spentRun=0;}
    bool Swung(U8 move,bool left,Time now,const Signals& s) const noexcept {
        const Time age=now-cutAt;
        if(move==Wheel)return s.wheelMs>=WheelLanded;
        // a907_571020 / a376_571102: 707052 from 0.833 s, while 707040 is still held to 1.1 s.
        if(move==Normal)return spentRun&&(left?age>=ReleaseLeft:spentRun>1&&age>=ReleaseSwing);
        return move>=Peace&&move<=Follow&&age>=HitMs[move];
    }
    Result Update(Time now,const Signals& s) noexcept {
        U8 current=s.Route(route==Sealed?U8(0):route);
        if(current==Sealed){
            // Follow only: no cleansing and no tenacity. Pressing the skill again restarts the
            // same clip, which is one more follow.
            Result r{};
            if(s.clip!=clip&&(route!=Sealed||now-sealedAt>=SealedRearm)){r.cut=Sealed;sealedAt=now;}
            clip=s.clip;route=Sealed;done=false;spentRun=0;
            return r;
        }
        if(route==Sealed)Drop();
        if(current==Wheel&&route!=Wheel){
            if(now<wheelReady)current=0;
            else wheelReady=now+WheelRearm;
        }
        spentRun=s.spent?U8(spentRun<2?spentRun+1:2):U8(0);
        Result r{};
        // The tick that leaves a release still settles the one it leaves.
        if(route&&!done&&Swung(route,current!=route,now,s)){
            r.purify=done=true;
            if(now>=ready){r.tenacity=true;ready=now+15000;}
        }
        if(current&&current!=route){r.cut=current;cutAt=now;done=false;spentRun=0;}
        route=current;
        return r;
    }
};
inline std::atomic<Time> window[MoveCount-Normal]{};
inline bool Match(U8 cut,U32 id) noexcept {
    if(cut==Normal||cut==Wheel)return id==ReleaseAtk;
    if(cut==Sealed)return id==SealedAtk;
    if(cut==Peace)return id==9778646||id==9778631||id==9778632||id==9778620||id==9778633||(id>=16481000&&id<=16481002);
    return (cut==Strength||cut==Follow)&&(id==9778702||id==16481009);
}
constexpr int Echo(int base) noexcept {return base>0?int((std::int64_t(base)*7+5)/10):0;}
inline Mind mind{};
inline std::atomic<UP> listener{};
inline std::atomic<Time> struckAt{},striker{};
inline void Incoming(UP victim,UP attacker,Time now) noexcept {
    if(!victim||victim!=listener.load(std::memory_order_relaxed)||!attacker)return;
    __try {
        if(Read<UP>(attacker)!=imageBase+SN::EnemyVtable)return;
        striker=Read<Time>(attacker+8);struckAt=now;
    } __except(EXCEPTION_EXECUTE_HANDLER){}
}
inline int Sword(UP actor) noexcept {
    if(PC::AbiOk()){
        __try {
            const int w=Fn<int(__fastcall*)(UP,int)>(PC::kSourceWeaponRva)(actor,PC::kSourceTechnique);
            if(w==Blade||w==Dark)return w;
        } __except(EXCEPTION_EXECUTE_HANDLER){}
    }
    return R::Has(actor,707051u)||R::Has(actor,707040u)?Blade:Dark;
}

inline void ResetWindows() noexcept {for(auto& w:window)w.store(0);}
inline int Bonus(UP me,U32 id,int amount,Time now) noexcept {
    if(!me||listener.load()!=me||amount<1)return 0;
    U32 open=0;
    for(U8 i=Normal;i<MoveCount;++i)
        if(now<window[i-Normal].load()){
            open|=1u<<(i-Normal);
            if(!Match(i,id))continue;
            U8 active{};
            if(R::Present(me,&FollowTalent,1,&active,nullptr,true)&&active)return Echo(amount);
        }
    // A follow is running but this hit is not one of its rows: names the row if a release is missed.
    static std::atomic<unsigned> missed{};
    if(open&&id!=Card&&missed.fetch_add(1)<64)Log("BLIND_ECHO_SKIP|id=%u|hp=%d|open=%u",id,amount,open);
    return 0;
}
inline PC::Kit Kit(int sword) noexcept {
    auto k=recluse_tree::kCloneKit;
    k.tag="BLIND";k.defaultCharaInit=50700;k.rightBlade=sword;
    k.fallbackAction1=0;k.fallbackAction2=0;k.bulletSource=PC::kSourceNone;
    k.summonMistSp=8975230;k.recallMistSp=8975231;
    k.fadeFirst=8975210;k.fadeLast=8975219;k.fadeHoldMs=550;k.fadeTailMs=280;
    return k;
}
#pragma pack(push,1)
struct Message {
    P::Head h{};
    float yaw{},sideYaw{};
    U8 move{},dark{},version{4},reserved{};
};
#pragma pack(pop)
static_assert(sizeof(Message)==40);
inline bool Valid(const Message& m) noexcept {
    return m.h.type==22&&m.h.seq&&m.move<MoveCount&&m.dark<2&&m.version==4&&(m.reserved==0||(m.reserved==1&&!m.move))&&
        std::isfinite(m.yaw)&&std::isfinite(m.sideYaw)&&std::fabs(m.yaw)<=6.3f&&std::fabs(m.sideYaw)<=6.3f;
}
// Keep the compact deck index local. Version 4 transmits stable public numbers.
// On older v3 senders the index was the action slot. Reject the three retired
// slots before looking at the new clips, also before peer sequence accounting.
inline Message ToWire(Message m) noexcept {
    if(!m.reserved)m.move=m.move<MoveCount?WireNumber[m.move]:U8(255);
    return m;
}
inline bool FromWire(Message& m) noexcept {
    if(m.version!=3&&m.version!=4)return false;
    if(m.reserved){
        if(m.reserved!=1||m.move!=0)return false;
    }else{
        const U8 key=m.move;
        if(m.version==3&&(key>=16||key==1||key==3||key==6))return false;
        m.move=255;
        for(U8 i=0;i<MoveCount;++i){
            if(key==(m.version==3?ClipSlot[i]:WireNumber[i])){m.move=i;break;}
        }
    }
    m.version=4;
    return Valid(m);
}
inline PC::Script Motion(U8 i) noexcept {
    PC::Script sc{};
    if(i>=MoveCount)return sc;
    sc.action=Action+ClipSlot[i];
    if(i<Normal){
        sc.stepN=1;
        sc.steps[0]={static_cast<std::uint16_t>(HitMs[i]),PC::kStepBullet,-1,Card,1.35f,0};
    }
    sc.fadeAtMs=static_cast<std::uint16_t>(HitMs[i]+280u);
    return sc;
}
// The echo's release clips carry almost no root motion: the player's own dash is up to 3 m, and TAE 760 stretches it toward
// the target, so it cannot be baked. The echo takes the route he really took instead, as late as its clip runs behind his
// (encode.py: clip time = (echo time - 0.18) * rate). Kept relative to his placement point, which moves with the origin.
inline constexpr Time EchoLateMs=180;
inline constexpr float EchoRate[]={1.f,.9f,1.05f,1.05f,1.f,1.f};
static_assert(std::size(EchoRate)==MoveCount-Normal);
inline float Wrap(float a) noexcept {return std::remainder(a,2*Pi);}
struct Route {
    struct Pose {Time at{};float x{},y{},z{},yaw{};};
    static constexpr U32 Count=96;
    Pose ring[Count]{};U32 n{};Time begin{},end{},moved{};bool open{},seen{};float clip{-1.f},yaw0{};
    const Pose& Newest() const noexcept {return ring[(n-1)%Count];}
    void Begin(Time t,const SN::Position& p,float yaw) noexcept {*this={};ring[0]={t,p.x,p.y,p.z,yaw};n=1;begin=moved=t;yaw0=yaw;open=true;}
    void Close(Time t) noexcept {if(open){open=false;end=t;}}
    // `queued`/`at`: any release clip (571000..571199) in his animation queue. Once it was seen and is gone, or stands still
    // for longer than a hit stop, he is doing something else (dodge, stagger): the route ends where the clip last moved.
    void Push(Time t,const SN::Position& p,float yaw,bool queued,float at,Time limit) noexcept {
        if(!open)return;
        if(queued&&at!=clip){clip=at;moved=t;seen=true;}
        if(seen&&(!queued||t-moved>300)){Close(moved);return;}
        if(t-begin>limit){Close(t);return;}
        const auto& last=Newest();
        if(t<last.at+8)return;
        const float dx=p.x-last.x,dy=p.y-last.y,dz=p.z-last.z;
        if(dx*dx+dy*dy+dz*dz>16.f){Close(last.at);return;}   // a warp, not a step
        ring[n++%Count]={t,p.x,p.y,p.z,yaw};
    }
    Pose At(Time t) const noexcept {
        if(!n)return {};
        if(!open&&t>end)t=end;
        const U32 have=n<Count?n:Count;
        Pose b=Newest();
        for(U32 i=1;i<=have;++i){
            const Pose& a=ring[(n-i)%Count];
            if(a.at<=t){
                if(b.at<=a.at)return a;
                const float u=float(t-a.at)/float(b.at-a.at);
                return {t,a.x+(b.x-a.x)*u,a.y+(b.y-a.y)*u,a.z+(b.z-a.z)*u,a.yaw+Wrap(b.yaw-a.yaw)*u};
            }
            b=a;
        }
        return b;   // older than the ring: its oldest pose
    }
};
struct Cast {
    PC::Slot slot{};
    Message msg{};
    PC::Script motion{};
    UP source{};Time steam{},sourceHandle{},warmUntil{};bool mine{};
    U32 alpha{};float slide{};
    SN::Position start{},finish{};
    Route route{};Time acted{};float lift{};bool lifted{},told{};U32 placed{},refused{};
    UP Owner() const noexcept {return mine&&msg.move<Normal?source:0;}
};
// Draw every current counter once. Reject same-source adjacency across rounds too.
struct Deck {
    static constexpr U8 Count=U8(std::size(Dealt));
    U8 order[Count]{},next{Count},last{255};
    U8 Draw(U32 seed) noexcept {
        if(next==Count){
            for(U8 i=0;i<Count;++i)order[i]=Dealt[i];
            for(int pass=0;pass<96;++pass){
                for(int i=Count-1;i>0;--i){
                    seed=seed*1664525u+1013904223u;
                    std::swap(order[i],order[(seed>>8)%U32(i+1)]);
                }
                bool ok=true;U8 prev=last;
                for(U8 k:order){if(prev<Normal&&Source[k]==Source[prev])ok=false;prev=k;}
                if(ok)break;
                if(pass==95)for(U8 i=0;i<Count;++i)order[i]=Dealt[(i+(last==Dealt[0]?1:0))%Count];
            }
            next=0;
        }
        last=order[next++];return last;
    }
};
inline Deck deck{};
inline Cast casts[24]{};
inline U32 seq{};
struct Seen { Time steam{},lobby{}; U32 last{}; };
inline Seen seen[6]{};
inline bool Fresh(Seen& s,Time from,const Message& msg) noexcept {
    if(s.steam==from&&s.lobby==msg.h.lobby&&s.last>=msg.h.seq)return false;
    s={from,msg.h.lobby,msg.h.seq};return true;
}
struct Pending {Time from{};Message msg{};};
inline Pending inbox[24]{};
inline U32 received{};
inline bool Take(Time from,const U8* bytes,int n) noexcept {
    if(n!=sizeof(Message)||!from||received>=24)return false;
    Message m{};memcpy(&m,bytes,sizeof m);
    if(!FromWire(m)||m.h.self!=from)return false;
    // RelicPeers already checked the sender, room and membership.
    Seen* freeSlot=nullptr;
    for(auto& s:seen){
        if(s.steam==from){freeSlot=&s;break;}
        if(!s.steam||!C::Member(s.steam))freeSlot=&s;
    }
    if(!freeSlot||!Fresh(*freeSlot,from,m))return true;
    inbox[received++]={from,m};return true;
}
inline U32 Map() noexcept {
    const auto& scene=recluse_tree::g_scene;
    const auto& invasion=sinner_invasion::state;
    const auto tile=recluse_tree::g_st.lastFieldTile;
    return sinner_invasion::MakeMap(scene.map,tile?tile:invasion.fieldTile);
}

// Two preloaded local actors allow a second deflection during the first fade.
inline constexpr int Reserves=2;
inline Time announceAt{};
inline bool Reserve(const Cast& f,Time now) noexcept {
    return f.mine?(&f==casts||&f==casts+1):now<f.warmUntil;
}
inline Cast* Free(Time who) noexcept {
    Cast* unused=nullptr;
    const int start=who?4:0,stop=who?24:4;
    for(int j=start;j<stop;++j){
        auto& f=casts[j];
        if(f.slot.phase==PC::Phase::Parked&&f.steam==who)return &f;
        if(f.slot.phase==PC::Phase::None){
            if(who&&f.steam==who)return &f;
            if(!unused&&!f.steam)unused=&f;
        }
    }
    return unused;
}
inline SN::Position Beside(SN::Position p,float yaw) noexcept {
    p.x+=.89f*std::cos(yaw)+.33f*std::sin(yaw);
    p.z+=.33f*std::cos(yaw)-.89f*std::sin(yaw);return p;
}
inline void Aim(UP owner,bool counter,Time now,Message& m) noexcept {
    __try {
        auto at=SN::CurrentPoint(owner);
        auto& yaw=m.yaw;
        m.sideYaw=yaw=SN::Yaw(owner);
        const auto id=striker.load();
        if(counter&&id&&now-struckAt.load()<=500){
            const UP a=SN::Resolve(SN::World(),id);
            if(a&&Read<UP>(a)==imageBase+SN::EnemyVtable&&Read<Time>(a+8)==id){
                auto target=SN::CurrentPoint(a);
                if(PC::FacePoint(at,target,yaw)){
                    m.sideYaw=yaw;PC::FacePoint(Beside(at,m.sideYaw),target,yaw);return;
                }
            }
        }
        if(PC::FaceLockedEnemy(at,yaw)){
            m.sideYaw=yaw;PC::FaceLockedEnemy(Beside(at,m.sideYaw),yaw);
        }
    } __except(EXCEPTION_EXECUTE_HANDLER){}
}
inline float Facing(float d,U8 move) noexcept {return d+Pi+(move<Normal?AimBias[move]:move==Peace?-.265f:0.f);}
inline bool Relative(UP who,SN::Position& p) noexcept;
inline bool Start(UP src,Time who,const Message& m,Time now) noexcept {
    if(!src||!Valid(m)||!PC::AbiOk())return false;
    auto* f=Free(who);
    if(!f){Log("BLIND_BUSY|peer=%llx",who);return false;}
    auto at=SN::CurrentPoint(src);
    if(!SN::Finite(at))return false;
    f->source=src;f->sourceHandle=Read<Time>(src+8);f->steam=who;f->mine=!who;f->msg=m;f->motion=Motion(m.move);
    f->start=at;f->finish=Beside(at,m.sideYaw);f->alpha=0;f->slide=0;
    f->route={};f->acted=0;f->lift=0;f->lifted=f->told=false;f->placed=f->refused=0;
    if(m.move>=Normal){
        const Time t=R::hawk::Clock();SN::Position rel{};
        for(auto& o:casts)if(&o!=f&&o.source==src)o.route.Close(t);   // his next release is not the last one's way
        if(Relative(src,rel))f->route.Begin(t,rel,SN::Yaw(src));
    }
    auto k=Kit(m.dark?Dark:Blade);
    k.fadeTailMs=static_cast<std::uint16_t>(HitMs[m.move]+280);
    const bool shown=PC::Cast(k,f->slot,SN::World(),src,who,f->Owner(),&f->motion,at,Facing(m.yaw,m.move),Reserve(*f,now),Map(),now);
    Log("BLIND_CAST|peer=%llx|seq=%u|action=%u|sword=%d|shown=%u|mine=%u",who,m.h.seq,f->motion.action,k.rightBlade,U32(shown),U32(f->mine));
    return shown||f->slot.phase==PC::Phase::Orphan;
}
inline void Launch(UP actor,U8 move,Time now) noexcept {
    const auto& room=C::party;
    Message m{};m.h=P::Make(P::TBlindSword,room,++seq);
    m.move=move;m.dark=Sword(actor)==Dark?1:0;
    Aim(actor,move<Normal,now,m);
    Start(actor,0,m,now);
    m=ToWire(m);
    if(room.count>=2&&room.self&&room.lobby&&room.lobby==P::s.lobby)P::SendAll(room,&m,sizeof m);
}
// Channel 22 warm messages never schedule a swing or a damage step. Expire
// independently of the current attack if the sender leaves or changes build.
inline void Announce(UP actor,Time now) noexcept {
    const auto& room=C::party;
    if(now<announceAt||room.count<2||!room.self||!room.lobby||room.lobby!=P::s.lobby)return;
    Message m{};m.h=P::Make(P::TBlindSword,room,++seq);m.reserved=1;
    m.dark=Sword(actor)==Dark?1:0;
    P::SendAll(room,&m,sizeof m);announceAt=now+3500u;
}
inline void WarmPeer(UP actor,const Pending& req,Time now) noexcept {
    Cast* target=nullptr;
    for(int j=4;j<24;++j){
        auto& f=casts[j];
        if(f.steam==req.from&&f.warmUntil){target=&f;break;}
        if(!target&&!f.steam&&f.slot.phase==PC::Phase::None)target=&f;
    }
    if(!target)return;
    auto& f=*target;f.warmUntil=now+10500;
    if(f.slot.phase!=PC::Phase::None&&f.slot.phase!=PC::Phase::Parked)return;
    f.steam=req.from;f.source=actor;f.sourceHandle=Read<Time>(actor+8);f.msg=req.msg;
    f.slot.ownerSteam=req.from;
}
inline void Remote(Time now) noexcept {
    if(!received)return;
    const U32 n=received;received=0;
    if(!SN::RosterAbi())return;
    UP mates[6]{};const U32 len=SN::Teammates(SN::World(),mates,6);
    for(U32 j=0;j<n;++j){
        const auto& r=inbox[j];
        if(r.msg.h.lobby!=C::party.lobby||!C::Member(r.from)||r.from==C::party.self)continue;
        for(U32 i=0;i<len;++i){
            const UP actor=mates[i];
            if(actor&&SN::SteamOf(actor)==r.from&&Read<U8>(Read<UP>(actor+0x5A0)+0xC7)==8){
                if(r.msg.reserved)WarmPeer(actor,r,now);
                else Start(actor,r.from,r.msg,now);
                break;
            }
        }
    }
}
inline recluse_tree::CloneScene previous{};
inline void Watch() noexcept {
    const auto& scene=recluse_tree::g_scene;
    const bool changed=scene.Changed(previous);
    if(changed){
        listener=0;striker=0;received=0;announceAt=0;ResetWindows();mind.Drop();
        if(scene.player!=previous.player||scene.world!=previous.world||scene.hero!=previous.hero||
           (scene.map==lottery::kHubMap)!=(previous.map==lottery::kHubMap))mind={};
    }
    previous=scene;
    for(auto& f:casts){
        if(!changed&&f.slot.phase!=PC::Phase::Retiring)continue;
        if(PC::Destroy(Kit(Blade),f.slot,scene.world,"scene"))f={};
    }
}
inline void Recover(UP actor,bool grant) noexcept {
    for(auto id:Cleanse)R::Apply(actor,id,"blind_clean",true);
    if(!grant)return;
    // The native buff is category 10. Replace the previous grant instead of stacking it.
    for(auto id:{707070u,707071u})if(R::Has(actor,id))R::Remove(actor,id,"blind_refresh",true);
    // The alternative passive removes the 1.5 s start row in HKS. Give the
    // native sustained row directly there, leaving the tree's passive untouched.
    R::Apply(actor,R::Has(actor,1262502)?707071u:707070u,"blind_tenacity",true);
}

inline float Curve(float u) noexcept {
    u=u<0?0:u>1?1:u;return u*u*(3-2*u);
}
inline float Split(U8 move,float ms) noexcept {return Curve(move<Normal?ms*60.f/12000.f:ms/340.f);}
inline float Opacity(U8 move,float ms) noexcept {return Curve(move<Normal?ms*60.f/10000.f:ms/320.f);}
inline Time FollowTime(U8 move,Time age) noexcept {return age<=EchoLateMs?0:Time(float(age-EchoLateMs)*EchoRate[move-Normal]);}
// Where the echo of a release stands `age` ms into its clip, relative to the player's placement point. Without a target it
// also turns as he turned, and stays at his side.
struct Stand {SN::Position at{};float turn{};};
inline Stand Where(const Cast& f,Time age) noexcept {
    const auto pose=f.route.At(f.route.begin+FollowTime(f.msg.move,age));
    Stand s{};s.turn=f.msg.yaw==f.msg.sideYaw?Wrap(pose.yaw-f.route.yaw0):0.f;
    const float u=Split(f.msg.move,float(age));
    const auto side=Beside(SN::Position{},f.msg.sideYaw+s.turn);
    s.at={pose.x+u*side.x,pose.y,pose.z+u*side.z,1.f};return s;
}
inline bool Relative(UP who,SN::Position& p) noexcept {
    const auto at=SN::CurrentPoint(who),home=SN::Placement(who);
    if(!SN::Finite(at)||!SN::Finite(home))return false;
    p={at.x-home.x,at.y-home.y,at.z-home.z,1.f};return true;
}
// Every frame, also the ones the 15.6 ms tick gate skips.
inline void TakeRoute(Cast& f,UP world,Time t) noexcept {
    auto& s=f.slot;auto& r=f.route;
    if(f.msg.move<Normal||!r.n||!s.actor||s.world!=world)return;
    __try {
        if(SN::Resolve(world,f.sourceHandle)!=f.source){r.Close(t);return;}
        if(r.open){
            SN::Position p{};float at{};
            const bool queued=sinner_invasion::AnimQueued(f.source,571000,571200,&at);
            if(Relative(f.source,p))r.Push(t,p,SN::Yaw(f.source),queued,at,HitMs[f.msg.move]+100u);
        }
        if(!s.actAtMs||!s.actionConfirmed||(s.phase!=PC::Phase::Casting&&s.phase!=PC::Phase::Fading))return;
        if(!f.acted)f.acted=t;
        // The last requests are out before the actor is parked: the next cast places it with a plain warp.
        if(s.phase==PC::Phase::Fading&&GetTickCount64()-s.phaseAtMs>=480){
            if(!f.told){
                f.told=true;static std::atomic<unsigned> lines{};
                const auto a=r.At(r.begin),b=r.At(t);
                if(lines.fetch_add(1)<96)Log("BLIND_FOLLOW|peer=%llx|move=%u|ms=%llu|poses=%u|clip=%u|route_ms=%llu|went=%.2f,%.2f,%.2f|placed=%u|refused=%u|lift=%.2f",
                    f.steam,U32(f.msg.move),t-f.acted,r.n,U32(r.seen),(r.open?t:r.end)-r.begin,double(b.x-a.x),double(b.y-a.y),double(b.z-a.z),f.placed,f.refused,double(f.lift));
            }
            return;
        }
        const auto home=SN::Placement(f.source);
        const auto actor=SN::ReadActor(s.world,s.actor);
        if(!SN::Finite(home)||!actor.valid||actor.identity.handle!=s.handle)return;
        const Time age=t-f.acted;
        const auto w=Where(f,age);
        SN::Position p{home.x+w.at.x,home.y+w.at.y,home.z+w.at.z,1.f};
        const bool beside=age>=340;
        if(!beside)p.y=actor.point.y;   // while it steps aside the ground carries it
        else {
            if(!f.lifted){f.lifted=true;f.lift=std::clamp(actor.point.y-p.y,-.7f,.7f);}
            p.y+=f.lift;
        }
        if(!SN::Finite(p))return;
        if(SN::WarpTo(actor.identity,p,SN::Position{0.f,Wrap(s.castYaw+w.turn),0.f,0.f},beside)){SN::Place(s.actor,p);++f.placed;}
        else ++f.refused;
    } __except(EXCEPTION_EXECUTE_HANDLER){r.Close(t);}
}
inline void Animate(Cast& f,Time now) noexcept {
    auto& s=f.slot;
    if(!s.actor||!s.actAtMs||!s.actionConfirmed||now<s.actAtMs||
        (s.phase!=PC::Phase::Casting&&s.phase!=PC::Phase::Fading))return;
    auto age=now-s.actAtMs;
    // The initial lateral movement is relative to the owner's orientation, the
    // authored forward root after it is relative to the enemy. Add only the delta.
    const float u=Split(f.msg.move,float(age));
    if(f.slide<u&&!f.route.n){   // releases: TakeRoute
        auto p=SN::CurrentPoint(s.actor);
        p.x+=(u-f.slide)*(f.finish.x-f.start.x);p.z+=(u-f.slide)*(f.finish.z-f.start.z);
        if(SN::Finite(p)){
            const auto r=SN::ReadActor(s.world,s.actor);
            if(r.valid&&r.identity.handle==s.handle){
                // Busy on every second frame: the step stays open until a request gets in.
                if(SN::WarpTo(r.identity,p,SN::Position{0.f,s.castYaw,0.f,0.f})){SN::Place(s.actor,p);f.slide=u;}
            }
        }
    }
    const float opacity=s.phase==PC::Phase::Fading?1.f-Curve(float(now-s.phaseAtMs)/550.f):Opacity(f.msg.move,float(age));
    const U32 next=opacity>=.95f?0u:8975210u+U32(opacity*10.f+.5f);
    __try {
        if(f.alpha&&f.alpha!=next)SN::RemoveEffect(s.actor,f.alpha);
        if(next&&!SN::HasEffect(s.actor,next))SN::ApplyHere(s.actor,next);
        f.alpha=next;
    } __except(EXCEPTION_EXECUTE_HANDLER){}
}
inline void Tick(UP player,Time now) noexcept {
    const auto& scene=recluse_tree::g_scene;
    constexpr U32 nodes[]={Talent,FollowTalent,CleanseTalent};
    U8 on[3]{};
    const bool held=scene.hero==7&&player&&player==scene.player&&R::Present(player,nodes,3,on,nullptr,true)&&(on[0]||on[1]||on[2]);
    const bool counter=held&&on[0],follow=held&&on[1],cleanse=held&&on[2],shadow=counter||follow;
    int hp=0,maxHp=0;
    const bool alive=held&&scene.Open()&&recluse_tree::ReadHp(player,hp,maxHp)&&hp>0;
    if(!alive){
        listener=0;striker=0;announceAt=0;ResetWindows();mind.Drop();
    }
    if(!alive||!shadow){
        for(auto& f:casts)if(f.mine&&PC::Destroy(Kit(Blade),f.slot,scene.world,"inactive"))f={};
    }
    if(!scene.Open()){received=0;return;}
    if(alive){
        listener=player;
        if(shadow)Announce(player,now);
        for(int slotIndex=0;shadow&&slotIndex<Reserves;++slotIndex){
        auto& warm=casts[slotIndex];
        if(warm.slot.phase==PC::Phase::None){
            warm.mine=true;warm.source=player;warm.msg.dark=Sword(player)==Dark?1:0;
            PC::Tick(Kit(warm.msg.dark?Dark:Blade),warm.slot,scene.world,player,true,Map(),now);
        }
        if(warm.slot.phase==PC::Phase::Parked)warm.msg.dark=Sword(player)==Dark?1:0;
        }
        const auto sig=ReadSignals(player,now);
        const auto result=mind.Update(now,sig);
        // A skill clip that started: names the gate if its follow is ever missing.
        static U32 begun[2]{},lines{};
        if((begun[0]!=wheelClip.serial||begun[1]!=sealedClip.serial)&&lines++<64)
            Log("BLIND_CLIP|wheel=%u|sealed=%u|cut=%u|held=%u|native=%u|drawn=%u|tech=%u|reeds=%u|malenia=%u",wheelClip.serial,sealedClip.serial,
                U32(result.cut),U32(sig.held),U32(sig.nativeHand),U32(sig.drawn),U32(sig.tech),U32(sig.reeds),U32(sig.malenia));
        begun[0]=wheelClip.serial;begun[1]=sealedClip.serial;
        if(result.cut&&follow){
            window[result.cut-Normal]=now+((result.cut==Normal||result.cut==Wheel||result.cut==Sealed)?1500u:result.cut==Peace?2950u:result.cut==Strength?2370u:2110u);
            Launch(player,result.cut,now);
        }
        if(sig.perfect){
            R::Remove(player,Receipt,"blind_receipt",true);
            if(counter)Launch(player,deck.Draw(U32(now)^(seq*0x9e3779b9u)),now);
        }
        if(result.purify&&cleanse)Recover(player,result.tenacity);
        if(sig.perfect||result.cut||result.purify)
            Log("BLIND_STEP|guard=%u|cut=%u|clean=%u|tenacity=%u|nodes=%u",U32(sig.perfect),U32(result.cut),U32(result.purify),U32(result.tenacity),U32(on[0]|on[1]<<1|on[2]<<2));
    }
    Remote(now);
    for(auto& f:casts){
        auto& s=f.slot;
        if(s.phase==PC::Phase::Retiring)continue;
        if(s.phase==PC::Phase::None){
            if(f.mine||!f.steam)continue;
            if(now>=f.warmUntil){f={};continue;}
        }
        auto k=Kit(f.msg.dark?Dark:Blade);
        if(f.msg.move>=Normal)k.fadeTailMs=f.motion.fadeAtMs;
        if(!f.mine&&(!C::Member(f.steam)||C::party.lobby!=f.msg.h.lobby||!f.source||SN::Resolve(scene.world,f.sourceHandle)!=f.source||SN::SteamOf(f.source)!=f.steam)){
            if(PC::Destroy(k,s,scene.world,"left"))f={};
            continue;
        }
        k.swordTargetYaw=f.msg.yaw;
        // Finish the split before RunSteps, even if one update crosses both
        // frame 12 and the impact frame. Never move a stale or recycled actor.
        if(f.msg.move<Normal&&s.phase==PC::Phase::Casting&&s.actionConfirmed&&s.actor&&
           s.world==scene.world&&SN::Resolve(scene.world,s.handle)==s.actor)Animate(f,now);
        PC::Tick(k,s,scene.world,f.source,Reserve(f,now),Map(),now);
        TakeRoute(f,scene.world,R::hawk::Clock());
        Animate(f,now);
        if(s.phase==PC::Phase::None&&!Reserve(f,now))f={};
    }
}
// Frames the tick gate skips (above 64 fps): the echoes of a release still move on every frame.
inline void Between(UP player) noexcept {
    const auto& scene=recluse_tree::g_scene;
    if(!player||player!=scene.player||!scene.world||scene.world!=SN::World()||!scene.Open())return;
    const Time t=R::hawk::Clock();
    for(auto& f:casts)if(f.route.n&&f.slot.actor&&SN::Resolve(scene.world,f.slot.handle)==f.slot.actor)TakeRoute(f,scene.world,t);
}
} // namespace blind_sword

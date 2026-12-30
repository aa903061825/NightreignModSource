// Included inside relic_sys after RelicPeers. Skill submission is handled in c0000.hks.
// The attack belongs solely to the local player. The message has no attack or effect IDs.
namespace hawk {
using Point = ::fate_signals::Position;
using Time = std::uint64_t;
constexpr U32 Card=8972270, Window=8972273, Strike=8972274, Bird=41000270;
struct Dive { Point at{}; float dx{},dz{},floor{}; };
struct Snap { Point p{},foot{}; float height{},radius{},offset{}; bool valid{}; };
inline bool Active(UP p) noexcept {
    const U32 ids[]={Card,Window};U8 on[2]{};
    return p && Present(p,ids,2,on,nullptr,true) && on[0] && on[1];
}
inline Snap Capture(UP actor,UP target,bool invader=false) noexcept {
    Snap s{};
    if(!actor || actor!=LocalPlayer() || !target || !Active(actor))return s;
    if(!::fate_signals::GetPosition(actor,s.p)||!::fate_signals::GetPosition(target,s.foot))return s;
    // PlayerIns uses the humanoid defaults in Aim. Do not call the enemy virtual on it.
    if(invader){s.valid=true;return s;}
    // Same NpcParam reference as eng::StrongKind. Sample before the lethal settlement.
    __try {
        const UP fn=Read<UP>(Read<UP>(target)+0x1A0);
        const UP row=fn?Read<UP>(reinterpret_cast<UP(__fastcall*)(UP)>(fn)(target)):0;
        if(row){s.height=Read<float>(row+0x14);s.radius=Read<float>(row+0x18);s.offset=Read<float>(row+0x20);}
    } __except(EXCEPTION_EXECUTE_HANDLER) {return {};}
    s.valid=true;return s;
}
inline Dive Aim(Snap s) noexcept {
    if(!(s.height>0.f&&s.height<=100.f))s.height=1.8f;
    if(!(s.radius>0.f&&s.radius<40.f))s.radius=.4f;
    if(!(std::fabs(s.offset)<15.f))s.offset=0.f;
    const float x=s.foot.x-s.p.x,z=s.foot.z-s.p.z,d=std::sqrt(x*x+z*z);
    const float fx=d>.01f?x/d:0.f,fz=d>.01f?z/d:1.f;
    const float edge=std::min(d*.7f,std::max(0.f,s.radius-.65f));
    const float y=std::clamp(.47f*s.height+s.offset,.35f,5.4f);
    return {{s.foot.x-edge*fx,s.foot.y+y,s.foot.z-edge*fz,1},fx,fz,s.foot.y+.12f};
}
inline bool Direct(U32 a,U32 domain) noexcept {
    // 600000015/16 and 600008xxx are the subsequent weapon blows. Bleed-claw uses 30/35.
    return domain==1 && a && a!=~0u && a!=Card && a!=600000000 && a!=600000005 &&
        a!=600000010 && a!=600000030 && a!=600000035 && a-8975300u>=4u;   // Omen King weapons are not the player's swing
}
// On a non-authoritative copy HP may not have changed yet. Accept the settled
// HP packet too, never a periodic gauge change or a bare status notification.
inline bool Contact(const resolve_observer_policy::Evidence& e,int damage) noexcept {
    return e.attacker==e.ownerBefore.player && Direct(e.attack,e.domain) &&
        resolve_observer_policy::Decide(e).eligible &&
        (e.after.hp<e.before.hp || (damage>0&&damage<=100000000));
}
// Only the wind and summon traces use CSSfx. The bird uses the native c4210 actor.
constexpr U32 Fx=41003000, Wind=642160, Signal=8972271, Fast=8972272;
// the window shows a light wind on the right hand (synced row, vfx 8972275 -> FXR 41003022 at dmy 1).
// While the wind is up the bird already exists, hidden high above, so that its model is
// loaded when the strike comes (a cold c4210 took up to 2.4 s). A timeout just ends the wind.
inline constexpr U32 Gale=8972275;
// Motion clock. GetTickCount64 steps by ~15.6 ms, so at 60 fps about four frames
// a second advanced the flight by two steps. The gate keeps the tick clock.
inline Time Clock() noexcept {
    static const LONGLONG hz=[]{LARGE_INTEGER q{};QueryPerformanceFrequency(&q);return q.QuadPart>0?q.QuadPart:1;}();
    LARGE_INTEGER c{};QueryPerformanceCounter(&c);
    return Time(c.QuadPart/hz)*1000u+Time((c.QuadPart%hz)*1000/hz);
}
constexpr Time WindowMs=5000, CooldownMs=3000, BeatMs=800;   // 3 s from one bird to the next
constexpr float Boost=1.25f;
inline std::atomic<UP> fastActor[6]{};
inline bool Speed(UP who) noexcept {
    if(who)for(auto& p:fastActor)if(p.load(std::memory_order_relaxed)==who)return true;
    return false;
}
inline constexpr float Rate(float rate,bool quick,bool other) noexcept {
    return rate*(other?1.08f:1.f)*(quick?Boost:1.f);
}
struct Gate {
    UP owner{}; U32 map{}; Time until{},ready{}; bool queued{}; Dive aim{}; Point source{};
    void Cast(UP p,U32 area,Time now) noexcept {
        if(owner!=p||area!=map)*this={};
        owner=p;map=area;until=now+WindowMs;
    }
    bool Hit(UP p,U32 area,Time now,U32 attack,U32 domain,bool weaponHit,const Snap& snap) noexcept {
        if(!weaponHit||!snap.valid||!p||!Direct(attack,domain))return false;
        if(owner!=p||map!=area||queued||now>=until||now<ready)return false;
        queued=true;until=0;ready=now+CooldownMs;aim=Aim(snap);source=snap.p;return true;
    }
};
inline Gate gate{};
inline SRWLOCK sync=SRWLOCK_INIT;
inline void Hit(UP p,Time now,U32 a,U32 domain,const Snap& s) noexcept {
    if(!s.valid)return;
    const auto map=ReadRewardMap();
    AcquireSRWLockExclusive(&sync);
    gate.Hit(p,map,now,a,domain,true,s);
    ReleaseSRWLockExclusive(&sync);
}
// CSSfx fixed placement as used by the existing F6 viewer. Effect handles are short leases.
inline UP Show(UP player,U32 id,Point at,float x,float z) noexcept {
    UP h=0;
    __try {
        const UP defaults=Read<UP>(imageBase+0x39b5e90),fx=Read<UP>(imageBase+0x3c2a098);
        if(!defaults||!fx||!Read<UP>(fx+0x60)||!player||!::fate_signals::Valid(at))return 0;
        Fn<UP*(__fastcall*)(UP,UP*,UP,const U32*,UP)>(0xede8e0)(fx,&h,player,&id,defaults+0x30);
        if(!h||Read<UP>(h)!=imageBase+0x2cb55e8||Read<U32>(h+0x78)!=id)return 0;
        at.w=1;
        Fn<void(__fastcall*)(UP*,const Point*)>(0xed6130)(&h,&at);
        const UP sel=Read<UP>(h+0x80),m=sel?Read<UP>(Read<UP>(sel+0x50)):0;
        if(m&&Read<UP>(h+0x88)==m&&Read<UP>(m)==imageBase+0x2c8fa80){
            const Point axes[3]={{z,0,-x,0},{0,1,0,0},{x,0,z,0}};
            memcpy(reinterpret_cast<void*>(m+0x70),axes,sizeof axes);
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {return 0;}
    return h;
}
inline void Drop(UP& h,bool stop) noexcept {
    if(!h)return;
    __try {
        if(Read<UP>(h)==imageBase+0x2cb55e8 && Read<int>(h+8)>0)
            Fn<void(__fastcall*)(UP*)>(stop?0xed6760:0x2577b0)(&h);
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
    h=0;
}
inline Point Add(Point a,Point b,float k=1.f) noexcept {return {a.x+b.x*k,a.y+b.y*k,a.z+b.z*k,1};}
inline Point Diff(Point a,Point b) noexcept {return {a.x-b.x,a.y-b.y,a.z-b.z,0};}
inline Point Mul(Point a,float k) noexcept {return {a.x*k,a.y*k,a.z*k,0};}
inline float Norm(Point a) noexcept {return std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z);}
inline Point Clamp(Point a,float maxV) noexcept {const float n=Norm(a);return n>maxV?Mul(a,maxV/n):a;}
inline float Ease(float u) noexcept {u=std::clamp(u,0.f,1.f);return u*u*(3.f-2.f*u);}
inline float Short(float t) noexcept {return std::remainder(t,6.28318530718f);}
inline Point Turn(Point p,float h) noexcept {const float c=std::cos(h),s=std::sin(h);return {c*p.x+s*p.z,p.y,c*p.z-s*p.x,0};}
struct Pose {
    Point pos{};float yaw{},pitch{},bank{};
    Point Rotate(Point v) const noexcept {
        const float c=std::cos(bank),s=std::sin(bank),cp=std::cos(pitch),sp=std::sin(pitch);
        const float y=v.y*c+v.x*s;
        return Turn({v.x*c-v.y*s,y*cp+v.z*sp,v.z*cp-y*sp,0},yaw);
    }
};
// A fixed placement is consumed on binding. Updating the old matrix alone
// leaves the animated mesh at its first point. Re-submit the transform on
// the retained effect, then supply the basis on the newly selected modifier.
inline bool Place(UP h,U32 id,const Pose& p) noexcept {
    if(!h || !::fate_signals::Valid(p.pos))return false;
    __try {
        if(Read<UP>(h)!=imageBase+0x2cb55e8||Read<U32>(h+0x78)!=id||Read<int>(h+8)<=0)return false;
        if(Read<U32>(h+0x10)==3u)return false;
        const Point at{p.pos.x,p.pos.y,p.pos.z,1.f};
        Fn<void(__fastcall*)(UP*,const Point*)>(0xed6130)(&h,&at);
        const UP m=Read<UP>(h+0x88),sel=Read<UP>(h+0x80);
        if(!m||!sel||Read<UP>(m)!=imageBase+0x2c8fa80||Read<UP>(Read<UP>(sel+0x50))!=m)return false;
        const Point rows[4]={p.Rotate({1,0,0,0}),p.Rotate({0,1,0,0}),p.Rotate({0,0,1,0}),{p.pos.x,p.pos.y,p.pos.z,1}};
        memcpy(reinterpret_cast<void*>(m+0x70),rows,sizeof rows);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline UP Once(UP p,U32 fx,Point at,float yaw) noexcept {
    auto h=Show(p,fx,at,std::sin(yaw),std::cos(yaw));Drop(h,false);return 0;
}
// The actor faces local -Z in game. Keep +X at the same shoulder, use -Z
// for the forward clearance and face the airborne model along the flight.
inline constexpr float FrontYaw=3.14159265f;
struct Follow {
    Pose pose{};Point velocity{},prior{};float facing{};
    void Begin(Point who,float angle) noexcept {
        *this={};prior=who;facing=angle;pose.yaw=angle+FrontYaw;
        pose.pos=Add(who,Turn({1.585f,1.87f,-.339f,0},angle));
    }
    void Step(Point body,float ang,float t,float dt) noexcept {
        if(dt<=0.f)return;
        const Point run=Clamp(Mul(Diff(body,prior),1.f/dt),16.f);
        const int samples=std::clamp(int(std::ceil(dt*60.f)),1,12);
        dt/=float(samples);
        for(int i=1;i<=samples;++i){
            const Point base=Add(prior,Diff(body,prior),float(i)/float(samples));
            const float age=t-dt*float(samples-i);
            facing+=Short(ang-facing)*(1.f-std::exp(-dt/.145f));
            const float turn=Short(ang-facing);
            const Point offset{1.585f+.105f*std::sin(2.23f*age)+.12f*std::fabs(turn),
                2.065f+.14f*std::sin(2.75f*age)+.083f*std::sin(7.85398163f*age+1.35f)+.58f*std::fabs(turn)-.4f*(1.f-Ease(age/.42f)),
                -.29f-.245f*std::sin(2.3f*age+.2f),0};
            const Point want=Add(base,Turn(offset,facing));
            const Point acc=Add(Mul(Diff(want,pose.pos),12.6f*12.6f),Diff(Mul(run,.64f),velocity),25.2f);
            velocity=Clamp(Add(velocity,Clamp(acc,53.f),dt),12.f);
            Point next=Add(pose.pos,velocity,dt);
            Point rel=Turn(Diff(next,base),-ang);
            const float lift=1.f-Ease((std::fabs(rel.x)-.38f)/.88f);
            rel.y=std::max(rel.y,1.87f+lift*.94f);
            rel.x=std::max(rel.x,1.4f);rel.z=std::clamp(rel.z,-.63f,.63f);
            next=Add(base,Turn(rel,ang));
            const float alpha=1.f-std::exp(-10.46f*dt);
            pose.yaw+=std::clamp(Short(facing+FrontYaw+.13f*std::sin(2.3f*age)+.16f*turn-pose.yaw)*alpha,-4.68f*dt,4.68f*dt);
            pose.bank+=(.1f*std::sin(2.2f*age)-turn*.36f-pose.bank)*(1.f-std::exp(-9.4f*dt));
            pose.pitch+=(-.048f+.084f*std::clamp((next.y-pose.pos.y)/dt,-1.f,1.f)-pose.pitch)*(1.f-std::exp(-11.18f*dt));
            pose.pos=next;
        }
        prior=body;
    }
};
inline constexpr U32 TimeoutSlot[8]={15,16,13,17,18,19,20,21};
inline U32 Slot(unsigned phase,bool timeout) noexcept {return timeout?TimeoutSlot[phase%8]:3+phase%8;}
inline unsigned Delay(float metres) noexcept {
    // Interpolate the three preview knots in 100 ms steps, then join at the next 1/8 beat.
    return metres<3.5f?550u:metres<6.5f?650u:metres<11.f?750u:metres<17.f?850u:950u;
}
// Follow is the shoulder station, not the rendered bird. A sharp turn may
// change the station immediately. Only bounded forces can move the actor.
enum class Wing : U32 { Hover=1000020, Power=1002000, Glide=1002100,
    Brake=1002001, BankL=1002002, BankR=1002003, Grab=1003011, Lift=1006000 };
inline bool AirAction(U32 a) noexcept {
    switch(Wing(a)){
    case Wing::Hover:case Wing::Power:case Wing::Glide:case Wing::Brake:
    case Wing::BankL:case Wing::BankR:case Wing::Grab:case Wing::Lift:return true;
    default:return false;
    }
}
inline float Seconds(Time dt) noexcept {return std::min(.20f,.001f*float(dt));}
inline float Relax(float hz,float dt) noexcept {return 1.f-std::exp(-hz*dt);}
inline float Horizontal(Point v) noexcept {return std::sqrt(v.x*v.x+v.z*v.z);}
inline float Approach(float a,float b,float step) noexcept {
    return a+std::clamp(b-a,-step,step);
}
inline Point Forward(float yaw) noexcept {return {std::sin(yaw),0,std::cos(yaw),0};}
inline float HeadingOf(Point v,float alt) noexcept {return Horizontal(v)>.02f?std::atan2(v.x,v.z):alt;}
inline float DotXZ(Point a,Point b) noexcept {return a.x*b.x+a.z*b.z;}
inline Point Right(float yaw) noexcept {return {std::cos(yaw),0,-std::sin(yaw),0};}
struct Air {
    Pose pose{};Point velocity{},prior{},ground{},accel{},nudge{};
    Follow station{};
    float bearing{},yawSpeed{},sideSpeed{},demand{},pace{},coast{},age{},modeAge{},braking{};
    Wing mode{Wing::Hover};
    void Begin(Point body,float yaw) noexcept {
        *this={};prior=body;bearing=yaw;
        station.Begin(body,yaw);pose=station.pose;
        // Arrive from further out and astern, push upwards into the first downstroke.
        pose.pos=Add(body,Turn({2.45f,1.73f,.99f,0},yaw));
        velocity=Turn({-1.50f,1.48f,-2.7f,0},yaw);
        pose.yaw+=.40f;pose.bank=.18f;pose.pitch=.23f;mode=Wing::Power;
    }
    void Translate(Point shift) noexcept {
        prior=Add(prior,shift);pose.pos=Add(pose.pos,shift);
        station.prior=Add(station.prior,shift);station.pose.pos=Add(station.pose.pos,shift);
    }
    void Animate(float speed,float speedChange,float dt) noexcept {
        age+=dt;modeAge+=dt;
        braking=std::max(0.f,braking-dt);
        if(speedChange< -7.f && pace>1.3f)braking=.58f;
        const bool banking=age>.60f&&(std::fabs(pose.bank)>.24f||std::fabs(yawSpeed)>1.28f);
        const bool steady=pace>2.55f && std::fabs(speedChange)<3.f && !banking;
        coast=steady?coast+dt:0.f;
        Wing next=Wing::Power;
        const bool chasing=Horizontal(Diff(station.pose.pos,pose.pos))>2.8f;
        if(braking>0.f && !banking && !chasing)next=Wing::Brake;
        else if(banking)next=pose.bank>0.f?Wing::BankL:Wing::BankR;
        else if(pace<.74f&&speed<1.02f&&age>.47f)next=Wing::Hover;
        else if(!chasing&&(coast>.26f||(mode==Wing::Glide&&steady)))next=Wing::Glide;
        if(modeAge>.23f&&mode!=next){mode=next;modeAge=0;}
    }
    void Step(Point body,float yaw,float dt) noexcept {
        if(dt<=0.f)return;
        const Point delta=Diff(body,prior);
        const Point stream=Clamp(Mul(delta,1.f/dt),16.f);
        const int n=std::clamp(int(std::ceil(dt*120.f)),1,24);
        const float h=dt/n;
        for(int j=1;j<=n;++j){
            const Point base=Add(prior,delta,float(j)/n);
            const float last=pace;
            ground=Add(ground,Diff(stream,ground),Relax(10.8f,h));
            pace=Horizontal(ground);
            const float speedChange=(pace-last)/h;
            const float turn=Short(yaw-bearing);
            // Keep turning the same way across the signed pi discontinuity.
            float err=turn;
            if(std::fabs(turn)>2.9f&&std::fabs(sideSpeed)>.55f)
                err=std::copysign(std::fabs(turn),sideSpeed);
            sideSpeed=Approach(sideSpeed,std::clamp(err*5.75f,-4.3f,4.3f),19.f*h);
            bearing+=sideSpeed*h;
            station.Step(base,bearing,age,h);
            Point target=station.pose.pos;
            const float bend=std::min(1.f,std::fabs(sideSpeed)*.29f);
            const float moving=Ease(pace/5.2f);
            // The slower station follows an arc. Bank to the outside and
            // add vertical separation when crossing the owner's centre line.
            target=Add(target,Turn({.12f+.38f*bend,.32f*bend+.095f*moving,.13f+.58f*moving,0},bearing));
            Point offset=Diff(pose.pos,base);float range=Horizontal(offset);
            const float clearance=1.f-Ease((range-.45f)/1.17f);
            target.y+=clearance*.69f;
            Point away=range>.15f?Mul(offset,1.f/range):Right(bearing);away.y=0;
            Point vTarget=Add(Mul(ground,.86f),Clamp(Mul(Diff(target,pose.pos),4.2f),13.3f));
            // During a reversal keep forward airspeed. Redirect the nose and
            // convert part of the deceleration into lateral travel first.
            if(bend>.03f){
                const float turnWeight=bend*.62f;
                const Point tangent=Mul(Forward(pose.yaw+sideSpeed*.185f),std::clamp(Horizontal(velocity),3.9f,8.f));
                vTarget.x+=(tangent.x-vTarget.x)*turnWeight;
                vTarget.z+=(tangent.z-vTarget.z)*turnWeight;
            }
            vTarget=Add(vTarget,away,clearance*2.45f);
            vTarget=Add(vTarget,nudge,1.f);
            nudge=Mul(nudge,1.f-Relax(5.7f,h));
            const Point wanted=Clamp(Mul(Diff(vTarget,velocity),10.f),32.f);
            accel=Add(accel,Diff(wanted,accel),Relax(23.f,h));
            const Point old=velocity;
            velocity=Clamp(Add(velocity,accel,h),15.2f);
            pose.pos=Add(pose.pos,Add(old,velocity),h*.5f);
            const float air=Horizontal(velocity);
            const float gaze=bearing+FrontYaw;
            const float track=HeadingOf(velocity,gaze);
            float desiredYaw=gaze+Short(track-gaze)*Ease((air-.57f)/2.35f);
            // Under the braking threshold do not chase a reversing velocity vector.
            if(air<1.6f)desiredYaw=gaze+Short(desiredYaw-gaze)*.27f;
            float diff=Short(desiredYaw-pose.yaw);
            if(std::fabs(diff)>2.86f&&std::fabs(yawSpeed)>.4f)diff=std::copysign(std::fabs(diff),yawSpeed);
            const float omega=std::clamp(6.5f*diff+.26f*sideSpeed,-4.25f,4.25f);
            yawSpeed=Approach(yawSpeed,omega,18.5f*h);
            pose.yaw+=yawSpeed*h;
            const float lateral=DotXZ(accel,Right(pose.yaw));
            const float tilt=std::clamp(-.10f*yawSpeed-.19f*std::atan(lateral/9.81f),-.64f,.64f);
            demand+=Relax(12.f,h)*(tilt-demand);
            pose.bank=Approach(pose.bank,demand,2.65f*h);
            const float climb=std::atan2(velocity.y,3.4f+air);
            const float pitch=std::clamp(.66f*climb-.105f*moving-.011f*speedChange,-.36f,.40f);
            pose.pitch=Approach(pose.pitch,pitch,1.85f*h);
            Animate(air,speedChange,h);
        }
        prior=body;
    }
};
struct Route {
    bool timeout{};U32 slot{};Time depart{},bridge{},join{},strike{};
    Pose from{};Point v0{},v1{};Dive target{};float yaw{},arc{};
    static Point Hermite(Point a,Point b,Point va,Point vb,float t,float sec) noexcept {
        const float q=1.f-t;
        return Add(Add(Add(a,Diff(b,a),Ease(t)),va,sec*t*q*q),vb,-sec*t*t*q);
    }
    void Connect(Point velocity) noexcept {
        const float length=Norm(Diff(target.at,from.pos));
        const float sec=float(join-depart)*.001f;
        v0=Clamp(velocity,std::max(3.4f,1.5f*length/sec));
        v1=Mul(Forward(yaw),timeout?4.25f:4.1f);
        v1.y=timeout?2.65f:-1.55f;
        const float delta=Short(yaw-from.yaw);
        arc=std::clamp(delta,-1.3f,1.3f)*std::min(.88f,length*.17f);
    }
    void Plan(Time now,Time born,Pose start,Point speed,Point body,float facing,Dive d,bool out) noexcept {
        timeout=out;from=start;depart=now;
        Point flat=Diff(d.at,body);flat.y=0;
        const Time phase=((now-born)+(out?0:Delay(Norm(flat))-350)+99)/100;
        bridge=born+phase*100;join=bridge+250;strike=join+100;
        slot=Slot(unsigned(phase%8),out);
        if(out){
            // Start on the current tangent. The climb continues beyond the turn.
            yaw=start.yaw+.50f+.18f*std::clamp(Short(facing-start.yaw),-1.f,1.f);
            const float sec=float(join-depart)*.001f;
            d.at=Add(Add(start.pos,Clamp(speed,13.f),sec*.55f),Forward(start.yaw+.23f),sec*2.5f);
            d.at.y+=sec*1.63f;
        }else yaw=HeadingOf(Diff(d.at,start.pos),start.yaw);
        target=d;Connect(speed);
    }
    Pose At(Time now) const noexcept {
        const float dur=float(join-depart)*.001f;
        const float u=now>=join?1.f:now<=depart?0.f:float(now-depart)*.001f/dur;
        const float w=std::sin(3.14159265f*u);
        const float delta=Short(yaw-from.yaw);
        Pose p{};
        p.pos=Hermite(from.pos,target.at,v0,v1,u,dur);
        p.pos=Add(p.pos,Right(yaw),-arc*w*w);
        p.pos.y+=w*w*(timeout?.014f:std::min(1.39f,.26f+.073f*Horizontal(Diff(target.at,from.pos))));
        p.yaw=from.yaw+delta*Ease(u);
        p.bank=from.bank*(1-Ease(u))-(timeout?.30f*Ease(u):.51f*std::clamp(delta,-1.f,1.f)*w*w);
        p.pitch=from.pitch*(1-Ease(u))+(timeout?.42f*Ease(u):-.53f*Ease(u)*Ease((1.f-u)*4.f));
        if(now>join){
            const float sec=float(now-join)*.001f;
            // Carry speed through the contact instead of pinning the root to the victim.
            const float span=timeout?1.28f:1.05f;
            const float v=std::min(sec/span,1.f);
            const float sign=timeout?1.f:-1.f;
            p.pos=Add(target.at,v1,sec);
            // Continue on the final tangent while the summon fades. Clamping
            // displacement here used to reverse the climb on the next tick.
            const float lift=v*v+2.f*std::max(0.f,sec/span-1.f);
            p.pos=Add(p.pos,Right(yaw),sign*(timeout?2.75f:1.75f)*lift);
            p.pos.y+=(timeout?2.02f:5.20f)*lift;
            p.yaw+=sign*.96f*Ease(v);
            p.pitch=timeout?.42f+.18f*Ease(v):.67f*Ease((v-.08f)/.53f);
            p.bank=timeout?-.30f*(1.f-Ease(v)):.32f*std::sin(v*3.14159265f);
        }
        return p;
    }
};
// The c4210 graph has two AnimeTest banks. A start flips the bank.
// Stopping first sends Idle_wild. A helper in state 2 can also have no
// active clip, so compare the observed logical animation, not the request.
struct AirTrack {
    U32 playing{},misses{};
    Time switched{},retry{};
    static constexpr bool Loop(U32 id) noexcept {
        return id!=U32(Wing::Grab)&&id!=U32(Wing::Lift);
    }
    bool Needs(U32 desired,U32 observed,Time now) const noexcept {
        if(!AirAction(desired))return false;
        if(playing!=desired)return true;
        return observed!=desired&&now>=retry;
    }
    // A clip that never reads back would otherwise restart every 55 ms, which looks like a twitch.
    void Started(U32 id,Time now) noexcept {
        misses=playing==id?std::min(misses+1u,4u):0u;
        playing=id;switched=now;retry=now+(Time(55)<<misses);
    }
};
inline Wing Outbound(Wing previous,bool away,Time now,Time depart,Time strike) noexcept {
    if(away)return now<depart+900?Wing::Lift:Wing::Power;
    if(now+733<strike)return previous;
    if(now<=strike+300)return Wing::Grab;
    return now<strike+1200?Wing::Lift:Wing::Power;
}


// Visual-only character. The game selects c4210's original body and feather
// shaders from the character package, including all of the C[Fur] streams.
namespace NR=::sinner_native;
constexpr U32 BodyParam=142102970,BirthTint=BodyParam,Spirit=295000,Arrival=BodyParam+1,Recall=BodyParam+2;
constexpr float FeatherScale=.36f;
inline U32 allocationCount{};
inline constexpr UP NpcLookupRva = 0xE954F0, NpcLookupTableRva = 0xE95556;
inline constexpr U8 NpcLookupBytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24,
                                        0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x30, 0x8b, 0xf2};
inline constexpr U8 NpcLookupTable[] = {0x45, 0x33, 0xc0, 0x41, 0x8d, 0x50, 0x06};   // xor r8d,r8d ; lea edx,[r8+6]
struct NpcLook { UP row; int id; int version; };
inline UP NpcRow(int id) noexcept {
    NpcLook o{};
    __try { Fn<void(__fastcall*)(NpcLook*, int)>(NpcLookupRva)(&o, id); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return o.id == id ? o.row : 0;
}

inline bool CharacterApi() noexcept {
    static int available=-1;
    if(available!=-1)return available==1;
    __try {
        constexpr U8 disable[]={0x44,0x8b,0x81,0xf8,0x00,0x00,0x00,0x41,0x8b,0xc0,0x83,0xe0,0xfe,0x41,0x83,0xc8,0x01,0x84,0xd2,0x44,0x0f,0x45,0xc0,0x44};
        constexpr U8 refresh[]={0x40,0x56,0x48,0x83,0xec,0x40,0x48,0x83,0x79,0x28,0x00,0x48,0x8b,0xf1,0x0f,0x84,0x35,0x01,0x00,0x00,0x48,0x8b,0x49,0x10};
        available=NR::Abi()==0&&NR::Same(NpcLookupRva,NpcLookupBytes,sizeof NpcLookupBytes)&&
            NR::Same(NpcLookupTableRva,NpcLookupTable,sizeof NpcLookupTable)&&NR::Same(0x39cd80,disable,sizeof disable)&&NR::Same(0x3a0970,refresh,sizeof refresh);
        if(!available)Log("HAWK_DEENH_ABI_MISS");
        return available==1;
    } __except(EXCEPTION_EXECUTE_HANDLER){available=0;return false;}
}
inline bool Quiet(const NR::Reading& r) noexcept {
    auto t=r.identity;
    if(!t.actor||!t.controller||t.vtable!=imageBase+NR::EnemyVtable)return false;
    if(r.aiKnown&&r.aiEnabled&&!NR::Ai(t,false))return false;
    if(!(Read<U32>(t.controller+0xf8)&1u)&&Read<UP>(t.controller+0x28)){
        Fn<void(__fastcall*)(void*,U8)>(0x39cd80)(reinterpret_cast<void*>(t.controller),0);
        Fn<void(__fastcall*)(void*)>(0x3a0970)(reinterpret_cast<void*>(t.controller));
    }
    return true;
}
inline NR::Position Anchor(const Pose& pose) noexcept {
    // The airborne skeleton's shoulders lie above its origin even on frame zero.
    const Point center=pose.Rotate({0.f,2.51f*FeatherScale,.47f*FeatherScale,0});
    const Point p=Diff(pose.pos,center);
    return {p.x,p.y,p.z,1.f};
}
struct Actor {
    static constexpr U32 Hidden=295190;       // native camouflage row, as on the parked clones
    static constexpr float Parked=18.f;       // metres above the station while it waits
    UP world{},chr{};Time handle{},created{};AirTrack track{};U32 map{};
    bool attempted{},shown{},recalled{},tinted{};
    // What the log needs to tell a placement fault from an animation fault.
    struct Stats {U32 frames{},refused{},off{},starts{},repeats{},unseen{};float worst{};NR::Position want{};} stats{};
    bool Ours() const noexcept {
        return world&&chr&&world==NR::World()&&chr!=LocalPlayer()&&NR::Resolve(world,handle)==chr&&
            Read<UP>(chr)==imageBase+NR::EnemyVtable&&Read<Time>(chr+8)==handle;
    }
    void Release() noexcept {
        if(shown&&stats.frames)Log("HAWK_DEENH_END|actor=%llx|ms=%llu|frames=%u|refused=%u|off=%u|worst_cm=%u|clips=%u|repeats=%u|unseen=%u",
            handle,Clock()-created,stats.frames,stats.refused,stats.off,unsigned(std::min(stats.worst,999.f)*100.f),stats.starts,stats.repeats,stats.unseen);
        __try {
            if(Ours()&&!(Read<U8>(chr+0x1f3)&0x20)){
                if(map!=NR::Map()){UP was{};NR::Detach(chr,was);}
                Fn<void(__fastcall*)(void*,void*)>(NR::DeleteRva)(reinterpret_cast<void*>(world),reinterpret_cast<void*>(chr));
            }
        }__except(EXCEPTION_EXECUTE_HANDLER){}
        *this={};
    }
    bool Birth(UP local,const Pose& pose,Time now) noexcept {
        if(attempted||!local||local!=LocalPlayer()||!CharacterApi()||!NpcRow(BodyParam))return false;
        world=NR::World();map=NR::Map();
        if(!world||map==0xffffffffu||Read<int>(local+0x728)>0)return false;
        const auto pool=::sinner_share::Inspect(world);
        if(!pool.valid||pool.occupied+6>=::sinner_share::Slots)return false;
        attempted=true;
        alignas(16) U8 init[NR::InitBytes]{};
        const auto at=Anchor(pose);
        NR::Fill(init,BodyParam,BodyParam,0,map,at,pose.yaw+FrontYaw);
        auto name=reinterpret_cast<wchar_t*>(init+0x50);
        swprintf_s(name,32,L"c4210");
        // Enemy, not PlayerIns. Keep the local map part just like the native
        // Blaidd visual path. Never use a remote actor as a part descriptor.
        init[0xcc]=0;NR::Put(init,0xc0,local);
        NR::Put(init,0x20,NR::Position{FeatherScale,FeatherScale,FeatherScale,1.f});
        NR::Put(init,0x30,NR::Position{FeatherScale,FeatherScale,FeatherScale,1.f});
        auto produced=::sinner_share::SoloCreate(world,init,++allocationCount);
        if(!produced||produced==local||Read<UP>(produced)!=imageBase+NR::EnemyVtable)return false;
        chr=produced;handle=Read<Time>(chr+8);created=now;
        return Ours();
    }
    void Motion(const NR::Reading& r,U32 desired,Time now) noexcept {
        const auto& t=r.identity;
        if(!t.behavior||Read<UP>(t.behavior+8)!=chr||(Read<U8>(chr+0x551)&1)||!AirAction(desired))return;
        const UP h=t.behavior+0x1800;
        if(Read<UP>(h+8)!=chr)return;
        const U32 state=Read<U32>(h+0x14);
        if(state!=0 && state!=2)return;
        if(state==2&&!AirAction(Read<U32>(h+0x24)))return;
        if(!track.Needs(desired,r.currentAction,now))return;
        int index=NR::ActionIndex(t.behavior,desired);
        if(index<0||index>32767){
            desired=U32(Wing::Hover);
            index=NR::ActionIndex(t.behavior,desired);
            if(index<0||index>32767||!track.Needs(desired,r.currentAction,now))return;
        }
        const bool loop=AirTrack::Loop(desired);
        // Start selects W_AnimeTest / W_AnimeTest2 and propagates byte 34
        // to hkbClipGenerator::mode (0 single play, 1 looping).
        if(!NR::SetValue(h+0x24,desired))return;
        *reinterpret_cast<volatile U8*>(h+0x34)=U8(loop);
        if(!Fn<bool(__fastcall*)(void*)>(NR::ActionStartRva)(reinterpret_cast<void*>(h)))return;
        ++stats.starts;if(track.playing==desired)++stats.repeats;
        track.Started(desired,now);
        if(!NR::ActionObserved(t,desired))return; // verify on the next ticks, never stop into idle
        if(const UP clip=NR::ActionClip(t);clip&&Read<U8>(clip+0xc4)!=U8(loop))
            Log("HAWK_AIR_MODE_MISMATCH|clip=%u",desired);
    }
    void Ash(Time now,bool loaded) noexcept {
        // Use the tested NR spirit on the visual actor only. Repeat once
        // after the streamed model is available, just as in the A/B capture.
        const bool refresh=loaded&&!tinted&&now>=created+430;
        if(shown&&!refresh&&NR::HasEffect(chr,Spirit))return;
        if(NR::HasEffect(chr,BirthTint))NR::RemoveEffect(chr,BirthTint);
        if(refresh&&NR::HasEffect(chr,Spirit))NR::RemoveEffect(chr,Spirit);
        if(!NR::HasEffect(chr,Spirit))NR::ApplyHere(chr,Spirit);
        if(refresh)tinted=NR::HasEffect(chr,Spirit);
    }


    // Load the model during the wind. No motion is started, so the flight begins on a fresh track.
    void Wait(UP local,Pose pose,Time now) noexcept {
        pose.pos.y+=Parked;
        if(!::fate_signals::Valid(pose.pos))return;
        __try {
            if(!chr&&!Birth(local,pose,now))return;
            if(!Ours()||map!=NR::Map()||(Read<U8>(chr+0x1f3)&0x20)){Release();attempted=true;return;}
            const auto r=NR::ReadActor(world,chr);
            if(!r.valid||!r.identity.behavior){
                if(now-created>4000){Release();attempted=true;}
                return;
            }
            if(!r.hp||!Quiet(r)){Release();attempted=true;return;}
            if(NR::HasEffect(chr,BirthTint))NR::RemoveEffect(chr,BirthTint);
            if(!NR::HasEffect(chr,Hidden))NR::ApplyHere(chr,Hidden);
            if(!NR::HasEffect(chr,1263641))NR::ApplyHere(chr,1263641);
            const auto at=Anchor(pose);
            NR::WarpTo(r.identity,at,NR::Position{0.f,Short(pose.yaw+FrontYaw),0.f,0.f});NR::Place(chr,at);
        } __except(EXCEPTION_EXECUTE_HANDLER){
            Release();attempted=true;
        }
    }
    void Update(UP local,const Pose& pose,Wing action,Time now,bool fade) noexcept {
        if(!::fate_signals::Valid(pose.pos))return;
        __try {
            if(!chr&&(fade||!Birth(local,pose,now)))return;
            if(!Ours()||map!=NR::Map()||(Read<U8>(chr+0x1f3)&0x20)){
                Release();attempted=true;return;
            }
            const auto r=NR::ReadActor(world,chr);
            if(!r.valid||!r.identity.behavior){
                if(now-created>1800){Release();attempted=true;}
                return;
            }
            if(!r.hp||!Quiet(r)){Release();attempted=true;return;}
            if(!shown&&NR::HasEffect(chr,Hidden))NR::RemoveEffect(chr,Hidden);
            if(!recalled)Ash(now,r.aiKnown);
            if(!shown){
                if(!NR::HasEffect(chr,Arrival))NR::ApplyHere(chr,Arrival);
                if(!NR::HasEffect(chr,1263641))NR::ApplyHere(chr,1263641);
                shown=true;
                Log("HAWK_DEENH|actor=%llx|model=%u|loaded_ms=%llu|ready=%u|hidden=%u|ash=%u|ai=%u|contactOff=%u",handle,r.identity.model,
                    now-created,unsigned(r.aiKnown),U32(NR::HasEffect(chr,Hidden)),
                    U32(NR::HasEffect(chr,Spirit)),U32((Read<U8>(r.identity.controller+0xf0)&32)!=0),
                    unsigned(Read<U32>(r.identity.controller+0xf8)&1u));
            }
            if(fade&&!recalled){recalled=true;NR::ApplyHere(chr,Recall);}
            Motion(r,U32(action),now);
            const auto at=Anchor(pose);
            const NR::Position rot{pose.pitch,Short(pose.yaw+FrontYaw),pose.bank,0.f};
            // The point read back is where the last request put it. Anything else moved the bird in between.
            if(stats.frames){
                const float d=Norm(Diff({r.point.x,r.point.y,r.point.z,0},{stats.want.x,stats.want.y,stats.want.z,0}));
                if(d>.03f)++stats.off;
                stats.worst=std::max(stats.worst,d);
            }
            ++stats.frames;stats.want=at;if(!r.currentAction)++stats.unseen;
            if(!NR::WarpTo(r.identity,at,rot,true))++stats.refused;
            NR::Place(chr,at);
        } __except(EXCEPTION_EXECUTE_HANDLER){
            Release();attempted=true;
        }
    }
};
struct Flight {
    UP owner{},gust{},wake{};U32 map{};bool mine{},departed{},crossed{},joined{},landed{},wind{},stopped{};
    Time born{},expiry{},tick{};Air follow{};Route path{};Actor bird{};
    Point home{};bool placed{};Wing remoteAction{Wing::Hover};Time remoteAt{};
    void Clear() noexcept {bird.Release();Drop(gust,true);Drop(wake,true);*this={};}
    void Start(UP player,UP who,U32 area,Time now,Time end,Point p,float yaw,bool local,Time age=0) noexcept {
        Clear();owner=who;map=area;mine=local;born=now-age;expiry=end;tick=now;
        follow.Begin(p,yaw);
        (void)player;(void)age;
    }
    // Shift the whole path only for a confirmed floating-origin change.
    // A dash with unchanged placement must be flown, not teleported.
    void Origin(UP player,const Point* moving=nullptr) noexcept {
        auto x=NR::Placement(player);
        if(!NR::Finite(x))return;
        Point current{x.x,x.y,x.z,1};
        if(placed){
            auto shift=Diff(current,home);shift.y=0;
            if(Horizontal(shift)>4.f&&(!moving||Horizontal(Diff(Diff(*moving,follow.prior),shift))<3.f)){
                follow.Translate(shift);
                if(departed){
                    path.from.pos=Add(path.from.pos,shift);
                    path.target.at=Add(path.target.at,shift);
                }
            }
        }
        placed=true;home=current;
    }
    void Fly(UP player,Time now,Point p,float yaw) noexcept {
        Origin(player,&p);
        if(now>tick){follow.Step(p,yaw,Seconds(now-tick));tick=now;}
    }
    // The bird appears at the station with the spirit mist and dives at once.
    void Launch(UP player,Time now,Point p,float yaw,Dive d,bool out) noexcept {
        if(!bird.chr)bird.attempted=false;   // the early spawn failed: one more try in sight
        departed=true;path.Plan(now,born,follow.pose,follow.velocity,p,yaw+FrontYaw,d,out);
        if(!out)Once(player,301502,follow.pose.pos,follow.pose.yaw);
    }
    template<class Change,class End,class WindUp,class HitFn,class Stop>
    void Step(Time now,Change change,End end,WindUp gustOn,HitFn damage,Stop gustOff) noexcept {
        if(!crossed&&now>=path.bridge){crossed=true;if(now<path.join)change();}
        if(!joined&&now>=path.join){joined=true;end();}
        if(path.timeout)return;
        if(!wind&&now+167>=path.strike&&now<path.strike+320){wind=true;gustOn();}
        if(!landed&&now>=path.strike){landed=true;if(mine)damage();}
        if(wind&&!stopped&&now>=path.strike+320){stopped=true;gustOff();}
    }

    void Advance(UP player,Time now) noexcept {
        Origin(player);
        const auto& d=path.target;
        const Pose pos=path.At(now);
        const bool away=path.timeout;
        const Wing prior=!mine&&remoteAt?remoteAction:follow.mode;
        const Wing mode=Outbound(prior,away,now,path.depart,path.strike);
        bird.Update(player,pos,mode,now,now>=path.join+(away?565u:610u));
        Step(now,[&](){
                if(!away)wake=Show(player,642161,pos.pos,d.dx,d.dz);
            },
            [&](){Drop(wake,true);},
            [&](){Point p=d.at;p.y=d.floor;gust=Show(player,Wind,p,d.dx,d.dz);Once(player,Fx+14,d.at,path.yaw);},
            [&](){if(quest::jiahao::cam::spawnHooked.load()){
                jiahao_spawn::HawkArm(Read<UP>(player+8),d.at,GetTickCount64());   // HawkPlace compares tick time
                sinner_native::ApplyHere(player,Strike);
            }},
            [&](){Drop(gust,true);});
        if(wake)Place(wake,642161,pos);
    }
    bool Finished(Time now) const noexcept {
        return departed&&joined&&now>=path.join+(path.timeout?1420u:1320u);
    }
};

// No actor pointers or damage requests cross the wire. Positions are relative to the
// sender's player. An existing room envelope validates lobby and membership first.
enum class Event : U32 { Follow=1, Dive=2, Leave=3, Clear=4, Speed=5 };
#pragma pack(push,1)
struct Msg {
    peers::Head h; U32 map,rev,cast,event,age,remaining,quick,slot,lead,wing;
    float x,y,z,vx,vy,vz,yaw,pitch,bank,tx,ty,tz,floor,dx,dz,finishYaw;
};
#pragma pack(pop)
static_assert(sizeof(Msg)<=peers::kRecvMax);
inline constexpr U32 Revision=0x48573135;   // HW15: a sender may have several birds in the air
inline U32 serial{},castId{};
inline Flight fl[6]{};
// Birds already diving, up to three per player. The next wind may rise before the last
// bird has left.
inline constexpr U32 Birds=3;
inline Flight sky[6][Birds]{};
inline void Depart(U32 who) noexcept {
    Flight* to=&sky[who][0];
    for(auto& s:sky[who]){if(!s.owner){to=&s;break;}if(s.path.depart<to->path.depart)to=&s;}
    to->Clear();*to=fl[who];fl[who]=Flight{};
}
inline void Ground(U32 who) noexcept {fl[who].Clear();for(auto& s:sky[who])s.Clear();}
inline void Soar(UP player,U32 who,Time now) noexcept {
    for(auto& s:sky[who])if(s.owner){s.Advance(player,now);if(s.Finished(now))s.Clear();}
}
struct Receipt {Time lobby{},steam{},stamp{},followAt{};U32 seq{},cast{},flown{},reserved{};};
inline Receipt receipts[5]{};
inline UP heldBy{};
inline U32 scene{};
inline Time sendNext{},pendingEnd{};
inline bool quick{};
inline float Heading(UP p) noexcept {
    __try {const float a=sinner_native::Yaw(p);return std::isfinite(a)?a:0.f;}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0.f;}
}
inline void Tell(Event ev,Time now,Point body) noexcept {
    const auto& party=sinner_invasion::coop::party;
    if(!party.lobby||party.count<2||party.lobby!=peers::s.lobby||!party.self)return;
    const Flight& f=fl[0];
    const Pose& pose=f.follow.pose;const Point v=f.follow.velocity;
    Msg m{};m.h=peers::Make(peers::THawk,party,++serial);m.rev=Revision;
    m.map=scene;m.event=U32(ev);m.cast=castId;m.quick=quick?1u:0u;
    if(ev==Event::Follow||ev==Event::Dive){
        const Point x=Diff(pose.pos,body);
        m.x=x.x;m.y=x.y;m.z=x.z;m.yaw=pose.yaw;m.pitch=pose.pitch;m.bank=pose.bank;
        m.vx=v.x;m.vy=v.y;m.vz=v.z;m.age=U32((now-f.born)%4800);m.wing=U32(f.follow.mode);
        if(ev==Event::Follow)m.remaining=U32(f.expiry>now?f.expiry-now:0);
        else{
            const auto& r=f.path;const auto& d=r.target;
            const Point a=Diff(d.at,body);
            m.tx=a.x;m.ty=a.y;m.tz=a.z;m.floor=d.floor-body.y;m.dx=d.dx;m.dz=d.dz;
            m.finishYaw=r.yaw;m.slot=r.slot;m.lead=U32(r.bridge-r.depart);
        }
    }
    peers::SendAll(party,&m,sizeof m);
}
inline bool Valid(const Msg& m) noexcept {
    if(m.rev!=Revision||!m.h.seq||m.event<1||m.event>5||m.quick>1)return false;
    if(m.event>=3)return true;
    if(!m.cast||m.age>=4800||m.remaining>WindowMs||m.lead>700||
       !(m.x*m.x+m.y*m.y+m.z*m.z<400 && m.vx*m.vx+m.vy*m.vy+m.vz*m.vz<=256 &&
         std::isfinite(m.yaw)&&std::fabs(m.pitch)<2&&std::fabs(m.bank)<2))return false;
    if(!AirAction(m.wing))return false;
    if(m.event==1)return m.remaining!=0;
    if(!(m.tx*m.tx+m.ty*m.ty+m.tz*m.tz<40000.f && std::isfinite(m.finishYaw)))return false;
    return m.slot>=3&&m.slot<=10&&m.lead>=200&&std::fabs(m.floor-m.ty)<12.f&&std::fabs(m.dx*m.dx+m.dz*m.dz-1.f)<.01f;
}
inline UP FindActor(Time id) noexcept {
    if(!id||!sinner_native::RosterAbi())return 0;
    const UP w=sinner_native::World();UP mates[6]{};
    const auto n=w?sinner_native::Teammates(w,mates,6):0u;
    for(U32 i=0;i<n&&i<6;++i)if(mates[i]&&sinner_native::SteamOf(mates[i])==id)return mates[i];
    return 0;
}
inline bool Take(Time from,const U8* buf,int n,Time now) noexcept {
    if(n!=int(sizeof(Msg))||!from)return false;
    Msg m{};memcpy(&m,buf,sizeof m);
    if(!Valid(m)||m.map!=scene||m.map!=ReadRewardMap()||!heldBy)return false;
    int pick=-1;
    for(int i=0;i<5;++i){
        auto& prev=receipts[i];
        if(prev.lobby==m.h.lobby&&prev.steam==from){
            if(now-prev.stamp<15000&&m.h.seq<=prev.seq)return false;
            pick=i;break;
        }
        if(!prev.steam||prev.lobby!=m.h.lobby||now-prev.stamp>7500)pick=i;
    }
    if(pick<0)return false;
    auto& r=receipts[pick];auto& f=fl[pick+1];auto& flag=fastActor[pick+1];
    if(r.lobby!=m.h.lobby||r.steam!=from){r={};Ground(U32(pick+1));flag.store(0);}
    if(m.event==U32(Event::Clear)){Ground(U32(pick+1));flag.store(0);r={};return true;}
    const UP actor=FindActor(from);
    Point p{};if(!actor||!::fate_signals::GetPosition(actor,p))return false;
    r.lobby=m.h.lobby;r.steam=from;r.stamp=now;r.seq=m.h.seq;
    flag.store(m.quick?actor:0);
    if(m.event==U32(Event::Speed))return true;
    if(m.event==U32(Event::Leave)){f.Clear();Remove(actor,Gale,"hawk-gale-copy",true);return true;}
    const Time t=Clock();
    if(m.cast==r.flown)return false;   // that bird has already left the hand
    const bool fresh=f.owner!=actor||r.cast!=m.cast;
    const Point at=Add(p,{m.x,m.y,m.z,0});
    if(fresh){
        r.cast=m.cast;
        f.Start(heldBy,actor,scene,t,t+m.remaining,p,Heading(actor),false,m.age);
        f.follow.pose={at,m.yaw,m.pitch,m.bank};f.follow.velocity={m.vx,m.vy,m.vz,0};
        f.follow.age=.001f*float(m.age);
    }
    if(m.event==U32(Event::Follow)){
        r.followAt=now;f.expiry=t+m.remaining;f.remoteAction=Wing(m.wing);f.remoteAt=t;
        // Feed the relative-position residual back as a small velocity command.
        f.follow.nudge=Clamp(Mul(Diff(at,f.follow.pose.pos),4.5f),3.5f);
        return true;
    }
    // The client uses its own current visual pose, but takes the owner's destination,
    // phase and travel time. It never acquires a damage-capable Flight.
    Dive goal{Add(p,{m.tx,m.ty,m.tz,0}),m.dx,m.dz,p.y+m.floor};
    Remove(actor,Gale,"hawk-gale-copy",true);   // TRows would take it off later; the bird is out now
    f.Launch(heldBy,t,p,Heading(actor),goal,false);
    auto& route=f.path;route.slot=m.slot;route.bridge=t+m.lead;route.join=route.bridge+250;
    route.strike=route.join+100;route.yaw=m.finishYaw;route.target=goal;
    route.Connect(f.follow.velocity);
    r.flown=m.cast;Depart(U32(pick+1));
    return true;
}
inline void Remote(Time now) noexcept {
    const Time t=Clock();
    for(int i=0;i<5;++i){
        auto& r=receipts[i];if(!r.steam)continue;
        auto& f=fl[i+1];auto& flag=fastActor[i+1];
        if(r.lobby!=sinner_invasion::coop::party.lobby||!sinner_invasion::coop::Member(r.steam)||now-r.stamp>7500){
            Ground(U32(i+1));flag.store(0);r={};continue;
        }
        if(now-r.stamp>1600)flag.store(0);
        Soar(heldBy,U32(i+1),t);
        if(!f.owner)continue;
        Point p{};
        if(now-r.followAt>1450||FindActor(r.steam)!=f.owner||!::fate_signals::GetPosition(f.owner,p)){
            f.Clear();flag.store(0);continue;
        }
        f.Fly(heldBy,t,p,Heading(f.owner));
        f.bird.Wait(heldBy,f.follow.pose,t);
        // Leave and Dive are explicit events. A delayed event should not create a second eagle.
    }
}
// Frames the 15.6 ms tick gate skips (above 64 fps). The birds in sight move on every frame.
inline void Between(UP p) noexcept {
    if(!p||p!=heldBy||scene!=ReadRewardMap())return;
    const Time t=Clock();
    for(U32 i=0;i<6;++i)Soar(p,i,t);
}
inline Time galeAt{};
inline void Wear(UP p,bool want,Time t) noexcept {
    U8 on=0;if(!p||!Present(p,&Gale,1,&on,nullptr,false))return;
    if(on&&!want)Remove(p,Gale,"hawk-gale",true);
    else if(!on&&want&&t>=galeAt){galeAt=t+400;Apply(p,Gale,"hawk-gale",true);}
}
inline void Reset() noexcept {
    for(U32 i=0;i<6;++i)Ground(i);
    for(auto& x:fastActor)x.store(0);
    for(auto& r:receipts)r={};
    sendNext=pendingEnd=galeAt=0;quick=false;
    AcquireSRWLockExclusive(&sync);gate={};ReleaseSRWLockExclusive(&sync);
}
inline void Frame(UP p,Time now) noexcept {
    const U32 area=ReadRewardMap();
    if(p!=heldBy||scene!=area){Reset();heldBy=p;scene=area;}
    if(!p)return;
    Remote(now);
    const Time t=Clock();
    const U32 ids[]={Card,Signal,Fast};U8 on[3]{};
    if(!Present(p,ids,3,on,nullptr,true))return;
    const bool alive=on[0]&&::fate_signals::Alive(p);
    auto& f=fl[0];
    if(!alive){
        Wear(p,false,t);
        bool flying=f.owner!=0;for(auto& s:sky[0])flying|=s.owner!=0;
        if(flying||quick||pendingEnd){
            quick=false;fastActor[0].store(0);Ground(0);pendingEnd=0;
            AcquireSRWLockExclusive(&sync);gate={};ReleaseSRWLockExclusive(&sync);
            Tell(Event::Clear,t,{});
        }
        return;
    }
    Point body{};if(!::fate_signals::GetPosition(p,body))return;
    const float yaw=Heading(p);
    const bool speed=on[2]!=0;
    if(speed!=quick){
        quick=speed;fastActor[0].store(quick?p:0);Tell(Event::Speed,t,body);
    }
    const bool cast=on[1]!=0;
    if(cast)Remove(p,Signal,"hawk-submit",true);
    Gate g{};Time freeAt=0;
    AcquireSRWLockExclusive(&sync);
    if(gate.queued){g=gate;gate.queued=false;}
    if(cast)gate.Cast(p,area,now);
    freeAt=gate.ready;
    ReleaseSRWLockExclusive(&sync);
    if(g.queued){
        Remove(p,Window,"hawk-use",true);
        if(!f.owner){++castId;f.Start(p,p,area,t,t+WindowMs,body,yaw,true);}   // an open gate always has its bird
        f.Fly(p,t,body,yaw);f.Launch(p,t,body,yaw,g.aim,false);
        Tell(Event::Dive,t,body);
        Depart(0);pendingEnd=0;
    }
    Soar(p,0,t);
    if(cast){
        if(f.owner){f.expiry=t+WindowMs;sendNext=0;}
        else pendingEnd=t+WindowMs;
    }
    if(pendingEnd&&t>=pendingEnd)pendingEnd=0;
    // A skill used during the cooldown keeps its 5 s. The wind rises when a bird can come again.
    if(!f.owner&&pendingEnd&&now>=freeAt){
        ++castId;f.Start(p,p,area,t,pendingEnd,body,yaw,true);
        pendingEnd=0;sendNext=0;
    }
    if(f.owner){
        f.Fly(p,t,body,yaw);
        f.bird.Wait(p,f.follow.pose,t);
        if(t>=f.expiry){
            Tell(Event::Leave,t,body);f.Clear();
        }else if(t>=sendNext){Tell(Event::Follow,t,body);sendNext=t+200;}
    }else if(quick&&t>=sendNext){Tell(Event::Speed,t,body);sendNext=t+650;}
    Wear(p,f.owner&&f.mine,t);
}
} // hawk


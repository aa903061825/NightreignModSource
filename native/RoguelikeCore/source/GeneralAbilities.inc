// Local hero only. Included inside relic_sys, after skillcharge, hp_skill and peers.
namespace general_v1 {
using Time=std::uint64_t;
constexpr U32 First=8974000;
constexpr U32 Bless=First+1, Millicent=First+2, Alexander=First+3, Rennala=First+4,
    Vyke=First+5, Wolf=First+6, Farewell=First+7, Executioner=First+8, Variety=First+10, Arcane=First+11;
constexpr U32 Kill=First+15, Haste=First+16, Dodge=First+17, Empty=First+18, Frenzy=First+19,
    Drink=First+20, Ultimate=First+21, Stance=First+22, FarewellLook=First+24, KinLook=First+25, VykeWard=First+26, VykeResist=First+27, Swing=First+28;
// relics). The card row carries the attack rates; Core holds Glance, a copy of the weapon row at 10 %, beside it. The game rolls every
// stateInfo 2121 row by itself (exe 0x504350: rand 0-99 < row+0x3C6) and leaves those rows out of the normal rates (0x502830).
constexpr U32 Gough=8974130, Glance=8974131, GlanceState=2121;
struct Timer {
    Time ready{};
    bool Fire(Time now,Time interval) noexcept { if(now<ready)return false;ready=now+interval;return true; }
};
struct Runtime {
    UP player{},data{}; bool hub{},low{},dry{},grace{},sampled{};
    Timer heavy{},ultimate{},farewell{};
    Time cleanseUntil{}; Timer cleanse{};

};
inline Runtime rt{};
inline std::atomic<U32> comboEpoch{},costEpoch{};
inline U32 activeSession{},lastRemoval{};
inline Runtime farewellByHero[11]{};
inline U8 lastHero=255;
inline std::atomic<UP> pendingBreak{},pendingHeavy{},dryEvent{};
// JT8: 2/30 s after the last native invulnerable sample on a roll/backstep.
// The two normal hit predicates retain the native bypass for special attacks.
struct DodgeWindow {
    bool inRoll{};Time end{};
    void Sample(bool held,bool jt8,int anim,Time now) noexcept {
        const int a=anim%1000000;
        if(!held){*this={};return;}
        if(jt8){inRoll=a>=27000&&a<28000;end=0;}
        else if(inRoll){end=now+67;inRoll=false;}
    }
};
inline DodgeWindow window{};
inline std::atomic<Time> until{};
inline std::atomic<UP> dodging{};
inline bool Extra(UP p) noexcept {
    return p&&p==dodging.load()&&GetTickCount64()<until.load()&&p==LocalPlayer()&&HasAbility(p,Millicent);
}
inline bool __fastcall EvadeHit(UP p,UP descriptor,U8 mode) {
    jump_cards::Unroll(p);
    if(Fn<bool(__fastcall*)(UP,UP,U8)>(0x3DF380)(p,descriptor,mode)){::style::Evaded(p,descriptor);jump_cards::Avoided(p,descriptor);return true;}
    if(!Extra(p)&&!jump_cards::Leaping(p))return false;
    const UP row=descriptor?Read<UP>(descriptor+0x10):0;
    if(!row||(Read<U8>(row+0x7e,128)&128))return false;
    jump_cards::Avoided(p,descriptor);return true;
}
inline bool __fastcall EvadeLoss(UP p,U8 special) {
    jump_cards::Unroll(p);
    return Fn<bool(__fastcall*)(UP,U8)>(0x3D3E20)(p,special)||(!special&&(Extra(p)||jump_cards::Leaping(p)));
}
inline UP Body(UP p) noexcept {
    const UP mods=Read<UP>(p+0x1B8),h=mods?Read<UP>(mods):0;
    return h && Read<UP>(h+8)==p ? h:0;
}
inline bool Local(UP p) noexcept {return p&&p==LocalPlayer()&&Live(p)&&!Read<U8>(p+0x710,255);}
using AddHealth=void(__fastcall*)(UP,int,U32,U32,float,float,U8);
inline void Health(UP h,int delta) noexcept {
    if(delta)Fn<AddHealth>(0x426130)(h,delta,0,0,0.f,1.f,1);
}
inline void Focus(UP h,int delta) noexcept {
    if(delta)Fn<void(__fastcall*)(UP,int)>(0x4261C0)(h,delta);
}
inline void Energy(UP h,int delta) noexcept {
    if(delta>0)Fn<void(__fastcall*)(UP,int,U8)>(0x4261D0)(h,delta,1);
}
struct Split {int hp,fp;};
constexpr Split Share(int damage,int fp) noexcept {
    if(damage<=0||fp<=0)return {damage,0};
    const int cover=int((std::min)(std::int64_t(damage)*9/10,std::int64_t(fp)*4));
    return {damage-cover,(cover+3)/4};
}
// Intercept the debit itself, after native void/guard decisions. Self-paid HP
// (Vyke, Hoarah, blood casting) uses other call sites, and never spends FP.
inline bool CanSplit(UP p) noexcept {
    // PlayerIns vtable and its exact damage rejection method on this game build.
    const UP vt=Read<UP>(p);
    if(!vt||vt!=imageBase+sinner_native::PlayerVtable)return false;
    const UP target=Read<UP>(vt+0x210);
    if(!target||target!=imageBase+0x66D410)return false;
    MEMORY_BASIC_INFORMATION m{};
    if(!VirtualQuery(reinterpret_cast<void*>(target),&m,sizeof m)||m.State!=MEM_COMMIT||
       (m.Protect&PAGE_GUARD)||!(m.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))return false;
    return true;
}
inline int Debit(UP h,int delta,U32 a) noexcept {
    if(!h||delta>=0||delta==INT_MIN)return delta;
    __try {
        const UP p=Read<UP>(h+8);
        if(!Local(p)||Body(p)!=h||!HasAbility(p,Rennala)||!CanSplit(p))return delta;
        if(Fn<bool(__fastcall*)(UP,U8)>(0x66D410)(p,U8(a)))return delta;
        const int fp=Read<int>(h+0x150,-1);
        const auto part=Share(-delta,fp);
        if(part.fp<=0||Body(p)!=h||Read<int>(h+0x150,-1)!=fp)return delta;
        Focus(h,-part.fp);
        if(Read<int>(h+0x150,-1)!=fp-part.fp)return delta;
        if(fp==part.fp)dryEvent.store(p);
        return -part.hp;
    }__except(EXCEPTION_EXECUTE_HANDLER){return delta;}
}
inline void __fastcall Damage(UP h,int delta,U32 a,U32 b,float x,float y,U8 z) {
    Fn<AddHealth>(0x426130)(h,Debit(h,delta,a),a,b,x,y,z);
}
inline int Combo(int points,int& carry) noexcept {
    if(points<=0||points>1000000)return points;
    const int quarters=points+carry;carry=quarters%4;return points+quarters/4;
}
inline int __fastcall Accum(UP mgr) {
    const int points=Fn<int(__fastcall*)(UP)>(0x505B90)(mgr);
    static thread_local UP prev{};
    static thread_local int carry{};
    static thread_local U32 epoch{};
    const U32 current=comboEpoch.load();
    if(epoch!=current){carry=0;epoch=current;}
    const UP p=Read<UP>(mgr+0x10);
    if(!p||p!=LocalPlayer())return points;
    if(prev!=p){prev=p;carry=0;}
    if(!Local(p)||!HasAbility(p,Dodge)||!HasAbility(p,Millicent)){carry=0;return points;}
    return Combo(points,carry);
}
// HKS act 1001 debits directly. Only the two marked paths bypass the native
// attack cost product. Accumulate fractional stamina so small costs still scale.
inline int Reduced(int amount,int n,double& carry) noexcept {
    if(amount>=0||!n)return amount;
    double cost=-double(amount);
    while(n-->0)cost*=.93;
    cost+=carry;const int whole=int(cost);carry=cost-whole;return -whole;
}
inline void __fastcall ActionCost(UP h,int amount,U8 mode) {
    if(amount<0){
        const UP p=Read<UP>(h+8);
        if(p&&p==LocalPlayer()&&Has(p,8974023)){
            const UP mgr=Read<UP>(p+0x190);int count=0;unsigned limit=0;
            for(UP n=Read<UP>(mgr+8);n&&++limit<=4096;n=Read<UP>(n+0x38))
                if(Read<U32>(n+8)==First&&!(Read<U32>(n+0x68)&0x800c0003))++count;
            static thread_local UP owner{};
            static thread_local double carry=.5;
            static thread_local U32 epoch{};
            if(owner!=p||epoch!=costEpoch.load()){owner=p;carry=.5;epoch=costEpoch.load();}
            amount=Reduced(amount,count,carry);
        }
    }
    Fn<void(__fastcall*)(UP,int,U8)>(0x4261D0)(h,amount,mode);
}
// as unguarded unless it is a perfect guard. 0x43AEA0 / 0x439E80 set [rec+0x2B4] when the hit is guarded (cleared again
// on guard break), then mark stateInfo 606 (707000, just guard) as [rec+0x2C2]&4. Both join at 0x43B1D9 / 0x43A1C7,
// before guard stamina, cut and reaction read 0x2B4. r15 = receiver's damage module ([r15+8] = receiver), r14 = record.
constexpr bool Unguarded(U8 guarded,U8 flags,bool holder) noexcept {return holder&&guarded&&!(flags&4);}
inline void __fastcall Unguard(UP module,UP record) noexcept {
    __try{
        const UP p=Read<UP>(module+8);
        ::style::Met(p,Read<U8>(record+0x2b4)!=0);   // before 米莉森 turns the guard off
        if(Unguarded(Read<U8>(record+0x2b4),Read<U8>(record+0x2c2),Local(p)&&HasAbility(p,Millicent)))
            *reinterpret_cast<U8*>(record+0x2b4)=0;
        if(Read<U8>(record+0x2b4)!=0)jump_cards::Guarded(p);
    }__except(EXCEPTION_EXECUTE_HANDLER){}
}
// Called from the join: keep rax/rcx/rdx/r8-r11 and xmm0-5, Unguard(r15,r14), then replay the covered
// `mov rcx,r15; cmp byte [r14+2B4h],..` so the following je reads the updated flag.
inline void GuardRelay(Code& c,UP target,const U8* tail,std::size_t n){
    c.bytes({0x50,0x51,0x52,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,0x48,0x81,0xec,0x80,0,0,0});
    for(int i=0;i<6;++i)c.bytes({0x0f,0x11,U8(0x44|(i<<3)),0x24,U8(0x20+i*16)});
    c.bytes({0x49,0x8b,0xcf,0x49,0x8b,0xd6,0x48,0xb8});c.u64(target);c.bytes({0xff,0xd0});
    for(int i=0;i<6;++i)c.bytes({0x0f,0x10,U8(0x44|(i<<3)),0x24,U8(0x20+i*16)});
    c.bytes({0x48,0x81,0xc4,0x80,0,0,0,0x41,0x5b,0x41,0x5a,0x41,0x59,0x41,0x58,0x5a,0x59,0x58});
    c.b.insert(c.b.end(),tail,tail+n);c.bytes({0xc3});
}
struct GuardSite { UP at; U8 size,bytes[11]; };
constexpr GuardSite GuardSites[]={
    {0x43B1D9,10,{0x49,0x8b,0xcf,0x41,0x38,0xb6,0xb4,2,0,0}},
    {0x43A1C7,11,{0x49,0x8b,0xcf,0x41,0x80,0xbe,0xb4,2,0,0,0}}};
inline bool Prepare(std::vector<Patch>& patches){
    struct Site { UP at,dest; U8 size,bytes[7]; };
    const UP damage=reinterpret_cast<UP>(&Damage);
    const Site sites[]={
        {0x3F630A,reinterpret_cast<UP>(&ActionCost),5,{0xe8,0xc1,0xfe,2,0}},
        {0x3D3E06,reinterpret_cast<UP>(&EvadeHit),5,{0xe9,0x75,0xb5,0,0}},
        {0x66D419,reinterpret_cast<UP>(&EvadeLoss),5,{0xe8,2,0x6a,0xd6,0xff}},
        {0x50E6A2,reinterpret_cast<UP>(&Accum),5,{0xe8,0xe9,0x74,0xff,0xff}},
        {0x43BFDE,damage,5,{0xe8,0x4d,0xa1,0xfe,0xff}},
        {0x431C47,damage,5,{0xe8,0xe4,0x44,0xff,0xff}},
        {0x431C70,damage,5,{0xe8,0xbb,0x44,0xff,0xff}},
        {0x431E01,damage,5,{0xe8,0x2a,0x43,0xff,0xff}},
        {0x43101F,damage,5,{0xe8,0x0c,0x51,0xff,0xff}},
        {0x4311D7,damage,5,{0xe8,0x54,0x4f,0xff,0xff}},
        {0x431375,damage,5,{0xe8,0xb6,0x4d,0xff,0xff}},
        {0x43F9A9,damage,5,{0xe8,0x82,0x67,0xfe,0xff}},
        {0x440399,damage,5,{0xe8,0x92,0x5d,0xfe,0xff}},
        {0x442966,damage,5,{0xe8,0xc5,0x37,0xfe,0xff}}};
    namespace gate=reward_eligibility::card_ready;
    auto group=[&](unsigned first,unsigned count,U32 bit){
        for(unsigned j=first;j<first+count;++j){
            const auto& s=sites[j];
            if(!ExactGuard(s.at,s.bytes,s.size)){Log("GENERAL_CARDS_GUARD|group=%u|site=%X",bit,U32(s.at));return false;}
        }
        const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBase);
        const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(imageBase+dos->e_lfanew);
        auto page=static_cast<U8*>(NearMemory(imageBase,nt->OptionalHeader.SizeOfImage));if(!page)return false;
        std::vector<Patch> add;size_t off=0;
        for(unsigned j=first;j<first+count;++j){
            const auto& s=sites[j];Code c;
            c.absolute(s.dest);
            memcpy(page+off,c.b.data(),c.b.size());
            auto call=JumpPatch(imageBase+s.at,s.bytes,s.size,reinterpret_cast<UP>(page+off));
            if(!call.address){VirtualFree(page,0,MEM_RELEASE);return false;}
            call.after[0]=s.bytes[0]==0xe9?0xe9:0xe8;add.push_back(call);off+=0x40;
        }
        DWORD old{};
        if(!VirtualProtect(page,0x10000,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,off)){
            VirtualFree(page,0,MEM_RELEASE);return false;
        }
        patches.insert(patches.end(),add.begin(),add.end());gate::mask.fetch_or(bit);
        Log("GENERAL_CARDS_PREPARED|group=%u|sites=%zu",bit,add.size());return true;
    };
    const bool stamina=group(0,1,gate::Stamina);
    auto guards=[&]()->bool{
        for(const auto& s:GuardSites)if(!ExactGuard(s.at,s.bytes,s.size)){Log("GENERAL_CARDS_GUARD|group=unguard|site=%X",U32(s.at));return false;}
        const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBase);
        const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(imageBase+dos->e_lfanew);
        auto page=static_cast<U8*>(NearMemory(imageBase,nt->OptionalHeader.SizeOfImage));if(!page)return false;
        std::vector<Patch> add;size_t off=0;
        for(const auto& s:GuardSites){
            Code c;GuardRelay(c,reinterpret_cast<UP>(&Unguard),s.bytes,s.size);
            memcpy(page+off,c.b.data(),c.b.size());
            auto call=JumpPatch(imageBase+s.at,s.bytes,s.size,reinterpret_cast<UP>(page+off));
            if(!call.address){VirtualFree(page,0,MEM_RELEASE);return false;}
            call.after[0]=0xe8;add.push_back(call);off+=0x100;
        }
        DWORD old{};
        if(!VirtualProtect(page,0x10000,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,off)){
            VirtualFree(page,0,MEM_RELEASE);return false;
        }
        patches.insert(patches.end(),add.begin(),add.end());
        Log("GENERAL_CARDS_PREPARED|group=unguard|sites=%zu",add.size());return true;
    };
    const bool dodge=guards()&&group(1,3,gate::Dodge);
    const bool mana=group(4,10,gate::Mana);
    return stamina&&dodge&&mana;
}
//  a drink costs no HP any more; it only has to be a living holder.
constexpr bool CanDrink(UP h,int hp,int mx) noexcept {return h&&hp>0&&mx>0&&hp<=mx;}
// of the seven ailments every 100 ms for that second (604000-604013, the same rows as 复仇者's ClearMeters).
constexpr U32 VykeCures[]={604000,604001,604002,604003,604004,604005,604006,604007,604008,604009,604010,604011,604012,604013};
inline void Cleanse(UP p) noexcept { for(const U32 id:VykeCures)Apply(p,id,"vyke-cleanse",true); }
inline bool CleanseTick(Runtime& r,Time now) noexcept {
    if(!r.cleanseUntil)return false;
    if(now>=r.cleanseUntil){r.cleanseUntil=0;return false;}
    return r.cleanse.Fire(now,100);
}
inline bool UseFlask(UP p,UP h) noexcept {
    if(!CanDrink(h,Read<int>(h+0x140,-1),Read<int>(h+0x144,-1)))return false;
    Focus(h,(std::max)(0,Read<int>(h+0x154)-Read<int>(h+0x150)));
    Energy(h,Read<int>(h+0x160)-Read<int>(h+0x15C));
    const UP s=skillcharge::Module(p);
    int used=0,cap=0;if(s)skillcharge::GiveOne(s,used,cap);
    Apply(p,Frenzy,"vyke",true);Apply(p,VykeWard,"vyke-ward",true);Apply(p,VykeResist,"vyke-resist",true);
    return true;
}
inline void WolfUltimate(UP p,UP h) noexcept {
    Health(h,Read<int>(h+0x144)/4);
    Energy(h,Read<int>(h+0x160)-Read<int>(h+0x15C));
    Cleanse(p);
}
inline void Shorten(UP s,float seconds) noexcept {
    if(!s)return;
    __try {
        const int cap=Read<std::int8_t>(s+0x21);
        int cur=Read<std::int8_t>(s+0x20);
        const float cd=Read<float>(s+0x28);
        float time=Read<float>(s+0x24);
        if(cur<0||cur>=cap||cap>99||!(cd>0&&cd<=3600&&time>=0&&time<=cd+.25f))return;
        time+=seconds;
        while(cur<cap&&time>=cd){time-=cd;++cur;}
        *reinterpret_cast<std::int8_t*>(s+0x20)=std::int8_t(cur);
        *reinterpret_cast<float*>(s+0x24)=cur==cap?0.f:time;
    }__except(EXCEPTION_EXECUTE_HANDLER){}
}
struct Aid {int hp,fp;float seconds;};
constexpr Aid Amount(int mx,int fp,bool stagger) noexcept {
    return {mx*(stagger?12:6)/100,fp*(stagger?15:8)/100,3.f};
}
inline void Restore(UP p,bool stagger) noexcept {
    if(!Local(p))return;
    const UP h=Body(p);if(!h)return;
    const auto a=Amount(Read<int>(h+0x144),Read<int>(h+0x154),stagger);
    Health(h,a.hp);Focus(h,a.fp);Shorten(skillcharge::Module(p),a.seconds);
    Apply(p,Haste,"ancestral",true);Apply(p,KinLook,"ancestral-look",true);
}
inline bool Nearby(fate_signals::Position a,fate_signals::Position b) noexcept {
    return fate_signals::Valid(a)&&fate_signals::Valid(b)&&fate_signals::Distance2(a,b)<=100.f;
}
// else it would pay again every frame of its 0.4 s. Same node test as the scan in Frame.
inline bool Spent(UP p,U32 id) noexcept { U8 left=1; return Present(p,&id,1,&left,nullptr,true)&&!left; }
inline void Pulse(UP p,bool stagger) noexcept {
    if(!Local(p)||!Has(p,Bless))return;
    Restore(p,stagger);ph::Broadcast(p,stagger?1u:0u);
}
inline bool Receive(std::uint64_t from,const U8* buf,int n,ULONGLONG) noexcept {
    U32 kind{};
    if(!ph::Receipt(from,buf,n,false,kind))return false;
    Restore(LocalPlayer(),kind==1);return true;
}
struct Poise {UP slot{};float value{};U8 broken{};};
inline Poise Before(UP p,UP enemy) noexcept {
    if(!p||!enemy||!HasAbility(p,Bless))return {};
    const UP sa=Read<UP>(Read<UP>(enemy+0x1b8)+0x40);
    if(!sa||Read<UP>(sa+8)!=enemy)return {};
    return {sa,Read<float>(sa+0x10),Read<U8>(sa+0x20)};
}
inline bool Broken(Poise a,Poise b) noexcept {
    return a.slot&&a.slot==b.slot&&a.value>0&&!a.broken&&b.value<=0&&b.broken==1;
}
#include "HeavySources.generated.inc"
inline bool Heavy(U32 attack,UP row) noexcept {
    if(!row||Read<U8>(row+0x7D,1)||quest::ArrowAttack(attack)||
       std::binary_search(std::begin(Projectiles),std::end(Projectiles),attack))return false;
    bool melee=false,heavy=false,art=false;
    for(const unsigned off:{0x4Eu,0x4Fu,0x1C8u,0x1C9u,0x1CAu}){
        const int tag=Read<U8>(row+off,255);
        if(tag==105||tag==113||tag==118||tag==255)return false;
        if(tag==100)heavy=true;
        if(tag==111||tag==112)art=true;
        if(tag==130)melee=true;
    }
    if(quest::SkillAttack(attack)||std::binary_search(std::begin(ArtOrHeavy),std::end(ArtOrHeavy),attack))return true;
    if(quest::SpellAttack(attack))return false;
    if(art)return true;
    if(!melee)return false;
    if(heavy||(attack>=1267300u&&attack<=1267321u))return true; // jump-only Wylder heavy
    const U32 sub=attack%1000;
    return (sub>=100&&sub<120)||(sub>=300&&sub<320)||(sub>=125&&sub<130)||(sub>=325&&sub<330)
        ||(sub>=160&&sub<170)||(sub>=360&&sub<370);
}
inline void Contact(UP p,UP enemy,Poise before,U32 attack,U32 domain,bool hit,Time) noexcept {
    if(!p||p!=LocalPlayer()||!enemy)return;
    if(before.slot&&Broken(before,Before(p,enemy)))pendingBreak.store(p);
    if(!hit||domain!=1||!HasAbility(p,Alexander)||!ut_quake::lookup)return;
    __try {if(Heavy(attack,ut_quake::Row(1,int(attack))))pendingHeavy.store(p);}
    __except(EXCEPTION_EXECUTE_HANDLER){}
}
inline int Distinct(const int* types) noexcept {
    int result=0;
    for(int i=0;i<6;++i){
        const int t=types[i];if(t<=0||t==65535||t==81||t==83||t==85||t==86)continue;
        if(std::find(types,types+i,t)==types+i)++result;
    }
    return result;
}
inline int Count(UP p) noexcept {
    const UP e=Read<UP>(p+recluse_latent::kEquipOffset);
    if(!e||!recluse_latent::EquipAbiOk())return -1;
    int types[6]{};
    for(int i=0;i<6;++i){
        const int id=Read<int>(e+recluse_latent::kEquipIds+4u*i,INT_MIN);
        if(id==INT_MIN)return -1;
        if(id<=0||(U32(id)&0x0fffffffu)==110000u)continue;
        types[i]=recluse_latent::WeaponTypeOf(id);
        if(types[i]<0||types[i]==65535)return -1;
    }
    return Distinct(types);
}
constexpr int Steps(int fp) noexcept {return std::clamp(fp/5,0,200);}
inline float Rate(U32 id,int steps) noexcept {return float(1000+steps*(id==Arcane?3:id==Gough?35:30))*.001f;}
// Immutable row snapshots use separate keys for each effect. Never change global PARAM.
inline UP Snapshot(UP row,U32 id,int steps) {
    static std::unordered_map<int,hp_skill::Row> table;
    const int key=(id==Arcane?1000:id==Gough?2000:0)+steps;
    const auto old=table.find(key);
    if(old!=table.end())return reinterpret_cast<UP>(&old->second);
    hp_skill::Row copy{};memcpy(&copy,reinterpret_cast<const void*>(row),sizeof copy);
    const float k=Rate(id,steps);
    if(id==Variety){copy.bytes[0x160]|=128;copy.bytes[0x161]|=1;} // sorcery and incantation
    for(const size_t offset:hp_skill::Rates)memcpy(copy.bytes+offset,&k,sizeof k);
    try{return reinterpret_cast<UP>(&table.emplace(key,copy).first->second);}catch(...){return 0;}
}
inline void Bind(UP p,UP mgr,UP node,U32 id,int steps) noexcept {
    if(steps<0||!p||!mgr||!node||(Read<U32>(node+0x68,~0u)&0x80000003u))return;
    __try {
        const UP row=Read<UP>(node);
        if(!row||Read<U32>(row+hp_skill::Text)!=id||Read<float>(row+56)==Rate(id,steps))return;
        const UP next=Snapshot(row,id,steps);
        if(next&&Read<U32>(node+8)==id&&Read<UP>(p+0x190)==mgr&&Read<UP>(mgr+0x10)==p&&
           !(Read<U32>(node+0x68,~0u)&0x80000003u))InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(node),
            reinterpret_cast<void*>(next),reinterpret_cast<void*>(row));
    }__except(EXCEPTION_EXECUTE_HANDLER){}
}
// Percent of every live glance row, added up as shown to the player.
inline int Glances(UP mgr) noexcept {
    int sum=0;unsigned guard=0;
    for(UP n=Read<UP>(mgr+8);n&&++guard<=4096;n=Read<UP>(n+0x38)){
        if(Read<U32>(n+0x68,~0u)&0x800c0003u)continue;   // the mask of the native roll
        const UP row=Read<UP>(n);
        if(row&&Read<std::uint16_t>(row+0x156)==GlanceState)sum+=Read<U8>(row+0x3c6);
    }
    return std::min(sum,500);
}
inline void Dynamic(UP p,UP mgr,UP node,U32 id) noexcept {
    if(id==Gough){Bind(p,mgr,node,id,Glances(mgr));return;}
    if(id==Variety){Bind(p,mgr,node,id,Count(p));return;}
    const UP h=Body(p);
    const int fp=h?Read<int>(h+0x154,-1):-1;
    if(fp>=0)Bind(p,mgr,node,id,Steps(fp));
}
inline void Mirror(UP p) noexcept {
    if(!p)return;
    const UP mgr=Read<UP>(p+0x190);if(!mgr||Read<UP>(mgr+0x10)!=p)return;
    unsigned limit=0;
    for(UP n=Read<UP>(mgr+8);n&&++limit<=4096;n=Read<UP>(n+0x38)){
        const U32 id=Read<U32>(n+8);
        if((id==Variety||id==Arcane||id==Gough)&&!(Read<U32>(n+0x68,~0u)&0x80000003u))Dynamic(p,mgr,n,id);
    }
}
inline bool Threshold(Runtime& r,int hp,int mx,Time now,bool grace) noexcept {
    if(grace)r.farewell.ready=0;
    if(mx<=0||hp<=0||hp>mx){r.sampled=false;return false;}
    const bool low=2LL*hp<=mx;
    const bool fire=r.sampled&&low&&!r.low&&r.farewell.Fire(now,180000);
    r.sampled=true;r.low=low;return fire;
}
//  亚历山大的觉悟: damage taken x0.75 (row Swing) while a strong attack or a weapon skill plays, first frame to last. The row stays on this
// machine: only it settles the damage its player takes. Ids mod 1e6, from every hit event of the player TAEs: 3021x / 3221x running, 305xx / 325xx
// standing and charged, 3095x / 3295x special stances, 3123x-3127x / 3323x-3327x jumping, the same with a stance prefix (6305xx ...), and a729's
// follow-up heavies. A bow's strong shot is 328xx, not here. Skills are 40000-44999 (45xxx = spells); a bow's or catalyst's do not count, like
// the stamina this card gives back on hit.
constexpr bool StrongClip(int id) noexcept {
    if(id<0)return false;
    const int a=id%1000000,b=a%100000;
    if(id/1000000==729&&a>=800000&&a<801100)return true;
    if(a/100000==5)return false;   // hero skills and ults
    const int c=b>=32000?b-2000:b;
    return (c>=30210&&c<30230)||(c>=30500&&c<30600)||(c>=30950&&c<30960)||(c>=31230&&c<31280);
}
constexpr bool SkillClip(int id) noexcept {return id>=0&&id%1000000>=40000&&id%1000000<45000;}
constexpr bool RangedType(int type) noexcept {return type==50||type==51||type==53||type==55||type==56||type==57||type==61;}
static_assert(StrongClip(23030500)&&StrongClip(23032515)&&StrongClip(23033230)&&StrongClip(23031270)&&StrongClip(376630505)&&StrongClip(729800002)&&
    !StrongClip(23030000)&&!StrongClip(23030200)&&!StrongClip(23031030)&&!StrongClip(23033281)&&!StrongClip(44032800)&&!StrongClip(-1)&&!StrongClip(900530500)&&!StrongClip(23034500));
static_assert(SkillClip(693040040)&&SkillClip(604040000)&&!SkillClip(404045000)&&!SkillClip(900540010)&&!SkillClip(-1));
// Every playing layer is queued again each frame, so all ten entries count; a finished clip is overwritten within ten frames.
inline bool Swinging(UP p,int& clip) noexcept {
    const UP ta=sinner_invasion::TimeAct(p);if(!ta)return false;
    int skill=-1;
    for(U32 k=0;k<10;++k){
        const int id=Read<std::int32_t>(ta+0x20+k*0x14,-1);
        if(StrongClip(id)){clip=id;return true;}
        if(SkillClip(id))skill=id;
    }
    if(skill<0||RangedType(recluse_latent::ActiveHandWeaponType(p,true)))return false;
    clip=skill;return true;
}
inline void ClearTransient() noexcept {
    window={};dodging=0;until=0;++comboEpoch;++costEpoch;
    pendingBreak=0;pendingHeavy=0;dryEvent=0;
    if(lastHero<11)farewellByHero[lastHero].sampled=false;
}
inline void Frame(UP p,Time now) noexcept {
    const U32 gen=ability_roots::session.load(),gone=ability_roots::farewellRemovals.load();
    if(gen!=activeSession){for(auto& v:farewellByHero)v={};activeSession=gen;rt={};ClearTransient();}
    if(!p||p!=LocalPlayer()){ClearTransient();return;}
    const UP data=LocalData();const bool hub=quest::atHub.load();
    if(!data){ClearTransient();return;}
    const U8 hero=Read<U8>(data+0xc7,255);
    if(hero>10){ClearTransient();return;}
    if(rt.player!=p||rt.data!=data||rt.hub!=hub||hero!=lastHero){
        ClearTransient();rt={};rt.player=p;rt.data=data;rt.hub=hub;lastHero=hero;farewellByHero[hero].sampled=false;
    }
    auto& life=farewellByHero[hero];
    if(gone!=lastRemoval){lastRemoval=gone;life={};}
    if(!Local(p)){ClearTransient();if(Has(p,Kill))Remove(p,Kill,"expired",true);
        if(Has(p,Ultimate))Remove(p,Ultimate,"expired",true);
        if(Has(p,Drink))Remove(p,Drink,"expired",true);
        if(Has(p,Swing))Remove(p,Swing,"expired",true);return;}
    const UP h=Body(p),mgr=Read<UP>(p+0x190);
    if(!h||!mgr||Read<UP>(mgr+0x10)!=p){ClearTransient();return;}
    UP on[29]{},gough=0;bool goughHeld=false,glance=false;unsigned guard=0;
    for(UP node=Read<UP>(mgr+8);node&&++guard<=4096;node=Read<UP>(node+0x38)){
        const U32 id=Read<U32>(node+8);
        if(id==Gough){goughHeld=true;if(!(Read<U32>(node+0x68,~0u)&0x80000003u))gough=node;}
        else if(id==Glance)glance=true;   // a pending node counts too, else it is put on again
        if(id-First<=28u&&((0x107e8dffu>>(id-First))&1u)&&!(Read<U32>(node+0x68,~0u)&0x80000003u))on[id-First]=node;
    }
    const auto remove=[&](U32 id){if(on[id-First])Remove(p,id,"general_end",true);};
    const bool broke=pendingBreak.exchange(0)==p;
    const bool impact=pendingHeavy.exchange(0)==p;
    const bool depleted=dryEvent.exchange(0)==p;
    if(on[10])Dynamic(p,mgr,on[10],Variety);
    if(on[11])Dynamic(p,mgr,on[11],Arcane);
    if(gough){
        if(!glance)Apply(p,Glance,"gough",true);
        Dynamic(p,mgr,gough,Gough);
        static int last=-1;static unsigned logs=0;const int points=Glances(mgr);
        if(points!=last&&logs<60){last=points;++logs;Log("GOUGH|glance=%d|attack=%.3f",points,Rate(Gough,points));}
    }else if(!goughHeld&&glance)Remove(p,Glance,"gough_end",true);
    if(on[8]&&!on[22])Apply(p,Stance,"executioner",true);
    if(!on[8])remove(Stance);
    if(!on[0])++costEpoch;
    if(!on[2]){remove(Dodge);window={};until=0;dodging=0;++comboEpoch;}
    if(on[2] || window.inRoll || window.end){
        const UP action=Read<UP>(Read<UP>(p+0x1b8)+8);
        const int sample=action?int(Read<U8>(action+0x58,255)):255;
        const bool jt8=(sample&2)!=0;
        window.Sample(on[2]!=0&&sample!=255,jt8,jt8?sinner_invasion::AnimNewest(p):-1,now);
        dodging.store(p);until.store(window.end);
    }
    if(on[4]){
        const bool dry=Read<int>(h+0x150)==0;
        if(depleted||(dry&&!rt.dry))Apply(p,Empty,"rennala",true);
        rt.dry=dry;
    }else{rt.dry=false;remove(Empty);}
    if(!on[5]){remove(Frenzy);remove(VykeResist);}
    if(!on[3])rt.heavy={};
    int clip=-1;
    if(on[3]&&Swinging(p,clip)){
        if(!on[28]){
            Apply(p,Swing,"alexander",true);
            static unsigned logs=0;if(logs<60){++logs;Log("ALEXANDER_SWING|clip=%d|on=%u",clip,unsigned(Has(p,Swing)));}
        }
    }else remove(Swing);
    if(!on[6])rt.ultimate={};
    if(!on[7])life.sampled=false;
    if(!Local(p))return;
    if(on[7]){
        const bool grace=shop::FlagOn(relic_cat::kGraceFlag);
        if(Threshold(life,Read<int>(h+0x140),Read<int>(h+0x144),now,grace&&!life.grace)){
            Health(h,Read<int>(h+0x144)-Read<int>(h+0x140));Apply(p,FarewellLook,"farewell",true);
        }
        life.grace=grace;
    }
    if(on[15]){remove(Kill);if(on[1]&&Spent(p,Kill))Pulse(p,false);}
    if(on[1]&&broke)Pulse(p,true);
    if(on[3]&&impact&&rt.heavy.Fire(now,1000))Energy(h,12);
    if(on[20]){remove(Drink);if(on[5]&&UseFlask(p,h)){rt.cleanseUntil=now+1000;rt.cleanse={};}}
    if(CleanseTick(rt,now))Cleanse(p);
    if(on[21]){remove(Ultimate);ph::Cast(p);if(on[6]&&rt.ultimate.Fire(now,20000))WolfUltimate(p,h);}
}
#ifdef NATIVE_SELFTEST
#include "GeneralFixtures.inc"
#endif
} // namespace general_v1

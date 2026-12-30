// Included inside ironeye_triple. Patch only the owner's native HP settlement.
// The enclosing observer keeps the bytes through the notification and restores
// them even during unwinding. Never edit buildup, poise, stamina or HP ticks.
namespace sword_hit {
using namespace draw_sword;
using Point=fate_signals::Position;
#include "DrawSwordAttacks.generated.inc"
inline bool Ranged(U32 attack) noexcept {
    return std::binary_search(std::begin(rangedAttacks),std::end(rangedAttacks),attack);
}
struct Capsule {float height{},radius{}; U32 npc{}; U8 team{};};
inline double Surface(Point p,Point e,Capsule body) noexcept {
    const double x=double(p.x)-e.x,z=double(p.z)-e.z;
    const double half=(std::max)(0.0,0.5*body.height-body.radius);
    const double y=(std::max)(0.0,std::abs(double(p.y)-e.y)-half);
    return (std::max)(0.0,std::sqrt(x*x+y*y+z*z)-body.radius);
}
inline unsigned Rate(double m) noexcept {return float(m)<=5.0f?120u:50u;}
#ifdef NATIVE_SELFTEST
inline UP testRow{};inline bool testCard{};inline Point testSource{},testTarget{};
#endif
inline bool Body(UP actor,Capsule& c) noexcept {
    // Same virtual NpcParam reference as relic_sys::eng::StrongKind.
    UP row{};
#ifdef NATIVE_SELFTEST
    if(testRow)row=testRow;else
#endif
    {
        const auto fn=Read<UP>(Read<UP>(actor)+0x1A0);
        if(!fn)return false;
        __try {
            const UP ref=reinterpret_cast<UP(__fastcall*)(UP)>(fn)(actor);
            if(!ref)return false;
            row=Read<UP>(ref);c.npc=Read<U32>(ref+8);
        } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    if(!row)return false;
    c.height=Read<float>(row+0x14);c.radius=Read<float>(row+0x18);
    c.team=Read<U8>(row+0x133,255);
    return c.team!=255 && c.team!=47 && c.team!=1 && c.team!=2 &&
        c.height>0 && c.height<1000 && c.radius>0 && c.radius<500;
}
inline bool PositionPair(UP player,UP enemy,Point& p,Point& e) noexcept {
#ifdef NATIVE_SELFTEST
    if(testRow){p=testSource;e=testTarget;return true;}
#endif
    return fate_signals::GetPosition(player,p)&&fate_signals::GetPosition(enemy,e);
}
inline bool Held(UP player) noexcept {
#ifdef NATIVE_SELFTEST
    if(testRow)return testCard;
#endif
    return HasAbility(player,Card);
}
inline std::atomic<unsigned> samples{};
inline Contact PrepareHit(UP module,UP attacker,UP hit) noexcept {
    auto* f=OwnerFrame(module,attacker,hit);
    if(!f||f->swordHandled||!attacker||attacker!=LocalPlayer()||!hit)return {};
    f->swordHandled=true;
    const U32 id=Read<U32>(hit+0x40);
    if(!id||id==~0u||Read<U32>(hit+0x44,~0u)!=1)return {};
    const auto v=ReadVictim(module);
    if(!v.valid||v.actor==attacker||v.actor==Read<UP>(Read<UP>(imageBase+0x3C0F0A8)+0x174F0))return {};
    const int amount=Read<int>(hit+0x280);
    if(amount<=0||amount>100000000)return {};
    Capsule body{};
    if(!Body(v.actor,body))return {};
    U32 run{};Snapshot(&run);
    Contact result{run,(std::min)(v.hp,U32(amount)),Ranged(id)};
    if(!Held(attacker))return result;
    Point p{},e{};
    if(!PositionPair(attacker,v.actor,p,e))return result;
    const double meters=Surface(p,e,body);
    const unsigned rate=Rate(meters);
    std::array<int,7> packet{};
    __try{memcpy(packet.data(),reinterpret_cast<const void*>(hit+0x280),sizeof packet);}
    __except(EXCEPTION_EXECUTE_HANDLER){return result;}
    constexpr unsigned damageFields[]={0,3,4,5,6};
    for(auto i:damageFields)if(packet[i]<0||packet[i]>100000000)return result;
    // Preserve the original, even when a preceding card already scaled the hit.
    if(!f->patch.active)f->patch={hit,packet,true};
    for(auto i:damageFields)packet[i]=int((std::int64_t(packet[i])*rate+50)/100);
    __try{for(auto i:damageFields)*reinterpret_cast<int*>(hit+0x280+i*4)=packet[i];}
    __except(EXCEPTION_EXECUTE_HANDLER){Restore(f->patch);return {};}
    result.amount=(std::min)(v.hp,U32(packet[0]));
    if(samples.fetch_add(1,std::memory_order_relaxed)<160)
        Log("DRAW_SWORD_HIT|atk=%u|npc=%u|ranged=%u|radius=%.3f|height=%.3f|dy=%.3f|meters=%.5f|pct=%u|before=%d|after=%d",
            id,body.npc,unsigned(result.ranged),body.radius,body.height,p.y-e.y,meters,rate,amount,packet[0]);
    return result;
}
} // sword_hit

// Owned memory only. Real relays, owner lookup paths, 0x509150 ID reader, rate walk and
// stat consumers. Stubs stand in for engine selection, slot resolution and stat summing.
namespace all_knowing_test {
using namespace all_knowing;
template<class T> inline void Put(UP p, T v) { memcpy(reinterpret_cast<void*>(p), &v, sizeof v); }
template<class T> inline UP Ptr(T& x) { return reinterpret_cast<UP>(&x); }
inline UP other{};
inline UP __fastcall Resolve(UP, int id) { return id == 1 ? other : 0; }
inline void __fastcall Sum(UP m, int* out) {
    for (UP n = Read<UP>(m+8); n; n = Read<UP>(n+0x38)) {
        if (Read<U32>(n+0x68) & 0x800C0003u) continue;
        const UP r = Read<UP>(n);
        out[5] += Read<std::int8_t>(r+0x324); out[6] += Read<std::int8_t>(r+0x325);
    }
}
inline bool __fastcall Accept(UP node, const U8* key, UP owner, int weapon, int slot) {
    const UP row = Read<UP>(node);
    return owner && weapon == -1 && slot == 17 && key[4] == 0x47 && Read<U32>(node+8) != 999 &&
           (key[0] == 3 ? (Read<U8>(row+0x160) & 128) : (Read<U8>(row+0x161) & 1));
}
inline bool __fastcall Reject(UP, int) { return false; }
struct Actor {
    alignas(16) U8 actor[0x600]{}, pg[0x200]{}, mgr[0x20]{}, node[12][0x80]{}, row[12][0x380]{};
    void Init(int slot) {
        Put(Ptr(actor), imageBase + 0x2C307F8); Put(Ptr(actor)+0x190, Ptr(mgr)); Put(Ptr(actor)+0x5A0, Ptr(pg));
        Put(Ptr(pg)+8, slot); Put(Ptr(pg)+0x68, 12); Put(Ptr(pg)+0x48, 25); Put(Ptr(pg)+0x4C, 39);
        Put(Ptr(mgr)+0x10, Ptr(actor)); Put(Ptr(mgr)+8, Ptr(node[0]));
        for (int i = 0; i < 12; ++i) {
            Put(Ptr(node[i]), Ptr(row[i])); Put(Ptr(node[i])+8, 100+i);
            if (i < 11) Put(Ptr(node[i])+0x38, Ptr(node[i+1]));
        }
        row[0][0x324] = 5; row[0][0x325] = 11;
    }
    void Hold(bool on) { Put(Ptr(node[1])+8, on ? Card : 0u); }
    void Boost(int i, int kind, float f) {
        row[i][0x160] = (kind & 1) ? 128 : 0; row[i][0x161] = (kind & 2) ? 1 : 0;
        for (int off : RateField) Put(Ptr(row[i])+off, f);
    }
    bool Is(int a, int b) { const Pair v = Current(Ptr(pg)); return v.intelligence == a && v.faith == b; }
};
inline int Run() {
    unsigned checks = 0;
    auto check = [&](bool ok, const char* name) {
        ++checks; if (!ok) { printf("ALL_KNOWING_FAIL|check=%u|%s\n", checks, name); std::abort(); }
    };
    const UP saved = imageBase;
    const bool was = enabled;
    imageBase = reinterpret_cast<UP>(VirtualAlloc(nullptr,0x3C20000,MEM_RESERVE,PAGE_NOACCESS));
    check(imageBase != 0, "image");
    for (UP at : {UP(0), SumRva, OwnerRva, FilterRva, SpecialRva, UP(selection_abi::hasEffectRva), UP(0x3C0F0A8), UP(0x3C078D0)})
        check(VirtualAlloc(reinterpret_cast<void*>(imageBase+(at&~UP(4095))),4096,MEM_COMMIT,PAGE_EXECUTE_READWRITE)!=nullptr,"page");
    memcpy(reinterpret_cast<void*>(imageBase+selection_abi::hasEffectRva),selection_abi::hasEffectBytes.data(),selection_abi::hasEffectBytes.size());
    fixture::endpoint(SumRva, Ptr(Sum)); fixture::endpoint(OwnerRva, Ptr(Resolve));
    fixture::endpoint(FilterRva, Ptr(Accept)); fixture::endpoint(SpecialRva, Ptr(Reject));
    // Both relays run as emitted, inside tiny test callers preserving the Windows x64 nonvolatiles.
    Code a; a.bytes({0x53,0x48,0x83,0xEC,0x20,0x48,0x8B,0xD9});
    AppendStats(a,Ptr(AfterClamp)); a.bytes({0x48,0x83,0xC4,0x20,0x5B,0xC3});
    memcpy(reinterpret_cast<void*>(imageBase),a.b.data(),a.b.size());
    Code b; b.bytes({0x55,0x48,0x83,0xEC,0x30,0x44,0x0F,0x29,0x6C,0x24,0x20,0x48,0x8B,0xE9,0x44,0x0F,0x28,0xE9});
    Code relay = RateRelay(Ptr(AfterRates),imageBase+0x200);
    check(relay.b.size() <= 0x30 && a.b.size() - 14 + 8*26 + 46 <= 0x110, "near page capacity");
    b.b.insert(b.b.end(),relay.b.begin(),relay.b.end());
    memcpy(reinterpret_cast<void*>(imageBase+0x100),b.b.data(),b.b.size());
    Code tail; tail.bytes({0x0F,0x28,0xC1,0x44,0x0F,0x28,0x6C,0x24,0x20,0x48,0x83,0xC4,0x30,0x5D,0xC3});
    memcpy(reinterpret_cast<void*>(imageBase+0x200),tail.b.data(),tail.b.size());
    FlushInstructionCache(GetCurrentProcess(),nullptr,0);
    enabled = true;
    Actor me{}, peer{};
    me.Init(4); peer.Init(1); other = Ptr(peer.actor);
    alignas(16) static U8 world[0x17500]{};
    UP data[2]{0,Ptr(me.pg)};
    Put(imageBase+0x3C0F0A8,Ptr(world)); Put(Ptr(world)+0x174E8,Ptr(me.actor)); Put(imageBase+0x3C078D0,Ptr(data));
    auto clamp = Fn<void(__fastcall*)(UP)>(0);
    auto rates = Fn<float(__fastcall*)(UP,float)>(0x100);
    Store(Ptr(me.pg),{30,50}); Store(Ptr(peer.pg),{67,42});
    me.Hold(true); clamp(Ptr(me.pg)); clamp(Ptr(peer.pg));
    check(me.Is(50,50) && peer.Is(67,42),"non-host owner and unowned remote");
    peer.Hold(true); clamp(Ptr(peer.pg));
    check(peer.Is(67,67),"remote by exact pg and slot");
    Watch w;
    for (int j = 0; j < 16; ++j) check(w.Poll(Ptr(me.actor)) && me.Is(50,50),"30/50 no feedback");
    me.row[0][0x325] = 1; w.Poll(Ptr(me.actor));
    check(me.Is(40,40),"stat decrease");
    me.row[0][0x324] = 32; w.Poll(Ptr(me.actor));
    check(me.Is(57,57),"reverse winner");
    int stats[8]{}; relic_api::Stats visible{};
    check(ut_burst::Stats(Ptr(me.actor),Ptr(me.pg),stats) && stats[5]==57 && stats[6]==57,"proc stats");
    check(relic_sys::peers::OwnStats(visible) && visible.total[5]==57 && visible.total[6]==57 && visible.base[6]==39,"TStats");
    me.Hold(false);
    check(!w.Poll(Ptr(me.actor)) && me.Is(57,40) && Read<int>(Ptr(me.pg)+0x48)==25,"removal restores raw sum");
    check(FromSources({10,250},{-20,20},true).intelligence==255,"clamp");
    alignas(16) U8 stack[0x300]{};
    const UP f = Ptr(stack)+0x100;
    Put(f+4,19.f); Put(f-0x8C,-1); Put(f+0xC0,17); Put(f+0x10C,U8(0x47));
    auto run = [&](Actor& who, int kind, float value, float coeff=1.f) {
        Put(f-0x10,Ptr(who.mgr)); Put(f+0x108,U8(kind));
        for (int off : Product) Put(f+off,value);
        check(rates(f,coeff)==19.f && Read<U8>(f+0x108)==kind,"displaced load, kind intact");
    };
    auto eq = [&](int element, float expected) { return std::abs(Read<float>(f+Product[element])-expected)<0.000001f; };
    me.Boost(2,1,1.11f); me.Boost(3,2,1.33f);
    run(me,3,1.11f); check(eq(0,1.11f),"no card");
    me.Hold(true);
    run(me,3,1.11f); for(int i=0;i<5;++i) check(eq(i,1.33f),"11% to 33%");
    run(me,4,1.33f); check(eq(0,1.33f),"higher unchanged");
    for(int kind : {0,1,2,5,10}) { run(me,kind,1.11f); check(eq(0,1.11f),"unrelated kind"); }
    me.Boost(4,3,1.2f); me.Boost(5,1,1.8f); me.Boost(6,2,1.9f); me.Boost(7,1,2.f);
    me.row[5][0x13A]=100; me.row[6][0x13B]=48; me.row[7][0x328]=250;
    me.Boost(8,1,5.f); Put(Ptr(me.node[8])+0x68,0x40000u);
    me.Boost(9,1,5.f); Put(Ptr(me.node[9])+8,999u);
    me.Boost(10,1,5.f); Put(Ptr(me.row[10])+0x156,std::uint16_t(123));
    run(me,3,1.11f*1.2f*1.8f*2.f); check(eq(0,1.33f*1.2f*1.8f*2.f),"shared once, 3 tags, inactive and rejected");
    me.Boost(11,1,1.25f); Put(Ptr(me.row[11])+0x1DC,1.f);
    run(me,4,1.33f); check(eq(0,1.11f*1.25f) && eq(4,1.33f),"product beats higher individual, split holy");
    run(me,3,1.11f); check(eq(0,1.11f) && eq(4,1.33f),"only holy needs top up");
    me.row[11][0x259]=2;
    run(me,3,1.11f*1.125f,0.5f); check(eq(0,1.33f),"native per-attack correction");
    me.Hold(false); run(me,3,1.11f); check(eq(4,1.11f),"remove between casts");
    peer.Boost(2,1,1.114f); peer.Boost(3,2,1.115f);
    Put(Ptr(peer.row[2])+0x1DC,1.11f); Put(Ptr(peer.row[3])+0x1DC,1.11f);
    run(peer,3,1.114f); check(eq(1,1.115f) && eq(4,1.114f),"guest copy independent, holy tie");
    peer.Boost(3,0,1.f); run(peer,4,1.f); check(eq(1,1.114f),"unequip between casts");
    peer.Hold(false); run(peer,4,1.f); check(eq(1,1.f),"remote card off");
    enabled=was; other=0;
    VirtualFree(reinterpret_cast<void*>(imageBase),0,MEM_RELEASE); imageBase=saved;
    printf("ALL_KNOWING_SELFTEST_PASS|checks=%u|stats|no_feedback|removal|11_33|products|tags|5_elements|owner_and_copy|real_relays|mock_engine\n",checks);
    return 0;
}
}

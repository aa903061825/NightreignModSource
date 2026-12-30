// 回归基本功 8976020 a full 绝招 gauge stays at 100 %. The game drops what a gain adds past the maximum, so
// c0000.hks cannot see it and the card would stop healing once full. Every gain goes through three places (nightreign.exe 9545e873):
//   0x14048BB90 (module, amount)   0x14048BC60 (module, percent)   0x14048BE60: +rate once a second, rate = 0x140508BE0(chr's effect list)
// The first two are hooked, the third is read off the module's one-second timer (+0x1C). What the maximum cut off heals at the card's own ratio
// through its own heal rows. The gauge itself is never written here. Included inside relic_sys::skillcharge.
namespace b2b {
inline constexpr U32 kCard = 8976020u, kHeal1 = 8976022u;   // 8976022..28 restore 1, 2, 4 .. 64 % HP, FP and stamina
inline constexpr float kPerPoint = 0.2f;                    // c0000.hks ROGUE_GOLD_BACK_TO_BASICS_CONVERSION_RATE
inline constexpr std::uint64_t kGapMs = 150;                // a heal row lives 0.1 s and refuses a second copy of itself
inline constexpr UP AddRva = 0x48BB90, AddPctRva = 0x48BC60, PassiveRva = 0x508BE0;
inline constexpr U8 AddBytes[] = {0x40,0x53,0x48,0x83,0xEC,0x40,0xF6,0x41,0x31,0x04,0x48,0x8B,0xD9,0x0F,0x29,0x7C,0x24,0x20};
inline constexpr U8 AddPctBytes[] = {0x40,0x53,0x48,0x83,0xEC,0x40,0xF6,0x41,0x31,0x04,0x48,0x8B,0xD9,0x0F,0x29,0x74,0x24,0x30};
using AddFn = void(__fastcall*)(UP, float);
inline AddFn addOriginal{}, addPctOriginal{};
inline std::atomic<UP> armed{};       // the local player's module while the card is held and the player is up, else 0
inline std::atomic<float> over{};     // cut-off points (100 = a whole gauge) not turned into healing yet
struct State { float timer{-1.f}, heal{}; bool full{}; std::uint64_t at{}; U32 lines{}; };
inline State st{};
inline float Lost(float cur, float add, float top) noexcept {
    if (!(top > 0.f) || !(add > 0.f) || !(cur >= 0.f) || !std::isfinite(add) || !std::isfinite(cur)) return 0.f;
    const float past = cur + add - top;
    return past > 0.f ? (std::min)(past, top) / top * 100.f : 0.f;
}
inline void Count(UP s, float add, bool percent) noexcept {   // before the gain is written
    if (!s || s != armed.load(std::memory_order_relaxed)) return;
    __try {
        if (*reinterpret_cast<U8*>(s + 0x31) & 4) return;     // the game refuses every change right now
        const float cur = *reinterpret_cast<float*>(s + 0x14), top = *reinterpret_cast<float*>(s + 0x18);
        const float lost = Lost(cur, percent ? add * 0.01f * top : add, top);
        if (lost > 0.f) over.fetch_add(lost);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline void __fastcall AddHook(UP s, float add) noexcept { Count(s, add, false); addOriginal(s, add); }
inline void __fastcall AddPctHook(UP s, float add) noexcept { Count(s, add, true); addPctOriginal(s, add); }
// The one-second gain. True on the frame its timer wrapped while the gauge had already been full.
inline bool PassiveDue(State& t, float timer, bool full) noexcept {
    const bool due = t.timer >= 0.f && timer < t.timer && t.full && full;
    t.timer = timer; t.full = full;
    return due;
}
// Whole percents ready to restore; the rest waits.
inline U32 Take(State& t, float points, std::uint64_t now) noexcept {
    t.heal = (std::min)(t.heal + points * kPerPoint, 127.f);
    if (t.heal < 1.f || now - t.at < kGapMs) return 0;
    const U32 n = static_cast<U32>(t.heal); t.heal -= static_cast<float>(n); t.at = now;
    return n;
}
inline void Frame(UP chr, std::uint64_t now) noexcept {
    const U32 id = kCard; U8 on = 0;
    const UP s = Module(chr);
    if (!s || !Present(chr, &id, 1, &on, nullptr) || !on || Hp(chr) <= 0) {
        armed.store(0); over.store(0.f); st = State{};
        return;
    }
    float timer = -1.f, cur = 0.f, top = 0.f, passive = 0.f;
    __try {
        cur = *reinterpret_cast<float*>(s + 0x14); top = *reinterpret_cast<float*>(s + 0x18); timer = *reinterpret_cast<float*>(s + 0x1C);
        if (PassiveDue(st, timer, top > 0.f && cur >= top))
            passive = Fn<float(__fastcall*)(UP)>(PassiveRva)(*reinterpret_cast<UP*>(chr + 0x190));
    } __except (EXCEPTION_EXECUTE_HANDLER) { passive = 0.f; }
    if (armed.exchange(s) != s) Log("B2B_GAUGE|armed=1|gauge=%.1f|max=%.1f|hooks=%d%d", cur, top, addOriginal ? 1 : 0, addPctOriginal ? 1 : 0);
    const float points = over.exchange(0.f) + Lost(top, passive, top);
    const U32 n = Take(st, points, now);
    for (U32 k = 0; k < 7; ++k) if (n >> k & 1u) Apply(chr, kHeal1 + k, "back-to-basics", true);
    if (n && st.lines < 40) { ++st.lines; Log("B2B_OVERFLOW_HEAL|percent=%u|gauge=%.1f|max=%.1f", n, cur, top); }
}
inline bool Prepare(std::vector<Patch>& patches) noexcept {
    const bool g1 = ExactGuard(AddRva, AddBytes, sizeof AddBytes), g2 = ExactGuard(AddPctRva, AddPctBytes, sizeof AddPctBytes);
    if (!g1 || !g2) { Log("B2B_PREPARE|add=%d|add_percent=%d|guard", g1 ? 1 : 0, g2 ? 1 : 0); return false; }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBase); const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(imageBase + dos->e_lfanew);
    U8* page = static_cast<U8*>(NearMemory(imageBase, nt->OptionalHeader.SizeOfImage)); if (!page) { Log("B2B_PREPARE|near_memory"); return false; }
    const UP at = reinterpret_cast<UP>(page);
    const auto put = [&](UP off, UP rva, const U8* bytes, std::size_t n, UP hook) {   // trampoline at off, relay at off + 0x40
        Code t; t.b.assign(bytes, bytes + n); t.absolute(imageBase + rva + n); memcpy(page + off, t.b.data(), t.b.size());
        Code r; r.absolute(hook); memcpy(page + off + 0x40, r.b.data(), r.b.size());
        return JumpPatch(imageBase + rva, bytes, n, at + off + 0x40);
    };
    const Patch p1 = put(0, AddRva, AddBytes, sizeof AddBytes, reinterpret_cast<UP>(&AddHook));
    const Patch p2 = put(0x80, AddPctRva, AddPctBytes, sizeof AddPctBytes, reinterpret_cast<UP>(&AddPctHook));
    DWORD old = 0;
    if (!p1.address || !p2.address || !VirtualProtect(page, 0x10000, PAGE_EXECUTE_READ, &old)) { Log("B2B_PREPARE|patch_or_protect"); return false; }
    FlushInstructionCache(GetCurrentProcess(), page, 0x100);
    addOriginal = reinterpret_cast<AddFn>(at); addPctOriginal = reinterpret_cast<AddFn>(at + 0x80);
    patches.push_back(p1); patches.push_back(p2);
    Log("B2B_PREPARE|add=1|add_percent=1|rva=%llX,%llX", static_cast<unsigned long long>(AddRva), static_cast<unsigned long long>(AddPctRva));
    return true;
}
#ifdef NATIVE_SELFTEST
inline int testCalls = 0; inline float testAdd = 0.f;
inline void __fastcall TestOriginal(UP s, float add) noexcept { ++testCalls; testAdd = add; float& g = *reinterpret_cast<float*>(s + 0x14); g = (std::min)(g + add, *reinterpret_cast<float*>(s + 0x18)); }
template <class Check> inline void Test(Check&& check) {
    const auto near_ = [](float a, float b) { return std::abs(a - b) < 0.001f; };
    check(near_(Lost(200.f, 10.f, 200.f), 5.f) && near_(Lost(195.f, 10.f, 200.f), 2.5f), "b2b_only_the_part_past_the_maximum");
    check(Lost(100.f, 10.f, 200.f) == 0.f && Lost(200.f, -200.f, 200.f) == 0.f && Lost(0.f, 5.f, 0.f) == 0.f && Lost(200.f, NAN, 200.f) == 0.f, "b2b_no_overflow_no_count");
    alignas(8) U8 mod[0x40]{}; const UP s = reinterpret_cast<UP>(mod);
    auto& cur = *reinterpret_cast<float*>(mod + 0x14); *reinterpret_cast<float*>(mod + 0x18) = 200.f; cur = 200.f;
    const AddFn a = addOriginal, b = addPctOriginal; addOriginal = addPctOriginal = &TestOriginal; over.store(0.f);
    AddHook(s, 10.f); check(over.load() == 0.f && testCalls == 1, "b2b_without_the_card_only_the_native_call");
    armed.store(s);
    AddHook(s, 10.f); check(near_(over.load(), 5.f) && testCalls == 2 && testAdd == 10.f && cur == 200.f, "b2b_amount_counted_and_passed_on");
    AddPctHook(s, 10.f); check(near_(over.load(), 15.f) && testCalls == 3, "b2b_percent_counted");
    AddPctHook(s, -100.f); check(near_(over.load(), 15.f) && testAdd == -100.f, "b2b_a_drain_is_not_counted");
    mod[0x31] = 4; cur = 200.f; AddHook(s, 10.f); check(near_(over.load(), 15.f), "b2b_locked_gauge_not_counted");
    armed.store(0); over.store(0.f); addOriginal = a; addPctOriginal = b;
    State t{};
    check(!PassiveDue(t, .2f, true) && !PassiveDue(t, .9f, true) && PassiveDue(t, .1f, true) && !PassiveDue(t, .3f, true), "b2b_passive_once_a_second");
    t = State{}; PassiveDue(t, .9f, false); check(!PassiveDue(t, .1f, true), "b2b_passive_that_filled_it_is_not_overflow");
    t = State{}; U32 total = 0; std::uint64_t now = 1000;
    for (int i = 0; i < 600; ++i, now += 16) total += Take(t, 1.f, now);
    check(total >= 118 && total <= 120, "b2b_600_points_heal_120");
    t = State{}; check(Take(t, 50.f, 1000) == 10 && Take(t, 5.f, 1050) == 0 && Take(t, 0.f, 1200) == 1, "b2b_a_row_is_not_repeated_while_it_lives");
}
#endif
}  // namespace b2b

// v74 强化射击 (NF-8340000): every copy keeps its own attack row, the falloff row is one, from the best grade worn.
namespace relic_shoot_fixtures {
inline int Run() {
    using namespace relic_sys;
    const int line = LineIndex("NF-8340000"), cls = LineIndex("NF-7330000"); if (line < 0 || cls < 0) return 1;
    const Axis& ax = kAxis[kLine[line].a]; if (kLine[line].eff != EffAxis || ax.kind != AxCopy || ax.n != 6) return 2;
    static const int want[6] = {6, 8, 12, 14, 16, 18};
    for (int g = 0; g < 6; ++g) if (kVal2[line * 6 + g] != want[g] * 2 || kAxVals[ax.off + g] != want[g] * 2 || kVal2[cls * 6 + g] != want[g] * 2) return 3;
    const Store saved = store; const Tree savedTree = tree; const auto savedRoom = legalRoom.load();
    tree = Tree{}; legalRoom = 0;
    auto rows = [&](std::initializer_list<int> grades, U32& atk, U32& dist) {
        store = Store{}; U32 uid = 0;
        for (int g : grades) {
            Rec r{}; r.uid = ++uid; r.grade = static_cast<U8>(g); r.line[0] = r.line[1] = r.line[2] = -1; r.line[1] = static_cast<short>(line);
            store.relics.push_back(r); store.equip[0][store.active[0] % kVessels][uid - 1] = uid;
        }
        Want w{}; Compute(0, w); atk = 0; dist = 0; U32 nDist = 0;
        for (U32 i = 0; i < w.n; ++i) {
            if (w.ids[i] >= ax.base && w.ids[i] < ax.base + 36) ++atk;
            if (w.ids[i] >= kShootDistRow && w.ids[i] < kShootDistRow + 3) { ++nDist; dist = w.ids[i] - kShootDistRow + 1; }
        }
        return nDist <= 1;
    };
    int bad = 0; U32 a = 0, d = 0;
    for (int g = 1; g <= 6 && !bad; ++g) if (!rows({g}, a, d) || a != 1 || d != static_cast<U32>((g + 1) / 2)) bad = 10 + g;
    if (!bad && (!rows({}, a, d) || a || d)) bad = 20;
    if (!bad && (!rows({6, 6, 6, 6, 6, 6}, a, d) || a != 6 || d != 3)) bad = 21;
    if (!bad && (!rows({1, 4, 2}, a, d) || a != 3 || d != 2)) bad = 22;
    store = saved; tree = savedTree; legalRoom = savedRoom;
    if (bad) { printf("RELIC_SHOOT_FIXTURE_FAIL|%d|atk=%u|dist=%u\n", bad, a, d); return bad; }
    printf("RELIC_SHOOT_SELFTEST_PASS|values=6,8,12,14,16,18|falloff=30,30,40,40,50,50|best_only\n");
    return 0;
}
}  // namespace relic_shoot_fixtures

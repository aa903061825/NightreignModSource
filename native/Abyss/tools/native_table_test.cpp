// tables; old copies stay readable next to them, like the regulation the game loaded first.
// usage: AbyssNativeTableTests <regulation-bin dir>
#include <windows.h>
#include "param_patch.h"
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>
using namespace abyss;
namespace {
int checks = 0;
void Check(bool ok, const char* what) { ++checks; if (!ok) throw std::runtime_error(what); }

struct Copy {
    std::vector<uint8_t> original;
    uint8_t* data = nullptr;
    explicit Copy(const std::vector<uint8_t>& bytes) : original(bytes) {
        data = static_cast<uint8_t*>(VirtualAlloc(nullptr, bytes.size(), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!data) throw std::runtime_error("allocation failed");
        memcpy(data, bytes.data(), bytes.size());
    }
    Copy(Copy&& o) noexcept : original(std::move(o.original)), data(o.data) { o.data = nullptr; }
    ~Copy() { if (data) VirtualFree(data, 0, MEM_RELEASE); }
    bool Untouched() const { return !memcmp(data, original.data(), original.size()); }
};
using Set = std::vector<Copy>;
bool Untouched(const Set& s) { for (const auto& c : s) if (!c.Untouched()) return false; return true; }

const char* const kNames[] = {"SpEffectParam", "ChaosMatchingCorrectParam", "ChaosMatchingMutationCategoryParam", "LotResultPlayAreaParam",
    "ItemLotParam_enemy", "SessionRewardByModeRankParam", "ShopLineupParam", "GameSystemCommonParam", "NpcThinkParam"};
uint8_t* repository[9]{};
bool usable = true;
bool Lookup(int t, uint8_t*& base) { base = nullptr; if (!usable) return false; base = t >= 0 && t < 9 ? repository[t] : nullptr; return true; }
void Point(Set& s) { for (int t = 0; t < 9; ++t) repository[t] = s[size_t(t)].data; }
void Clear() { for (auto& p : repository) p = nullptr; }
Layers Strong() { Layers l{}; for (size_t i = 0; i < kOptionCount; ++i) l[i] = MaxLayer(i); return l; }
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    try {
        std::vector<std::vector<uint8_t>> files;
        for (const char* name : kNames) {
            std::ifstream in(std::filesystem::path(argv[1]) / (std::string(name) + ".param"), std::ios::binary | std::ios::ate);
            if (!in) throw std::runtime_error(std::string("input PARAM missing: ") + name);
            std::vector<uint8_t> b(size_t(in.tellg()));
            in.seekg(0);
            in.read(reinterpret_cast<char*>(b.data()), std::streamsize(b.size()));
            files.push_back(std::move(b));
        }
        auto load = [&] { Set s; for (const auto& f : files) s.emplace_back(f); return s; };
        {
            ParamPatcher::nativeLookup = Lookup;
            Set first = load(), second = load(); Point(first);
            ParamPatcher h;
            Check(h.Locate() && h.Apply(Strong(), false, 117), "staged departure");
            repository[0] = second[0].data; repository[1] = nullptr;
            Check(h.FollowMoved() && !h.Applied() && !h.Located(), "pending first wave");
            repository[1] = second[1].data;
            Check(h.Locate() && !h.Applied(), "pending located");
            repository[2] = second[2].data;
            Check(h.FollowMoved() && h.Located() && !h.Applied(), "second wave must not self-authorize");
            Check(!h.ResumePrepared(118, Strong(), {}), "other serial");
            const bool resumed = h.ResumePrepared(117, Strong(), {});
            printf("66-PREPARED same_request=%d\n", int(resumed));
            Check(resumed && h.Applied() && !second[0].Untouched(), "second relocation dropped the prepared request");
            h.Restore();
            Check(!h.ResumePrepared(117, Strong(), {}), "cancelled request reused");
            Clear();
            ParamPatcher::nativeLookup = ParamPatcher::NativeTable;
        }
        // A reconnect can prove a different curse on exactly the same seven transmitted layer values.
        // Reproduce the native entry with the tables in the same place, also test switching back after a move.
        {
            ParamPatcher::nativeLookup = Lookup;
            Set one = load(), two = load(); Point(one);
            ParamPatcher x;
            abyss_curse::Spec a{}, b{};
            a.on = b.on = true;
            a.tiers[abyss_curse::Boss] = 1;
            b.tiers[abyss_curse::Inflation] = 1;
            const auto layers = abyss_curse::DerivedLayers(a.tiers);
            Check(layers == abyss_curse::DerivedLayers(b.tiers) && !(a == b), "fixture: distinct curses");
            x.SetCurse(a);
            Check(x.Locate() && x.Apply(layers, false) && one[6].Untouched(), "fixture: previous run");
            x.SetCurse(b); // the desired config changed before the poll applied it
            std::string detail;
            const auto applied = x.PrepareWorld(true, layers, b, false, 1500, detail);
            Check(applied == ParamPatcher::NativeApply::Applied, "same layers hid a changed curse");
            Check(x.PrepareWorld(true, layers, b, false, 0, detail) == ParamPatcher::NativeApply::Already, "identical world reapplied");
            Check(x.PrepareWorld(true, layers, b, true, 0, detail) == ParamPatcher::NativeApply::Applied, "day change missed");
            Check(x.PrepareWorld(false, layers, a, false, 0, detail) == ParamPatcher::NativeApply::Already, "unproven change applied");
            const bool correct = x.Applied() && !one[6].Untouched() && x.CurseShopRows() > 0;
            printf("same_layers: applied=%u shop=%zu expected_nonzero=1\n", unsigned(x.Applied()), x.CurseShopRows());
            x.Restore();
            x.SetCurse({});
            Check(x.Apply(Strong(),false), "first table");
            const double once=x.ActualWritten().health;
            Point(two); Check(x.FollowMoved() && x.Applied(), "second table");
            Point(one); Check(x.FollowMoved(), "first table returns");
            const double twice=x.ActualWritten().health;
            x.Restore();
            printf("A-B-A: once=%.6f back=%.6f restored=%u\n",once,twice,unsigned(Untouched(one)));
            Check(correct, "world reused the previous curse under identical layers");
            Check(once == twice && Untouched(one), "the same table was scaled twice or did not restore");
            x.SetCurse(b);
            Check(x.Apply(layers, false), "curse on first table");
            const auto price = std::vector<uint8_t>(one[6].data,one[6].data+one[6].original.size());
            repository[6] = two[6].data;
            Check(x.FollowMoved() && x.Applied(), "shop move failed");
            repository[6] = one[6].data;
            Check(x.FollowMoved() && x.Applied() && !memcmp(one[6].data,price.data(),price.size()), "shop price scaled twice");
            x.Restore();
            Check(Untouched(one), "returning shop not restored");
            ParamPatcher::nativeLookup = ParamPatcher::NativeTable;
        }
        {
            ParamPatcher::nativeLookup = Lookup;
            bool clean = true;
            for (int mode = 0; mode < 3; ++mode) {
                Set first = load(), second = load();
                ParamPatcher p;
                Point(first);
                abyss_curse::Spec c{}; c.on = true;
                c.tiers[abyss_curse::Inflation] = c.tiers[abyss_curse::HardRevive] = c.tiers[abyss_curse::Charm] = 1;
                const auto layers = abyss_curse::DerivedLayers(c.tiers);
                p.SetCurse(c);
                Check(p.Locate() && p.Apply(layers, false), "optional fixture");
                Check(!first[6].Untouched() && !first[7].Untouched() && !first[8].Untouched(), "all three curses written");
                Point(second);
                Check(p.FollowMoved() && p.Applied(), "optional second load");
                p.Restore();
                Check(Untouched(second) && !first[6].Untouched(), "only the active copy may be restored");
                p.SetCurse({});
                if (mode == 0) Point(first);
                else for (int i = 6; i <= 8; ++i) repository[i] = first[i].data;
                if (mode < 2) p.FollowMoved();
                else Check(p.Apply(Strong(), false), "new run without curses");
                const bool ok = first[6].Untouched() && first[7].Untouched() && first[8].Untouched();
                printf("66-RETURN mode=%d shop=%d revive=%d chase=%d\n", mode,
                     int(first[6].Untouched()),int(first[7].Untouched()),int(first[8].Untouched()));
                clean = clean && ok;
                p.Restore();
            }
            Clear();
            ParamPatcher::nativeLookup = ParamPatcher::NativeTable;
            Check(clean, "returned copies still carry the previous run's optional curses");
        }
        // The real lookup in a program that is not the game: refused, so the old search still runs there.
        uint8_t* none = nullptr;
        Check(!ParamPatcher::NativeTable(0, none) && !none, "another program was taken for the game");

        ParamPatcher::nativeLookup = Lookup;
        Set old = load(), live = load();   // old: the first load, still readable for good
        ParamPatcher p;
        Clear();
        const ULONGLONG t0 = GetTickCount64();
        Check(!p.Locate() && !p.Located(), "found tables before the game loaded them");
        Check(GetTickCount64() - t0 < 200, "searched memory although the repository can be read");
        Check(p.Report().find("SpEffectParam not loaded") != std::string::npos, "the report does not name the missing table");

        // The two loads are both in memory: only the one the game reads counts, whichever lies lower.
        for (Set* now : {&old, &live}) {
            Point(*now);
            ParamPatcher q;
            Check(q.Locate() && q.Apply(Strong(), false), "tables of the repository not taken");
            Check(Untouched(now == &old ? live : old), "wrote to a table the game does not read");
            Check(!(*now)[0].Untouched(), "wrote nothing to the table the game reads");
            q.Restore();
            Check(Untouched(*now) && q.LastRestoreSkipped() == 0, "restore left something behind");
        }

        // The search in memory (still used for another game build) takes the same copy whichever one the game reads: with one of
        // the two it writes to a table nobody reads. That is what the repository is for.
        bool wrong[2]{};
        for (int k = 0; k < 2; ++k) {
            Set& now = k ? live : old; Set& other = k ? old : live;
            Point(now); usable = false;
            ParamPatcher q;
            Check(q.Locate() && q.Apply(Strong(), false), "the search found nothing");
            wrong[k] = !other[0].Untouched() && now[0].Untouched();
            q.Restore(); usable = true;
            Check(Untouched(now) && Untouched(other), "restore after the search left something behind");
        }
        Check(wrong[0] != wrong[1], "the search can tell the two loads apart after all");
        printf("search: wrong copy when the game reads the first load=%d, the second load=%d\n", wrong[0], wrong[1]);

        // Two of them not loaded again yet: no 6/6, nothing written, and complete a moment later.
        Point(live);
        repository[1] = nullptr; repository[4] = nullptr;
        Check(!p.Locate() && !p.Apply(Strong(), false) && Untouched(live), "half loaded tables were used");
        Point(live);
        Check(p.Locate() && p.Located(), "complete tables not taken");

        // The game loads the regulation again in the middle of a run (into a session): the written tables are given up, the
        // new ones get the strength with the next poll, the old ones are not written again.
        Check(p.Apply(Strong(), false) && p.Applied(), "apply failed");
        Check(!p.FollowMoved() && p.Applied(), "tables that did not move were given up");
        Set next = load();
        const auto written = std::vector<uint8_t>(live[0].data, live[0].data + live[0].original.size());
        Clear();
        Check(!p.FollowMoved() && p.Applied(), "gave up between two loads");
        Point(next);
        Check(p.FollowMoved() && p.Located() && p.Applied(), "a move went unnoticed");
        Check(!next[0].Untouched() && !next[2].Untouched() && p.AppliedAs(Strong()) && !p.AppliedAs(Layers{}), "the strength did not come along at once");
        {   // exactly what a fresh apply writes, for the same part of the run
            Set fresh = load(); ParamPatcher q; Point(fresh);
            Check(q.Locate() && q.Apply(Strong(), false), "reference failed");
            for (int t = 0; t < 6; ++t) Check(!memcmp(fresh[size_t(t)].data, next[size_t(t)].data, next[size_t(t)].original.size()), "the moved strength differs");
            Point(next);
        }
        Check(!p.FollowMoved(), "moved twice");
        Check(p.Apply(Strong(), true) && p.Applied() && !next[0].Untouched(), "the new tables did not take the next day");
        Check(!memcmp(live[0].data, written.data(), written.size()), "the given up table was written again");
        p.Restore();
        Check(Untouched(next) && !p.Applied(), "restore after a move left something behind");

        // The host has written and waits for the others. The game reloads two of the tables, one after the other.
        {
            ParamPatcher host; Set extra = load();
            Point(next);
            Check(host.Locate() && host.Apply(Strong(), false, 71), "prepare failed");
            repository[0] = old[0].data; repository[1] = nullptr;
            Check(host.FollowMoved() && !host.Applied() && !host.Located(), "half moved tables stayed armed");
            Check(!host.Locate() && old[0].Untouched(), "wrote with a table missing");
            repository[1] = old[1].data;
            Check(host.Locate() && !host.Applied(), "the last table came back unnoticed");
            Check(!host.ResumePrepared(72, Strong(), {}) && !host.ResumePrepared(71, Layers{}, {}) && old[0].Untouched(), "another departure took the pending write");
            Check(host.ResumePrepared(71, Strong(), {}) && host.Applied() && host.AppliedAs(Strong()) && !old[0].Untouched(), "the same departure could not write again");
            Check(!host.ResumePrepared(71, Strong(), {}), "written twice");
            host.Restore();
            Check(old[0].Untouched() && old[1].Untouched(), "restore after the second write left something behind");
            // The second time the table that comes back is the one already written: once more its own values, then the strength once.
            Check(host.Apply(Strong(), false, 72), "second departure failed");
            const auto once = std::vector<uint8_t>(old[1].data, old[1].data + old[1].original.size());
            repository[0] = extra[0].data; repository[1] = nullptr;
            Check(host.FollowMoved() && !host.Applied(), "second half move stayed armed");
            repository[1] = old[1].data;
            Check(host.Locate() && host.ResumePrepared(72, Strong(), {}) && !memcmp(old[1].data, once.data(), once.size()), "a returning table was scaled twice");
            host.Restore();
            Check(old[1].Untouched() && extra[0].Untouched(), "restore after the return left something behind");
            Point(next);
            Check(host.Locate() && !host.ResumePrepared(72, Strong(), {}) && Untouched(next), "a cancelled departure wrote again");
        }

        // A move that only Apply sees (arming, the native roll): it takes the new tables itself.
        Set last = load();
        Check(p.Apply(Strong(), false), "apply failed before the last move");
        Point(last);
        Check(p.BeforeNativeRoll(Strong(), false) && !last[0].Untouched() && !last[2].Untouched(), "the native roll did not follow the tables");
        Point(next);   // and a restore after another move must not write anywhere
        const auto rows = std::vector<uint8_t>(next[0].data, next[0].data + next[0].original.size());
        p.Restore();
        Check(!memcmp(next[0].data, rows.data(), rows.size()), "restore wrote old rows into other tables");

        // The curse's extra tables come from the repository too.
        Set full = load();
        Point(full);
        ParamPatcher c;
        abyss_curse::Spec spec{};
        spec.on = true;
        for (auto& tier : spec.tiers) tier = 1;
        c.SetCurse(spec);
        Check(c.Locate(), "tables for the curse not found");
        const bool cursed = c.Apply(Strong(), false);
        printf("curse: applied=%d shop=%zu system=%d think=%zu\n", cursed, c.CurseShopRows(), c.CurseSystemWritten(), c.CurseThinkRows());
        Check(cursed && c.CurseShopRows() > 0 && c.CurseSystemWritten() && c.CurseThinkRows() > 0, "an extra table was not taken");
        c.Restore();
        Check(Untouched(full), "the curse left something behind");

        // One table moves alone, or the curse's own table comes late: the strength is whole again without a poll.
        Set part = load();
        Check(c.Apply(Strong(), false) && c.CurseShopRows() > 0, "curse for the partial moves");
        const size_t shopRows = c.CurseShopRows();
        repository[6] = part[6].data;
        Check(c.FollowMoved() && c.Applied() && c.CurseShopRows() == shopRows && !part[6].Untouched(), "the shop moved alone");
        repository[2] = part[2].data;
        Check(c.FollowMoved() && c.Applied() && !part[2].Untouched(), "a managed table moved alone");
        c.Restore();
        Check(part[2].Untouched() && part[6].Untouched() && full[0].Untouched() && c.LastRestoreSkipped() == 0, "partial moves left something behind");
        Point(full); full[2].data[0] = full[2].data[0];
        memcpy(full[2].data, full[2].original.data(), full[2].original.size()); memcpy(full[6].data, full[6].original.data(), full[6].original.size());
        repository[6] = nullptr;
        ParamPatcher late;
        late.SetCurse(spec);
        Check(late.Locate() && late.Apply(Strong(), false) && late.CurseShopRows() == 0 && !late.FollowMoved(), "without the shop table");
        repository[6] = full[6].data;
        Check(late.FollowMoved() && late.Applied() && late.CurseShopRows() == shopRows && !late.FollowMoved(), "the shop table came late");
        // Someone else changes a row of a table that stays while another moves: never our strength twice.
        const auto at = size_t(*reinterpret_cast<uint64_t*>(full[6].data + 0x48));
        const auto shop = std::vector<uint8_t>(full[6].data, full[6].data + full[6].original.size());
        full[6].data[at] ^= 1;
        repository[2] = part[2].data;
        const bool refused = late.FollowMoved() && !late.Applied();
        Check(refused || !memcmp(shop.data() + at + 1, full[6].data + at + 1, 64), "a changed row got the strength twice");
        late.Restore();
        full[6].data[at] = full[6].original[at];
        // The lock is held for a moment while the world is about to be generated.
        {
            Set again = load(); ParamPatcher b; Point(again);
            Check(b.Locate() && b.Apply(Strong(), false), "lock fixture");
            Set after = load(); Point(after);
            Check(b.FollowMoved(1500) && b.Applied() && !after[2].Untouched(), "waited for");
            b.Restore();
        }
        memcpy(full[6].data, full[6].original.data(), full[6].original.size());
        Point(full);

        // A regulation of another version: named, not searched for.
        full[4].data[0x40] ^= 1;
        for (int i = 0; i < *reinterpret_cast<uint16_t*>(full[4].data + 0xA); ++i) {
            auto* id = reinterpret_cast<uint32_t*>(full[4].data + 0x40 + size_t(i) * 24);
            if (*id == 21400000u) *id = 21399999u;
        }
        ParamPatcher w;
        Check(!w.Locate() && w.Report().find("ItemLotParam_enemy refused") != std::string::npos, "a foreign table was taken");
        printf("{\"status\":\"PASS\",\"checks\":%d}\n", checks);
        return 0;
    } catch (const std::exception& e) {
        printf("{\"status\":\"FAIL\",\"checks\":%d,\"what\":\"%s\"}\n", checks, e.what());
        return 7;
    }
}

#include <cstdio>
#include <cstdlib>
#include <random>
#include "plan_fill.h"
#include "abyss_run_store.h"
#include "must_room.h"
#include <winhttp.h>
// Force WinHTTP to fail before opening a handle. Exercise the same worker the page polls.
#define WinHttpCrackUrl(...) FALSE
#include "plan_net.h"
#undef WinHttpCrackUrl
static void Check(bool, const char*);
static void OfflinePlans(const std::filesystem::path& root) {
    auto ini = (root / L"plans-test.ini").wstring();
    std::wstring file = ini + L".cache";
    auto setup = [&](const char* key) {
        std::ofstream o(ini, std::ios::binary);
        o << "[Plans]\r\nenabled=1\r\nsite=https://example.invalid\r\npass=test\r\nexpires=4102444800\r\ncache=" << key << "\r\n";
    };
    auto post = [&](const wchar_t* route, std::string expected, int status) {
        plan_net::Post p;
        Check(p.Start(plan_net::ReadLink(ini), route, "{}"), "worker started");
        for (int i = 0; i < 500 && p.Busy(); ++i) Sleep(2);
        std::string reply;
        Check(p.Take(&reply) == status && reply == expected, "offline account rows and status");
    };
    const char* key = "12345678901234567890123456789012";
    setup(key);
    { std::ofstream o(file, std::ios::binary); o << key << "\nf\tABC\tfav\n"; }
    post(L"game", "f\tABC\tfav\n", 200);
    post(L"save", "", 0);
    setup("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
    post(L"game", "", 0);
    setup("");
    post(L"game", "", 0);
    setup(key);
    { std::ofstream o(file, std::ios::binary); o << key << "\n" << std::string(262145,'x'); }
    post(L"game", "", 0);
    std::filesystem::remove(file); std::filesystem::remove(ini);
}

static int checks = 0;
static void Check(bool ok, const char* what) { ++checks; if (!ok) { std::printf("PLAN_POINTS_FAIL %d %s\n", checks, what); std::exit(1); } }

static relic_api::Rec Relic(unsigned uid, int a, int b, int c, int grade = 6) {
    relic_api::Rec r{};
    r.uid = uid; r.grade = std::uint8_t(grade); r.engine = 0xFF;
    r.line[0] = std::int16_t(a); r.line[1] = std::int16_t(b); r.line[2] = std::int16_t(c);
    for (auto& t : r.tune) t = -1;
    return r;
}
static plan::Plan Of(std::initializer_list<relic_api::Rec> set) {
    plan::Plan p; int s = 0;
    for (const auto& r : set) { p.relic[s].on = true; p.relic[s].rec = r; p.relic[s].rec.uid = 0; ++s; }
    return p;
}

static void Plans() {
    const auto a = Relic(3, 21, 48, 49), b = Relic(4, 31, 57, 60), x = Relic(1, 21, 48, 57), y = Relic(2, 31, 49, 58);
    const auto p = Of({a, b});
    auto f = plan::Solve(p, {x, y, a, b});   // from an empty vessel X, Y came first and no single swap improves on 5 of 6
    Check(f.lines == 6 && f.full == 6, "the player's own set is found");
    Check(f.uid[0] == 3 && f.uid[1] == 4, "each in its socket");
    auto turned = b; turned.line[1] = 60; turned.line[2] = 57;
    f = plan::Solve(p, {x, y, a, turned});
    Check(f.full == 6, "the numbers may stand the other way round");
    f = plan::Solve(p, {x, y, a});
    Check(f.full == 5 && f.uid[0] && f.uid[1], "one is gone: still the best that is left");
    auto low = b; low.grade = 3;
    f = plan::Solve(p, {x, y, a, low});
    Check(f.full >= 4, "a lower one is no copy of the planned relic");
    auto bad = b; bad.flags = relic_api::FlagBad;
    f = plan::Solve(p, {x, y, a, bad});
    Check(f.uid[0] != 4 && f.uid[1] != 4, "never an irregular one");
    auto variant = b; variant.var[0] = 1;
    f = plan::Solve(p, {x, y, a, variant});
    Check(f.full < 6, "another variant is another line");
    auto open = p; open.relic[1].rec.line[2] = -1;
    f = plan::Solve(open, {x, y, a, b});
    Check(f.lines == 5 && f.full == 5, "a line left open takes anything");
    auto twice = Of({Relic(5, 21, 48, 49, 4), Relic(6, 21, 57, 60, 6)});   // one line planned twice, the lower one matters more
    twice.relic[0].imp[0] = plan::ImpHigh; twice.relic[1].imp[0] = plan::ImpLow;
    f = plan::Solve(twice, {Relic(6, 21, 57, 60, 6), Relic(5, 21, 48, 49, 4)});
    Check(f.full == 6 && f.low == 0, "the lower line does not use up the higher one");
    const std::uint32_t keep[plan::kSockets] = {3, 4};
    f = plan::Solve(p, {x, y, a, b}, keep);
    Check(f.full == 6 && f.uid[0] == 3 && f.uid[1] == 4, "already in the vessel");
    {   // the same lines on different 品阶: a low planned relic must not use up the high copy (review )
        const auto A = Relic(1, 1, 48, 61, 2), B = Relic(2, 0, 58, 61, 2), X = Relic(3, 0, 48, 61, 4), Y = Relic(4, 1, 48, 58, 4), C = Relic(5, 0, 58, 61, 4), D = Relic(6, 1, 48, 61, 4);
        f = plan::Solve(Of({A, B, C, D}), {A, B, X, Y, C, D});
        Check(f.lines == 12 && f.full == 12 && f.uid[0] == 1 && f.uid[1] == 2 && f.uid[2] == 5 && f.uid[3] == 6, "the four planned ones, each in its place");
        f = plan::Solve(Of({A, B, C, D}), {B, X, Y, C, D});
        Check(f.full >= 11 && f.uid[1] == 2 && f.uid[2] == 5 && f.uid[3] == 6, "one of them is gone: the others stay");
    }
    {   // others cover every line as well: still the planned ones
        const auto z = Relic(9, 31, 49, 60);
        f = plan::Solve(p, {x, z, a, b});
        Check(f.full == 6 && f.uid[0] == 3 && f.uid[1] == 4, "the player's own set before an equal one");
    }
    // Any six relics the player has make a plan that comes back whole.
    std::mt19937 rng(20261226);
    auto roll = [&](unsigned uid) {
        int l[3];
        for (int i = 0; i < 3; ++i) do l[i] = int(rng() % 40); while (i && (l[i] == l[0] || (i == 2 && l[i] == l[1])));
        return Relic(uid, l[0], l[1], l[2], 4 + int(rng() % 3));
    };
    for (int round = 0; round < 60; ++round) {
        std::vector<relic_api::Rec> owned;
        for (unsigned i = 1; i <= 120; ++i) owned.push_back(roll(i));
        plan::Plan q;
        for (int s = 0; s < plan::kCoreSocket; ++s) { q.relic[s].on = true; q.relic[s].rec = owned[(round * 7 + s * 19) % 120]; q.relic[s].imp[s % 3] = plan::ImpHigh; }
        f = plan::Solve(q, owned);
        Check(f.lines == 18 && f.full == 18, "a plan made from the player's relics is whole");
        std::vector<std::uint32_t> uid(f.uid, f.uid + plan::kCoreSocket);
        std::sort(uid.begin(), uid.end());
        Check(uid[0] && std::unique(uid.begin(), uid.end()) == uid.end(), "six different relics");
        for (int s = 0; s < plan::kCoreSocket; ++s) Check(std::find(uid.begin(), uid.end(), owned[(round * 7 + s * 19) % 120].uid) != uid.end(), "the very ones the plan was made from");
    }
}

static void Musts() {   // 定时补给 may stand in a number's place, 据点讨伐 may not
    using relic_cat_ui::kLine;
    const auto of = [](int i) { return must_room::Line{kLine[i].slot, kLine[i].slots, kLine[i].budget != 0}; };
    int flex = -1, flex2 = -1, fixed = -1, fixed2 = -1, atk = -1, num = -1, num2 = -1, loaded = -1;
    for (int i = 0; i < int(relic_cat_ui::kLines); ++i) {
        const auto& l = kLine[i];
        if (l.slot == 0 && l.slots == 3 && !l.budget) (flex < 0 ? flex : flex2) = i;
        if (l.slot == 0 && l.slots == 3 && l.budget) loaded = i;
        if (l.slot == 0 && l.slots == 1) (fixed < 0 ? fixed : fixed2) = i;
        if (l.slot == 1 && l.budget) atk = i;
        if (l.slot == 1 && !l.budget) (num < 0 ? num : num2) = i;
    }
    Check(flex >= 0 && flex2 >= 0 && fixed >= 0 && fixed2 >= 0 && atk >= 0 && num2 >= 0, "the catalogue has every kind");
    const auto room = [&](std::vector<int> m, int e) { return must_room::Check(m, e, of); };
    Check(!room({}, fixed) && !room({fixed}, flex) && !room({flex}, fixed) && !room({flex}, flex2), "two 特色 when one may stand as a number");
    Check(!room({fixed, flex}, atk) && !room({fixed, atk}, flex) && !room({atk}, num), "with one number");
    Check(room({fixed}, fixed2) == 1 && room({flex, flex2}, fixed) == 1, "never two fixed ones, never three");
    Check(room({fixed, flex, atk}, num) == 2 && room({num, num2}, atk) == 2 && room({fixed, flex}, num) == 0, "numbers");
    Check(room({fixed, num, num2}, flex) == 1 && !room({num, num2}, flex), "a full relic takes no second 特色");
    const auto draw = [&](std::vector<int> m, int e) { return must_room::Check(m, e, of, true); };
    Check(draw({fixed, flex}, num) == 4 && draw({fixed, num}, flex) == 4 && draw({num, flex}, flex2) == 4, "a draw's second 特色 needs an attack number");
    Check(!draw({fixed, flex}, atk) && !draw({fixed, atk}, flex) && !draw({fixed}, flex) && !draw({fixed, num}, num2) && !draw({fixed, atk}, num), "what a draw gives");
    if (loaded >= 0) Check(draw({fixed}, loaded) == 4 && !room({fixed}, loaded) && !draw({flex}, loaded), "a 特色 with a budget is nobody's partner");
}

static void Points(const std::filesystem::path& root) {
    using namespace abyss_coop;
    std::filesystem::remove_all(root);
    RunStore store; store.Configure(root);
    Check(store.Ready(), "private folder");
    const Id self = 9; Packet p; p.master = 100; p.token = 1;
    auto settle = [&](unsigned run, std::uint64_t before, std::uint64_t after, Id who = 9) { p.run = run; Check(store.Settle(p, who, before, after), "settled"); };
    for (unsigned i = 0; i < 128; ++i) settle(1000 + i, 100000 + i, 100000 + i + 1);
    settle(2000, 50, 60, 77);   // another account
    for (unsigned i = 0; i < 6; ++i) settle(2100 + i, 50, 50);   // lost runs at the points the player still has
    std::uint64_t now = 0;
    Check(!store.RecoverPoints(self, 50, now) && now == 50 && store.reads == 134, "nothing to pay, all read once");
    Check(!store.RecoverPoints(self, 50, now) && store.reads == 134, "nothing is opened again");
    settle(3000, 50, 70); settle(3001, 70, 95);
    Check(store.RecoverPoints(self, 50, now) && now == 95, "two new ones are paid in order");
    Check(store.reads <= 134 + 4, "only the new ones are opened");
    Check(!store.RecoverPoints(self, 95, now) && now == 95, "paid once");
    Check(store.RecoverPoints(self, 100126, now) && now == 100128, "one that was read before still counts when the points come to it");
    const auto broken = root / L"100-4000-1-9-settled.dat";
    { std::ofstream o(broken); o << "95"; }
    Check(!store.RecoverPoints(self, 95, now), "half a record pays nothing");
    { std::ofstream o(broken); o << "95 120"; }
    Check(store.RecoverPoints(self, 95, now) && now == 120, "and is read again once it is whole");
    std::filesystem::remove_all(root);
}

#include "present_gap.h"
static void PresentGapTest() {
    present_gap::Trace trace;
    unsigned lines=0;
    auto sink=[&](const char* fmt,auto... values) {
        char row[512]{};
        std::snprintf(row,sizeof row,fmt,values...);
        ++lines;
        Check(std::string(row).find("ABYSS_PRESENT_GAP|")==0,"presentation trace");
        if (lines==1) Check(std::string(row).find("lastOk=60000|age=4500|stage=2")!=std::string::npos,"inside original Present");
        if (lines==2) Check(std::string(row).find("resize=2|begin=70001|done=70002|resizeHr=887A0001")!=std::string::npos,"resize1 failure");
    };
    for (unsigned t=20;t<=60000;t+=20) {
        trace.Begin(t); trace.Forward(); trace.End(t,0);
        if (!(t%500)) trace.Poll(t,sink);
    }
    trace.Resizing(60001,1); trace.Resized(60020,0); trace.Poll(60200,sink);
    Check(!lines,"normal presents and successful resize stay silent");
    trace.Begin(61000); trace.Forward(); trace.Poll(64500,sink); trace.Poll(66000,sink);
    Check(lines==1,"one stuck event");
    trace.End(69000,0); trace.Poll(70000,sink);
    trace.Resizing(70001,2); trace.Resized(70002,0x887A0001u); trace.Poll(70500,sink);
    Check(lines==2,"resize event");
}
int main(int argc, char** argv) {
    PresentGapTest();
    if (argc != 2) return 2;
    OfflinePlans(argv[1]);
    Plans();
    Musts();
    Points(std::filesystem::path(argv[1]) / (L"plan-points-" + std::to_wstring(GetCurrentProcessId())));
    std::printf("PLAN_POINTS_PASS checks=%d\n", checks);
    return 0;
}

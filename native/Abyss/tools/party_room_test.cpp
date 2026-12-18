// 永夜 party room (abyss_party_net.h): wire codec, hostile records, and two or more Net ends over a
// fake Steam lobby (owner draft, member wishes, answers, heartbeat, staleness, owner change, persona
// names and avatars). No Steam network, no game.
#include <Windows.h>
#include <cstdarg>
#include <cstring>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <tuple>
#include "abyss_party_net.h"
using namespace abyss_party_net;
using abyss_coop::Party;
static unsigned checks = 0;
static void Check(bool okay, const char* why) { ++checks; if (!okay) throw std::runtime_error(why); }
static std::vector<std::string> logs;
static void TestLog(const char* f, ...) { char b[1024]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); logs.push_back(b); }
static int Logged(const char* prefix) { int n = 0; for (const auto& l : logs) n += l.rfind(prefix, 0) == 0; return n; }

// ---- codec
static bool Sane(const Draft& d) {
    if (d.focus < -1 || d.focus > int(abyss::kOptionCount) || d.answerCount < 0 || d.answerCount > abyss_party::kMaxMembers) return false;
    for (std::size_t i = 0; i < abyss::kOptionCount; ++i) if (d.layers[i] < abyss::MinLayer(i) || d.layers[i] > abyss::MaxLayer(i)) return false;
    for (int i = 0; i < d.answerCount; ++i)
        if (!d.answers[i].member || !d.answers[i].serial || (d.answers[i].verdict != abyss_party::Verdict::Accepted && d.answers[i].verdict != abyss_party::Verdict::Rejected)) return false;
    return true;
}
static bool Sane(const Suggest& s) {
    if (s.focus < -1 || s.focus > int(abyss::kOptionCount)) return false;
    if (s.option < 0) return s.option == -1 && !s.target && !s.serial && !s.quip && !s.seconded;
    return s.option < int(abyss::kOptionCount) && s.serial && s.target >= abyss::MinLayer(s.option) && s.target <= abyss::MaxLayer(s.option);
}
static void Codec() {
    Draft d; d.open = true; d.focus = int(abyss::kOptionCount); d.seq = 0xffffffffu;
    for (std::size_t o = 0; o < abyss::kOptionCount; ++o)
        for (int v = abyss::MinLayer(o); v <= abyss::MaxLayer(o); ++v) {
            d.layers[o] = std::int8_t(v); Draft q;
            Check(DecodeDraft(EncodeDraft(d), q) && q.SameContent(d) && q.seq == d.seq, "draft layer roundtrip");
        }
    for (int i = 0; i < abyss_party::kMaxMembers; ++i) d.answers[d.answerCount++] = {0xFFFFFFFFFFFFFFFFull - i, 0xfffffff0u + i, i & 1 ? abyss_party::Verdict::Rejected : abyss_party::Verdict::Accepted};
    { Draft q; Check(DecodeDraft(EncodeDraft(d), q) && q.SameContent(d), "draft with six answers roundtrip"); }
    d.focus = -1; d.open = false; { Draft q; Check(DecodeDraft(EncodeDraft(d), q) && q.SameContent(d), "closed draft roundtrip"); }
    {   //  勇敢举动: the 深渊 page sends its level, not its tiers
        Draft b; b.curse = true; b.open = true; b.focus = -1; b.brave = 7; b.seq = 9;
        Draft q;
        Check(DecodeDraft(EncodeDraft(b), q) && q.SameContent(b) && q.brave == 7 && q.curse, "brave draft roundtrip");
        Check(!DecodeDraft("C1|9|1|-1|B0|", q) && !DecodeDraft("C1|9|1|-1|B100|", q) && !DecodeDraft("C1|9|1|-1|Bx|", q), "brave level out of range accepted");
        Draft plain = b; plain.brave = 0;
        Check(!plain.SameContent(b), "brave not part of the draft's content");
        Draft banned = b; banned.bans = shenyuan::kNoBans; banned.bans[0] = 48; banned.bans[1] = 0;   //  禁用
        Check(DecodeDraft(EncodeDraft(banned), q) && q.SameContent(banned) && q.bans[0] == 48 && q.bans[1] == 0 && q.bans[2] == -1, "brave bans roundtrip");
        Draft six = b; six.bans = {57, 0, 1, 2, 27, 41};   // six
        Check(DecodeDraft(EncodeDraft(six), q) && q.SameContent(six) && q.bans[5] == 41, "six brave bans roundtrip");
        Check(!banned.SameContent(b), "bans not part of the draft's content");
        Check(!DecodeDraft("C1|9|1|-1|B7,48,48|", q) && !DecodeDraft("C1|9|1|-1|B7,10|", q) && !DecodeDraft("C1|9|1|-1|B7,1,2,3,4,5,6,7|", q) &&
              !DecodeDraft("C1|9|1|-1|B7,99|", q) && !DecodeDraft("C1|9|1|-1|B7,x|", q), "bad bans accepted");
    }
    {   //  手动强度: "+N" after the tier digits, only with the curses at 深渊 20
        Draft c; c.curse = true; c.open = true; c.focus = 3; c.seq = 4;
        for (int i = 0; i < shenyuan::kOptionCount; ++i) c.tiers[i] = std::uint8_t(shenyuan::kOptions[i].tiers);
        c.push = 12;
        Draft q;
        Check(DecodeDraft(EncodeDraft(c), q) && q.SameContent(c) && q.push == 12, "push draft roundtrip");
        Draft none = c; none.push = 0;
        Check(!none.SameContent(c) && EncodeDraft(none).find('+') == std::string::npos, "push not part of the draft's content");
        std::string full, low(std::size_t(shenyuan::kOptionCount), '0');
        for (int i = 0; i < shenyuan::kOptionCount; ++i) full += char('0' + shenyuan::kOptions[i].tiers);
        Check(DecodeDraft("C1|4|1|3|" + full + "+30|", q) && q.push == 30, "push 30 refused");
        Check(!DecodeDraft("C1|4|1|3|" + full + "+31|", q) && !DecodeDraft("C1|4|1|3|" + full + "+0|", q) && !DecodeDraft("C1|4|1|3|" + full + "+|", q) &&
              !DecodeDraft("C1|4|1|3|" + full + "+x|", q) && !DecodeDraft("C1|4|1|3|" + low + "+5|", q), "bad push accepted");
    }
    for (int o = -1; o < int(abyss::kOptionCount); ++o) {
        const int lo = o < 0 ? 0 : abyss::MinLayer(o), hi = o < 0 ? 0 : abyss::MaxLayer(o);
        for (int t = lo; t <= hi; ++t) {
            Suggest s; s.open = t & 1; s.focus = o; s.option = o; s.target = t; s.serial = o < 0 ? 0 : 0x80000000u + t; s.quip = o < 0 ? 0 : std::uint8_t(t * 37); s.seconded = o < 0 ? 0 : 76561198000000000ull; s.pokes = 0xffffffffu;
            Suggest q; Check(DecodeSuggest(EncodeSuggest(s), q) && q == s, "suggest roundtrip");
        }
    }
    {   // a withdrawn wish carries no stale fields even if the sender left them in
        Suggest q; Check(DecodeSuggest("S1|1|4|-1|3|9|7|5|2", q) && q.option == -1 && !q.serial && !q.target && !q.quip && !q.seconded && q.pokes == 2 && q.focus == 4, "withdrawn wish clears its row");
    }
    {   // 深渊 whole set from the 方案 library (T2): tiers and name survive, broken ones are dropped
        Suggest s; s.curse = true; s.open = true; s.focus = -1; s.option = shenyuan::kOptionCount; s.serial = 12; s.quip = 3; s.pokes = 1;
        s.plan = shenyuan::PresetTiers(shenyuan::kPresets[0]); s.planName = "我的方案 1";
        Suggest q; Check(DecodeSuggest(EncodeSuggest(s), q) && q == s, "plan wish roundtrip");
        const std::string enc = EncodeSuggest(s), digits = enc.substr(enc.size() - s.planName.size() - 1 - shenyuan::kOptionCount, shenyuan::kOptionCount);
        std::string over = digits; over[0] = '9';
        for (const auto& w : {enc.substr(0, enc.size() - s.planName.size() - 1), std::string(enc).replace(enc.find(digits), digits.size(), over),
                              std::string(enc).replace(enc.find(digits), digits.size(), digits.substr(1)), enc + std::string(60, 'x')}) {
            Suggest r; r.pokes = 42; Check(!DecodeSuggest(w, r) && r.pokes == 42, "hostile plan wish accepted");
        }
    }
    // hostile records: every one is dropped whole
    std::string L = "0"; for (std::size_t i = 1; i < abyss::kOptionCount; ++i) L += ",0";
    std::string L18 = "0"; for (std::size_t i = 2; i < abyss::kOptionCount; ++i) L18 += ",0";
    const std::string goodDraft = "R1|5|1|3|" + L + "|";
    { Draft q; Check(DecodeDraft(goodDraft, q) && q.focus == 3 && q.open && q.seq == 5, "plain draft accepted"); }
    std::string over = "0"; for (std::size_t i = 1; i < abyss::kOptionCount; ++i) over += ",0";
    over.replace(0, 1, std::to_string(abyss::MaxLayer(0) + 1));
    std::string under = std::to_string(abyss::MinLayer(0) - 1); for (std::size_t i = 1; i < abyss::kOptionCount; ++i) under += ",0";
    std::string seven; for (int i = 0; i < 7; ++i) { if (i) seven += ';'; seven += std::to_string(10 + i) + ":1:1"; }
    std::string six; for (int i = 0; i < 6; ++i) { if (i) six += ';'; six += std::to_string(10 + i) + ":1:2"; }
    { Draft q; Check(DecodeDraft("R1|5|1|3|" + L + "|" + six, q) && q.answerCount == 6, "six answers accepted"); }
    const std::vector<std::string> badDrafts = {
        "", "R1", "R2|5|1|3|" + L + "|", "r1|5|1|3|" + L + "|", "R1|5|1|3|" + L, "R1|5|1|3|" + L + "||",
        "R1|-5|1|3|" + L + "|", "R1|4294967296|1|3|" + L + "|", "R1|99999999999999999999|1|3|" + L + "|", "R1|999999999999999999999|1|3|" + L + "|",
        "R1|5|2|3|" + L + "|", "R1|5|-1|3|" + L + "|", "R1|5|1|-2|" + L + "|", "R1|5|1|20|" + L + "|", "R1|5|1|+3|" + L + "|", "R1|5|1| 3|" + L + "|",
        "R1|5|1|3|" + L18 + "|", "R1|5|1|3|" + L + ",0|", "R1|5|1|3|" + over + "|", "R1|5|1|3|" + under + "|", "R1|5|1|3|" + L + ",|",
        "R1|5|1|3|" + L + "|" + seven, "R1|5|1|3|" + L + "|0:1:1", "R1|5|1|3|" + L + "|7:0:1", "R1|5|1|3|" + L + "|7:1:0", "R1|5|1|3|" + L + "|7:1:3",
        "R1|5|1|3|" + L + "|7:4294967296:1", "R1|5|1|3|" + L + "|7:1", "R1|5|1|3|" + L + "|7:1:1:1", "R1|5|1|3|" + L + "|7:1:1;", "R1|5|1|3|" + L + "|;7:1:1",
        "R1|5|1|3|" + L + "|-7:1:1", "R1|5|1|--3|" + L + "|", "R1|5|1|-|" + L + "|", "R1||1|3|" + L + "|", std::string("R1|5|1|3|") + L + "|\x01",
    };
    for (const auto& w : badDrafts) { Draft q; q.focus = 42; Check(!DecodeDraft(w, q) && q.focus == 42, ("hostile draft accepted: " + w).c_str()); }
    const std::vector<std::string> badSuggests = {
        "", "S1", "S2|1|3|3|1|9|7|0|0", "S1|1|3|3|1|9|7|0", "S1|1|3|3|1|9|7|0|0|0", "S1|2|3|3|1|9|7|0|0", "S1|1|-2|3|1|9|7|0|0", "S1|1|20|3|1|9|7|0|0",
        "S1|1|3|19|1|9|7|0|0", "S1|1|3|-2|0|0|0|0|0", "S1|1|3|0|" + std::to_string(abyss::MaxLayer(0) + 1) + "|9|7|0|0",
        "S1|1|3|0|" + std::to_string(abyss::MinLayer(0) - 1) + "|9|7|0|0", "S1|1|3|0|1|0|7|0|0", "S1|1|3|0|1|9|256|0|0", "S1|1|3|0|1|9|-1|0|0",
        "S1|1|3|0|1|4294967296|7|0|0", "S1|1|3|0|1|9|7|-1|0", "S1|1|3|0|1|9|7|0|4294967296", "S1|1|3|0|1|9|7|0|-1", "S1|1|3|0|1|9|7|0|1 ", "S1|1|3|0|1|9|7|0|0x1",
    };
    for (const auto& w : badSuggests) { Suggest q; q.pokes = 42; Check(!DecodeSuggest(w, q) && q.pokes == 42, ("hostile suggest accepted: " + w).c_str()); }
    // random edits of good records: whatever still decodes is in range
    std::mt19937 rng(20261020); const char alphabet[] = "0123456789-|,;:RS1 x";
    Draft full; full.open = true; full.focus = 7; full.answerCount = 3; for (int i = 0; i < 3; ++i) full.answers[i] = {100u + i, 9u + i, abyss_party::Verdict::Accepted};
    for (std::size_t o = 0; o < abyss::kOptionCount; ++o) full.layers[o] = std::int8_t(abyss::MaxLayer(o));
    Suggest wish; wish.open = true; wish.focus = 2; wish.option = 2; wish.target = abyss::MaxLayer(2); wish.serial = 77; wish.quip = 200; wish.seconded = 5; wish.pokes = 9;
    unsigned accepted = 0;
    for (int round = 0; round < 40000; ++round) {
        std::string w = round & 1 ? EncodeSuggest(wish) : EncodeDraft(full);
        for (int e = 1 + int(rng() % 3); e-- > 0;) {
            const std::size_t at = rng() % (w.size() + 1); const char c = alphabet[rng() % (sizeof alphabet - 1)];
            switch (rng() % 3) { case 0: w.insert(w.begin() + at, c); break; case 1: if (at < w.size()) w.erase(at, 1); break; default: if (at < w.size()) w[at] = c; }
        }
        if (round & 1) { Suggest q; if (DecodeSuggest(w, q)) { ++accepted; Check(Sane(q), "mutated suggest decoded out of range"); } }
        else { Draft q; if (DecodeDraft(w, q)) { ++accepted; Check(Sane(q), "mutated draft decoded out of range"); } }
    }
    Check(accepted > 0, "fuzz never produced a valid record");
}

// ---- fake Steam lobby shared by all ends
struct Image { std::uint32_t w{}, h{}; std::uint8_t fill{}; };
struct Bus {
    std::map<Id, Id> owner;
    std::map<std::pair<Id, std::string>, std::string> lobbyData;
    std::map<std::tuple<Id, Id, std::string>, std::string> memberData;
    std::map<Id, std::string> names; std::map<Id, int> unknownFor; std::map<Id, int> avatar; std::map<Id, int> loadingFor; std::map<int, Image> images;
    int lobbyWrites{}, memberWrites{}, rejectedWrites{}, nameCalls{}, requests{};
};
struct End { Bus* bus; Id self; };
static End* E(void* p) { return static_cast<End*>(p); }
static Net::Steam Endpoint(End& e) {
    Net::Steam a; a.mm = a.friends = a.utils = &e;
    a.data = [](void* p, Id room, const char* key) -> const char* { auto& m = E(p)->bus->lobbyData; auto it = m.find({room, key}); return it == m.end() ? "" : it->second.c_str(); };
    a.setData = [](void* p, Id room, const char* key, const char* value) -> bool {
        auto& b = *E(p)->bus; if (b.owner[room] != E(p)->self) { ++b.rejectedWrites; return false; }
        ++b.lobbyWrites; b.lobbyData[{room, key}] = value; return true;
    };
    a.memberData = [](void* p, Id room, Id member, const char* key) -> const char* { auto& m = E(p)->bus->memberData; auto it = m.find({room, member, key}); return it == m.end() ? "" : it->second.c_str(); };
    a.setMemberData = [](void* p, Id room, const char* key, const char* value) { auto& b = *E(p)->bus; ++b.memberWrites; b.memberData[{room, E(p)->self, key}] = value; };
    a.name = [](void* p, Id id) -> const char* {
        auto& b = *E(p)->bus; ++b.nameCalls;
        if (b.unknownFor[id] > 0) { --b.unknownFor[id]; return "[unknown]"; }
        auto it = b.names.find(id); return it == b.names.end() ? "" : it->second.c_str();
    };
    a.avatar = [](void* p, Id id) -> int { auto& b = *E(p)->bus; if (b.loadingFor[id] > 0) { --b.loadingFor[id]; return -1; } auto it = b.avatar.find(id); return it == b.avatar.end() ? 0 : it->second; };
    a.request = [](void* p, Id, bool) -> bool { ++E(p)->bus->requests; return true; };
    a.imageSize = [](void* p, int image, std::uint32_t* w, std::uint32_t* h) -> bool { auto& m = E(p)->bus->images; auto it = m.find(image); if (it == m.end()) return false; *w = it->second.w; *h = it->second.h; return true; };
    a.imageRgba = [](void* p, int image, std::uint8_t* out, int size) -> bool {
        auto& m = E(p)->bus->images; auto it = m.find(image); if (it == m.end() || size != int(it->second.w * it->second.h * 4)) return false;
        std::memset(out, it->second.fill, std::size_t(size)); return true;
    };
    return a;
}
static Party Room(Id lobby, Id owner, Id self, std::initializer_list<Id> members) {
    Party p; p.lobby = lobby; p.owner = owner; p.self = self; for (Id m : members) p.members[p.count++] = m; return p;
}
static Draft Screen(bool open, int focus) { Draft d; d.open = open; d.focus = open ? focus : -1; d.layers[3] = std::int8_t(abyss::MaxLayer(3)); return d; }

static void TwoEnds() {
    Bus bus; bus.owner[100] = 1; bus.names[1] = "Host"; bus.names[2] = "Guest";
    End he{&bus, 1}, ge{&bus, 2}; Net host, guest; host.Attach(Endpoint(he), TestLog); guest.Attach(Endpoint(ge), TestLog);
    std::uint64_t now = 10000;
    const auto H = [&] { return Room(100, 1, 1, {1, 2}); }; const auto G = [&] { return Room(100, 1, 2, {1, 2}); };
    const auto both = [&](int steps) { for (int i = 0; i < steps; ++i) { host.Tick(now, H()); guest.Tick(now, G()); now += 200; } };
    Draft d = Screen(true, 3); host.SetHosting(true, d);
    both(1);
    auto g = guest.Read();
    Check(g.ready && g.draftSeen && g.draftFresh && g.draft.open && g.draft.focus == 3 && g.draft.layers == d.layers && g.draft.seq == 1, "guest sees the owner's screen");
    Check(Logged("ABYSS_PARTY_ROOM_HOST_SEEN") == 1 && Logged("ABYSS_PARTY_ROOM_DRAFT") == 1 && Logged("ABYSS_PARTY_ROOM_ENTER") == 2, "enter/draft logs");
    // a wish crosses to the owner
    Suggest wish; wish.open = true; wish.focus = 3; wish.option = 3; wish.target = abyss::MinLayer(3); wish.serial = 77; wish.quip = 9; wish.pokes = 4;
    guest.SetOwn(wish); both(2);   // the guest writes after the owner read in the same step
    auto h = host.Read();
    Check(h.ready && h.heard[1] && h.suggest[1] == wish && !h.heard[0] && h.suggest[0] == Suggest{}, "owner reads the guest's wish (never its own)");
    Check(!h.draftSeen, "the owner does not read its own draft back");
    // the owner answers; the guest reads the answer
    d.answers[0] = {2, 77, abyss_party::Verdict::Accepted}; d.answerCount = 1; host.SetHosting(true, d); both(1);
    g = guest.Read();
    Check(g.draft.answerCount == 1 && g.draft.answers[0].member == 2 && g.draft.answers[0].serial == 77 && g.draft.answers[0].verdict == abyss_party::Verdict::Accepted, "guest reads the owner's answer");
    // only changes and heartbeats are written
    const int lobbyWrites = bus.lobbyWrites, memberWrites = bus.memberWrites; const auto seq = g.draft.seq;
    both(int(DraftHeartbeatMs / 200) - 2);
    Check(bus.lobbyWrites == lobbyWrites && bus.memberWrites == memberWrites && guest.Read().draft.seq == seq, "no writes without a change before the heartbeat");
    both(3);
    Check(bus.lobbyWrites == lobbyWrites + 1 && guest.Read().draft.seq == seq + 1 && guest.Read().draftFresh, "heartbeat rewrites the draft");
    both(100);   // 20 s of an idle owner screen stays fresh
    Check(guest.Read().draftFresh && bus.memberWrites == memberWrites, "heartbeats keep the guest fresh; member data unchanged");
    Check(bus.rejectedWrites == 0, "the guest never writes the owner's lobby data");
    // the owner leaves the hub: the guest's copy goes stale after DraftStaleMs, not before
    host.SetHosting(false, d); const std::uint64_t stopped = now;
    while (now - stopped < DraftStaleMs - 1000) { both(1); Check(guest.Read().draftFresh, "draft stale too early"); }
    both(10);
    g = guest.Read(); Check(g.draftSeen && !g.draftFresh, "draft goes stale once the owner stops");
    host.SetHosting(true, d); both(1); Check(guest.Read().draftFresh, "owner back: fresh again");
    // hostile member data: dropped whole, logged at most 8 times
    for (int i = 0; i < 12; ++i) {
        bus.memberData[{100, 2, SuggestKey}] = "S1|1|3|3|" + std::to_string(abyss::MaxLayer(3) + 1 + i) + "|9|7|0|0";
        host.Tick(now, H()); now += 200;
        Check(!host.Read().heard[1] && host.Read().suggest[1] == Suggest{}, "hostile wish dropped");
    }
    Check(Logged("ABYSS_PARTY_ROOM_BAD_RECORD") == 8, "bad records logged at most 8 times");
    bus.memberData[{100, 2, SuggestKey}] = std::string(600, '9');   // longer than ReadText's buffer
    host.Tick(now, H()); Check(!host.Read().heard[1], "oversized record dropped");
    // a peer without this build publishes nothing: it only looks idle
    bus.memberData.erase({100, 2, SuggestKey}); host.Tick(now, H()); Check(h.ready && !host.Read().heard[1], "silent peer is idle");
    // owner change: the old guest now owns the room and its screen goes out; the old owner reads it
    bus.owner[100] = 2; host.SetHosting(false, {}); guest.SetHosting(true, Screen(true, 11));
    for (int i = 0; i < 2; ++i) { host.Tick(now, Room(100, 2, 1, {1, 2})); guest.Tick(now, Room(100, 2, 2, {1, 2})); now += 200; }
    h = host.Read(); Check(h.ready && h.draftSeen && h.draftFresh && h.draft.focus == 11, "new owner's screen reaches the old owner");
    // out of the room
    host.Tick(now, Room(100, 2, 1, {1})); Check(!host.Read().ready, "solo is not a room");
    host.Tick(now, Party{}); Check(!host.Read().ready && Logged("ABYSS_PARTY_ROOM_LEAVE") >= 1, "no lobby, no room");
    Party bad = Room(100, 2, 1, {1, 2}); bad.members[1] = 1; host.Tick(now, bad); Check(!host.Read().ready, "duplicate members are not a room");
    // a new lobby: own record goes out again even though it did not change
    const int before = bus.memberWrites; bus.owner[101] = 1;
    host.Tick(now, Room(101, 1, 1, {1, 2, 3})); Check(bus.memberWrites == before + 1 && bus.memberData.count({101, 1, SuggestKey}), "own record republished in a new lobby");
}

static void SixEnds() {
    Bus bus; for (Id i = 1; i <= 6; ++i) bus.names[i] = "P" + std::to_string(i);
    bus.owner[200] = 4;
    std::array<End, 6> ends{}; std::array<Net, 6> nets;
    for (int i = 0; i < 6; ++i) { ends[i] = {&bus, Id(i + 1)}; nets[i].Attach(Endpoint(ends[i])); }
    const auto room = [](Id self) { return Room(200, 4, self, {1, 2, 3, 4, 5, 6}); };
    nets[3].SetHosting(true, Screen(true, int(abyss::kOptionCount)));
    for (int i = 0; i < 6; ++i) if (i != 3) { Suggest s; s.option = i; s.target = abyss::MaxLayer(i); s.serial = 1000u + i; s.quip = std::uint8_t(i); s.seconded = i == 5 ? 1 : 0; nets[i].SetOwn(s); }
    std::uint64_t now = 50000;
    for (int r = 0; r < 2; ++r) { for (int i = 0; i < 6; ++i) nets[i].Tick(now, room(Id(i + 1))); now += 200; }
    for (int i = 0; i < 6; ++i) {
        const auto s = nets[i].Read();
        Check(s.ready && s.party.count == 6, "six-member room ready");
        if (i != 3) Check(s.draftFresh && s.draft.focus == int(abyss::kOptionCount), "every member sees the owner on the sortie row");
        for (int j = 0; j < 6; ++j) {
            if (j == i) { Check(!s.heard[j], "never reads itself"); continue; }
            if (j == 3) { Check(s.heard[j] && s.suggest[j].option == -1, "owner publishes no wish"); continue; }
            Check(s.heard[j] && s.suggest[j].option == j && s.suggest[j].serial == 1000u + j && s.suggest[j].seconded == (j == 5 ? 1u : 0u), "every wish reaches every member");
        }
    }
}

static void People() {
    logs.clear();
    Bus bus; bus.owner[300] = 1;
    bus.names[1] = "Me"; bus.names[2] = "\xE9\x98\xBF\xE7\x8C\xAB\xF0\x9F\x90\xB1"; bus.unknownFor[2] = 3;
    std::string longName; for (int i = 0; i < 70; ++i) longName += "\xE5\x95\x8A";   // 210 bytes
    bus.names[3] = longName; bus.names[4] = "NoPic";
    bus.loadingFor[2] = 2; bus.avatar[2] = 5; bus.images[5] = {64, 64, 0x7f};
    bus.avatar[3] = 6; bus.images[6] = {512, 512, 1};   // too big: no texture, no retry
    bus.unknownFor[5] = 1000;                           // never resolves: gives up
    End e{&bus, 1}; Net net; net.Attach(Endpoint(e), TestLog);
    std::uint64_t now = 90000; std::vector<Picture> pics;
    const auto room = Room(300, 1, 1, {1, 2, 3, 4, 5});
    const int callsBefore = bus.nameCalls;
    for (int i = 0; i < 400; ++i) { net.Tick(now, room); now += 200; for (auto& p : net.TakePictures()) pics.push_back(std::move(p)); }
    const auto s = net.Read();
    Check(s.names[0] == "Me" && s.names[1] == "\xE9\x98\xBF\xE7\x8C\xAB\xF0\x9F\x90\xB1" && s.names[3] == "NoPic" && s.names[4].empty(), "persona names resolve after retries");
    Check(s.names[2].size() == 96 && s.names[2] == longName.substr(0, 96), "long names clipped to whole UTF-8 characters");
    // persona 5 asked at most kMaxTries times at 500 ms spacing, then left alone
    Check(bus.nameCalls - callsBefore <= 4 + 3 + 1 + 1 + kMaxTries + 2 && bus.requests >= kMaxTries, "unresolved persona stops after kMaxTries");
    int names = 0, avatars = 0;
    for (const auto& p : pics) {
        Check(p.image.w > 0 && p.image.h > 0 && p.image.rgba.size() == std::size_t(p.image.w) * p.image.h * 4, "picture size matches its pixels");
        if (p.avatar) { ++avatars; Check(p.id == 2 && p.image.w == 64 && p.image.rgba[0] == 0x7f, "only the 64 px avatar is uploaded"); }
        else { ++names; Check(p.image.em == kNameEm && p.id != 5, "name strips at kNameEm"); }
    }
    Check(names == 4 && avatars == 1, "one strip per resolved name, one avatar");
    Check(Logged("ABYSS_PARTY_ROOM_PERSON") == 5 && Logged("ABYSS_PARTY_ROOM_PERSON|steam=5|named=0|tries=60|textures=1|gave_up=1") == 1, "each person logged once when settled");
    // textures only for the first kMaxPeople players this process meets
    Bus crowd; End ce{&crowd, 1}; Net many; many.Attach(Endpoint(ce));
    crowd.names[1] = "Me"; int strips = 0; Id next = 1000;
    for (int lobby = 0; lobby < 12; ++lobby) {
        const Id l = 400 + lobby; crowd.owner[l] = 1; Party p; p.lobby = l; p.owner = 1; p.self = 1; p.members[p.count++] = 1;
        for (int k = 0; k < 5; ++k) { crowd.names[next] = "N" + std::to_string(next); p.members[p.count++] = next++; }
        many.Tick(now, p); now += 600; for (const auto& pic : many.TakePictures()) strips += !pic.avatar;
        Check(many.Read().names[5] == crowd.names[next - 1], "names still resolve past the texture budget");
    }
    Check(strips == kMaxPeople, "name textures capped at kMaxPeople");
}

int main() {
    try {
        Codec(); TwoEnds(); SixEnds(); People();
        std::cout << "{\"status\":\"PASS\",\"checks\":" << checks << ",\"hostileRecordsDropped\":true,\"twoEnds\":true,\"sixEnds\":true,\"heartbeatAndStale\":true,"
                     "\"ownerChange\":true,\"personaRetriesAndCap\":true,\"actualSteamNetwork\":false,\"gameLaunched\":false}" << std::endl;
        return 0;
    } catch (const std::exception& e) { std::cerr << "PARTY_ROOM_TEST_FAILED: " << e.what() << std::endl; return 1; }
}

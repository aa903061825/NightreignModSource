// LAN invitations (abyss_lan.h, abyss_lan_net.h): wire codec, hostile records, and two or three Net
// ends over a fake emulator friends list with rich presence and a fake RevenantFix LAN bridge
// (invite, accept, join, arrival, failure and retry, lapse, withdrawal, refusals, other modes), and the
// game's own invite button taken from fake emulator interfaces. No Steam, no network, no game; an
// optional argument names the game's steam_api64.dll to check the slots against.
#include <Windows.h>
#include <cstdarg>
#include <cstring>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include "abyss_lan_net.h"
using namespace abyss_lan;
using abyss_lan_net::Net;
using abyss_coop::Party;
namespace abi = eldennr::lan_abi;
static unsigned checks = 0;
static void Check(bool okay, const char* why) { ++checks; if (!okay) throw std::runtime_error(why); }
static std::vector<std::string> logs;
static void TestLog(const char* f, ...) { char b[1024]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); logs.push_back(b); }
static int Logged(const char* prefix) { int n = 0; for (const auto& l : logs) n += l.rfind(prefix, 0) == 0; return n; }

// ---- codec
static void Codec() {
    Invite v; v.room = 0xFFFFFFFFFFFFFFFFull; v.owner = 76561198000000001ull;
    for (int i = 0; i < kMaxTargets; ++i) { v.target[i] = 76561198000000010ull + i; v.serial[i] = 0xfffffff0u + i; ++v.count; }
    Invite q; Check(DecodeInvite(EncodeInvite(v), q) && q.room == v.room && q.owner == v.owner && q.count == kMaxTargets && q.target == v.target && q.serial == v.serial, "invite roundtrip");
    Check(SerialFor(q, v.target[2]) == v.serial[2] && SerialFor(q, 5) == 0, "serial lookup");
    Check(EncodeInvite(Invite{}).empty(), "no targets publishes nothing");
    for (int verdict = 1; verdict <= 4; ++verdict) {
        Reply r{76561198000000001ull, 0x80000001u, Verdict(verdict), verdict == 4 ? 9u : 0u}, o;
        Check(DecodeReply(EncodeReply(r), o) && o.inviter == r.inviter && o.serial == r.serial && o.verdict == r.verdict && o.error == r.error, "reply roundtrip");
    }
    const char* badInvites[] = {"", "L1", "L2|1|2|3:4", "L1|0|2|3:4", "L1|1|0|3:4", "L1|1|2|", "L1|1|2|3", "L1|1|2|3:0", "L1|1|2|0:4",
        "L1|1|2|3:4294967296", "L1|1|2|3:4,5:6,7:8,9:10,11:12,13:14","L1|1|2|3:4|5", "L1|-1|2|3:4", "L1|1|2|3:4,", "L1|1|2|a:4", "L1|99999999999999999999999|2|3:4"};
    for (const char* s : badInvites) { Invite x; Check(!DecodeInvite(s, x), "hostile invite dropped"); }
    const char* badReplies[] = {"", "Y1|1|2", "Y1|0|2|1", "Y1|1|0|1", "Y1|1|2|0", "Y1|1|2|5", "Y1|1|2|4", "Y1|1|2|1|3", "Y1|1|2|4|256", "Y2|1|2|1", "Y1|1|2|4|x"};
    for (const char* s : badReplies) { Reply x; Check(!DecodeReply(s, x), "hostile reply dropped"); }
    std::mt19937 rng(7); int accepted = 0;
    const std::string good = EncodeInvite(v);
    for (int i = 0; i < 4000; ++i) {
        std::string w = good; const int edits = 1 + int(rng() % 4);
        for (int k = 0; k < edits; ++k) { const auto at = rng() % w.size(); w[at] = "0123456789|:,L1Y-x"[rng() % 18]; }
        Invite x; if (DecodeInvite(w, x)) { ++accepted; Check(x.room && x.owner && x.count >= 1 && x.count <= kMaxTargets, "mutated invite in range"); for (int t = 0; t < x.count; ++t) Check(x.target[t] && x.serial[t], "mutated target sane"); }
    }
    Check(accepted > 0, "fuzz never produced a valid invite");
    for (std::uint32_t e : {0u, 1u, 2u, 3u, 4u, 7u, 8u, 9u, 105u, 106u, 200u}) Check(FailText(e) && *FailText(e) && FailHint(e) && *FailHint(e), "every failure has a reason and a hint");
}

// ---- fake LAN: the emulator's friends (everyone else) and their rich presence, and one bridge per player
struct Lan {
    std::vector<Id> players;
    std::map<Id, std::map<std::string, std::string>> presence;
    std::map<Id, std::string> names;
    std::set<Id> hidden;   // dropped off the friends list for a while
    int writes{};
};
struct Bridge {
    abi::StatusV1 st{};
    std::uint32_t admission = 0;    // what the next join answers
    std::vector<std::pair<Id, Id>> joins;
    std::uint64_t nextRequest = 1000;
};
struct End { Lan* lan; Id self; Bridge bridge; };
static End* cur = nullptr;   // the end being ticked: the bridge exports carry no context
static End* E(void* p) { return static_cast<End*>(p); }
static std::vector<Id> FriendsOf(End& e) {
    std::vector<Id> out;
    for (Id id : e.lan->players) if (id != e.self && !e.lan->hidden.count(id)) out.push_back(id);
    return out;
}
static Net::Steam Endpoint(End& e) {
    Net::Steam a; a.friends = a.utils = &e;
    a.friendCount = [](void* p, int flags) -> int { return flags == 4 ? int(FriendsOf(*E(p)).size()) : 0; };
    a.friendAt = [](void* p, int i, int flags) -> Id { const auto f = FriendsOf(*E(p)); return flags == 4 && i >= 0 && i < int(f.size()) ? f[i] : 0; };
    a.name = [](void* p, Id id) -> const char* { auto& n = E(p)->lan->names; auto it = n.find(id); return it == n.end() ? "" : it->second.c_str(); };
    a.presence = [](void* p, Id id, const char* key) -> const char* {
        auto& m = E(p)->lan->presence; auto it = m.find(id); if (it == m.end()) return "";
        auto k = it->second.find(key); return k == it->second.end() ? "" : k->second.c_str();
    };
    a.setPresence = [](void* p, const char* key, const char* value) -> bool {
        auto& l = *E(p)->lan; ++l.writes;
        if (!value || !*value) l.presence[E(p)->self].erase(key); else l.presence[E(p)->self][key] = value;
        return true;
    };
    return a;
}
static Net::Bridge FakeBridge() {
    Net::Bridge b;
    b.status = [](abi::StatusV1* out) -> std::uint32_t {
        if (!cur || out->version != 1 || out->size != sizeof *out) return 0;
        *out = cur->bridge.st; out->version = 1; out->size = sizeof *out; return cur->bridge.st.enabled ? 1u : 0u;
    };
    b.join = [](std::uint64_t master, std::uint64_t owner, std::uint64_t* request) -> std::uint32_t {
        auto& br = cur->bridge; br.joins.push_back({master, owner});
        if (br.admission) { *request = 0; return br.admission; }
        *request = ++br.nextRequest; br.st.requestId = *request; br.st.joinState = 1; br.st.targetMaster = master; br.st.targetOwner = owner;
        return 0;
    };
    return b;
}
static void AtHall(End& e, Id room, Id owner) {
    auto& s = e.bridge.st; s.enabled = 1; s.ready = 1; s.backend = 1; s.self = e.self; s.master = room; s.owner = owner; s.expedition = 0;
}
static Party Room(Id lobby, Id owner, Id self, std::initializer_list<Id> members) {
    Party p; p.lobby = lobby; p.owner = owner; p.self = self; for (Id m : members) p.members[p.count++] = m; return p;
}
static const abyss_lan_net::Row* RowFor(const abyss_lan_net::Snapshot& s, Id id) {
    for (int i = 0; i < s.count; ++i) if (s.rows[i].id == id) return &s.rows[i];
    return nullptr;
}

static void Invitations() {
    Lan lan; lan.players = {1, 2, 3}; lan.names = {{1, "Host"}, {2, "Guest"}, {3, "Third"}};
    End he{&lan, 1}, ge{&lan, 2}, te{&lan, 3};
    Net host, guest, third;
    host.Attach(Endpoint(he), FakeBridge(), TestLog); guest.Attach(Endpoint(ge), FakeBridge(), TestLog); third.Attach(Endpoint(te), FakeBridge(), TestLog);
    AtHall(he, 100, 1); AtHall(ge, 200, 2); AtHall(te, 300, 3);
    Party hp = Room(100, 1, 1, {1}), gp = Room(200, 2, 2, {2}), tp = Room(300, 3, 3, {3});
    std::uint64_t now = 50000;
    auto all = [&](int steps) {
        for (int i = 0; i < steps; ++i) {
            cur = &he; host.Tick(now, hp); cur = &ge; guest.Tick(now, gp); cur = &te; third.Tick(now, tp); cur = nullptr; now += 250;
        }
    };
    all(2);
    auto h = host.Read();
    Check(h.lan && h.ready && h.room == 100 && h.owner == 1 && h.roomCount == 1 && h.count == 2, "host lists the two others");
    Check(RowFor(h, 2) && RowFor(h, 2)->state == PeerState::Online && RowFor(h, 2)->name == "Guest", "a LAN player is online and named");
    Check(lan.presence[1].empty() && guest.Read().stage == CardStage::None, "nothing is published before an invitation");

    // invite: the guest gets a card
    host.Invite(2); all(1);
    Check(lan.presence[1].count(InviteKey) && Logged("ABYSS_LAN_INVITE|target=2|sent=1") == 1, "the invitation is published");
    all(1);
    auto g = guest.Read();
    Check(g.stage == CardStage::Invited && g.from == 1 && g.fromName == "Host" && g.left > 88 && g.left <= 90, "the guest has an invitation card");
    Check(third.Read().stage == CardStage::None, "only the invited player gets a card");
    h = host.Read(); Check(RowFor(h, 2)->state == PeerState::Inviting && RowFor(h, 2)->left > 88, "host row waits for the answer");

    // a failed join keeps the card for another try
    ge.bridge.admission = 1; guest.Accept(); all(2);
    g = guest.Read(); h = host.Read();
    Check(g.stage == CardStage::Failed && g.error == 1 && ge.bridge.joins.size() == 1 && ge.bridge.joins[0] == std::make_pair(Id(100), Id(1)), "refused join: failed card with the bridge's reason");
    Check(RowFor(h, 2)->state == PeerState::Failed && RowFor(h, 2)->error == 1, "host sees the failure");
    // retry, then the bridge times out
    ge.bridge.admission = 0; guest.Accept(); all(1);
    Check(guest.Read().stage == CardStage::Joining && ge.bridge.joins.size() == 2, "retry joins");
    all(1); Check(RowFor(host.Read(), 2)->state == PeerState::Joining, "host sees the accept");
    ge.bridge.st.joinState = 5; ge.bridge.st.error = 9; all(1);
    g = guest.Read(); Check(g.stage == CardStage::Failed && g.error == 9, "bridge timeout fails the card");
    // third try: the game moves the guest into the room
    ge.bridge.st.joinState = 0; ge.bridge.st.error = 0; guest.Accept(); all(1);
    Check(guest.Read().stage == CardStage::Joining, "third try joins");
    AtHall(ge, 100, 1); ge.bridge.st.joinState = 7; gp = Room(100, 1, 2, {1, 2}); hp = Room(100, 1, 1, {1, 2}); all(1);
    g = guest.Read(); Check(g.stage == CardStage::Joined, "arrival shows joined");
    all(1); h = host.Read();
    Check(RowFor(h, 2)->state == PeerState::InRoom && h.roomCount == 2 && !lan.presence[1].count(InviteKey), "host sees the guest in the room; the invitation is withdrawn");
    Check(Logged("ABYSS_LAN_JOIN|from=1") == 3 && Logged("ABYSS_LAN_ACCEPT|from=1") == 3, "join and accept logs");
    now += 9000; all(1); Check(guest.Read().stage == CardStage::None, "joined card clears");
    all(4); Check(guest.Read().stage == CardStage::None, "a handled invitation never comes back");

    // the third player lets it lapse: declined after 90 s
    host.Invite(3); all(2);
    Check(third.Read().stage == CardStage::Invited, "third has a card");
    now += 91000; all(2);
    Check(third.Read().stage == CardStage::None && RowFor(host.Read(), 3)->state == PeerState::Declined, "lapse declines");
    // asked again: a fresh card
    host.Invite(3); all(2);
    Check(third.Read().stage == CardStage::Invited, "a new invitation pops again");
    // the host's room changes: the invitation is withdrawn after a short grace
    AtHall(he, 101, 1); hp = Room(101, 1, 1, {1}); all(1);
    Check(third.Read().stage == CardStage::Invited, "a short gap keeps the card");
    all(16);
    Check(third.Read().stage == CardStage::None && Logged("ABYSS_LAN_OFFER_GONE|from=1") == 1, "withdrawn invitation removes the card");

    // refusals
    const int sentBefore = Logged("ABYSS_LAN_INVITE|target=3|sent=1");
    hp = Room(101, 1, 1, {1, 2, 7}); host.Invite(3); all(1);
    Check(Logged("ABYSS_LAN_INVITE|target=3|sent=1") == sentBefore + 1 && host.Read().roomCount < kRoomMax, "three players still invite a fourth (seats 4–6)");
    now += 91000; all(2);
    Check(third.Read().stage == CardStage::None, "the fourth-seat invitation lapses");
    hp = Room(101, 1, 1, {1, 2, 4, 5, 6, 7}); host.Invite(3); all(1);
    Check(Logged("ABYSS_LAN_INVITE|target=3|sent=0|reason=room_full") == 1, "a full room invites nobody");
    hp = Room(101, 1, 1, {1, 3}); host.Invite(3); all(1);
    Check(Logged("ABYSS_LAN_INVITE|target=3|sent=0|reason=in_room") == 1, "someone already in the room is not invited");
    hp = Room(101, 1, 1, {1}); host.Invite(9); all(1);
    Check(Logged("ABYSS_LAN_INVITE|target=9|sent=0|reason=not_on_lan") == 1, "only LAN players can be invited");
    he.bridge.st.expedition = 555; host.Invite(3); all(1);
    Check(Logged("ABYSS_LAN_INVITE|target=3|sent=0|reason=not_at_hall") == 1 && !host.Read().ready, "no invitations from an expedition");
    he.bridge.st.expedition = 0;

    // no card pops up on an expedition; it waits for the Roundtable
    te.bridge.st.expedition = 777; host.Invite(3); all(2);
    Check(third.Read().stage == CardStage::None, "no card on an expedition");
    te.bridge.st.expedition = 0; all(1);
    Check(third.Read().stage == CardStage::Invited, "the card appears back at the Roundtable");

    // a self that reads 0 for a moment keeps the last picture
    te.bridge.st.self = 0; all(1);
    Check(third.Read().stage == CardStage::Invited && third.Read().lan, "a momentary unread self keeps the card");
    te.bridge.st.self = 3;

    // hostile records from a LAN player are dropped and logged a few times only
    lan.presence[2][InviteKey] = "L1|1|2|3:0"; lan.presence[2][ReplyKey] = "Y1|1|2|9"; all(20);
    Check(Logged("ABYSS_LAN_BAD_RECORD") == 16, "bad records are logged at most 8 times by each reader");
    Check(host.Read().lan && third.Read().stage == CardStage::Invited, "bad records change nothing");
    lan.presence[2].clear();

    // Steam mode: no LAN invitations, and what was published is withdrawn
    he.bridge.st.backend = 2; all(1);
    Check(!host.Read().lan && lan.presence[1].empty() && Logged("ABYSS_LAN_OFF|self=1") == 1, "another mode turns invitations off and withdraws them");
    he.bridge.st.enabled = 0; all(1); Check(!host.Read().lan, "no bridge: off");
}

static void FriendFlicker() {   // the inviter drops off the friends list for under the grace: the card stays
    Lan lan; lan.players = {1, 2}; lan.names = {{1, "A"}, {2, "B"}};
    End ae{&lan, 1}, be{&lan, 2}; Net a, b;
    a.Attach(Endpoint(ae), FakeBridge(), TestLog); b.Attach(Endpoint(be), FakeBridge(), TestLog);
    AtHall(ae, 10, 1); AtHall(be, 20, 2);
    std::uint64_t now = 1000;
    auto all = [&](int n) { for (int i = 0; i < n; ++i) { cur = &ae; a.Tick(now, Room(10, 1, 1, {1})); cur = &be; b.Tick(now, Room(20, 2, 2, {2})); cur = nullptr; now += 250; } };
    a.Invite(2); all(3);
    Check(b.Read().stage == CardStage::Invited, "card up");
    lan.hidden.insert(1); all(6); lan.hidden.clear(); all(1);
    Check(b.Read().stage == CardStage::Invited, "a 1.5 s gap keeps the card");
    // the guest reaches the room another way (the launcher): the card says so, then clears
    AtHall(be, 10, 1); all(2);
    Check(b.Read().stage == CardStage::Joined, "joined by other means");
    now += 9000; all(1); Check(b.Read().stage == CardStage::None, "card clears");
    // invited while already in the room: answered, no card
    a.Invite(2); all(3);
    Check(b.Read().stage == CardStage::None && RowFor(a.Read(), 2) && RowFor(a.Read(), 2)->state == PeerState::InRoom, "already in the room: no card, inviter sees them in");
}

// ---- real Steam (abyss_lan_board.h): two games, each with its run folder, and launchers that carry lan-say.txt to the
// other side's lan-room.txt. Nobody here is anybody's Steam friend.
static std::string Text(const std::wstring& path) { std::string s; return abyss_lan_board::Board::Load(path, s) ? s : std::string("<none>"); }
static void Put(const std::wstring& path, const std::string& text) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); DWORD n{};
    Check(h != INVALID_HANDLE_VALUE && WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr), "test file written"); CloseHandle(h);
}
static void BoardRooms() {
    namespace lb = abyss_lan_board; std::vector<lb::Row> r;
    // the launcher's own text (LanInviteFileTests has the same line)
    const std::string good = "EldenNR-LanRoom 1 1761300000123\n76561199000000002\tL1|109775240999999999|76561199000000002|76561199000000001:7\t\n76561199000000001\t\tY1|76561199000000002|7|1\n";
    Check(lb::ParseRoom(good, 1761300000123 + 15000, r) == lb::Read::Ok && r.size() == 2 && r[0].id == 76561199000000002ull && r[1].reply == "Y1|76561199000000002|7|1" && r[1].invite.empty(), "room file");
    Invite inv; Check(DecodeInvite(r[0].invite, inv) && SerialFor(inv, 76561199000000001ull) == 7, "its invitation decodes");
    Check(lb::ParseRoom(good, 1761300000123 + 15001, r) == lb::Read::Stale && r.empty(), "a closed launcher's file is stale");
    Check(lb::ParseRoom("EldenNR-LanRoom 1 5\n", 5, r) == lb::Read::Ok && r.empty(), "nobody else in the room");
    for (const char* s : {"x", "\n", "EldenNR-LanRoom 1 \n", "EldenNR-LanRoom 1 5", "EldenNR-LanRoom 1 5\n1\t\n", "EldenNR-LanRoom 1 5\n0\t\t\n", "EldenNR-LanRoom 1 5\nx\t\t\n", "EldenNR-LanRoom 1 5\n1\t\t\t\n", "EldenNR-LanRoom 2 5\n"})
        Check(lb::ParseRoom(s, 5, r) == lb::Read::Bad && r.empty(), "a broken room file lists nobody");
    std::string many = "EldenNR-LanRoom 1 5\n"; for (int i = 0; i < 17; ++i) many += "9\t\t\n"; Check(lb::ParseRoom(many, 5, r) == lb::Read::Bad, "too many rows");

    wchar_t temp[MAX_PATH]{}; GetTempPathW(MAX_PATH, temp);
    const std::wstring base = std::wstring(temp) + L"abyss-lan-board-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(base.c_str(), nullptr);
    Lan lan; lan.names = {{11, "Host"}, {12, "Guest"}}; End he{&lan, 11}, ge{&lan, 12};
    lb::Board hb, gb; hb.root = base + L"\\h"; gb.root = base + L"\\g"; hb.log = gb.log = TestLog;
    CreateDirectoryW(hb.root.c_str(), nullptr); CreateDirectoryW(gb.root.c_str(), nullptr);
    auto end = [](End& e) { auto a = Endpoint(e); a.friendCount = &lb::Count; a.friendAt = &lb::At; a.presence = &lb::Presence; a.setPresence = &lb::SetPresence; return a; };
    Net host, guest; host.Attach(end(he), FakeBridge(), TestLog, true); guest.Attach(end(ge), FakeBridge(), TestLog, true);
    AtHall(he, 100, 11); AtHall(ge, 200, 12); he.bridge.st.backend = ge.bridge.st.backend = 2;
    Party hp = Room(100, 11, 11, {11}), gp = Room(200, 12, 12, {12}); std::uint64_t now = 90000; logs.clear();
    auto games = [&](int steps) { for (int i = 0; i < steps; ++i) { cur = &he; lb::here = &hb; host.Tick(now, hp); cur = &ge; lb::here = &gb; guest.Tick(now, gp); cur = nullptr; now += 250; } lb::here = &lb::board; };
    auto carry = [&](const lb::Board& from, Id id, const lb::Board& to) {
        const auto say = Split(Text(from.root + lb::SayName), '\n'); Check(say.size() == 4 && say[0] == lb::SayMagic, "a whole say file");
        Put(to.root + lb::RoomName, lb::RoomMagic + std::to_string(lb::UnixMs()) + "\n" + std::to_string(id) + "\t" + say[1] + "\t" + say[2] + "\n");
    };
    auto launchers = [&] { carry(hb, 11, gb); carry(gb, 12, hb); };
    games(1); Check(Text(hb.root + lb::SayName) == "EldenNR-LanSay 1\n\n\n" && host.Read().lan && host.Read().count == 0, "says it can be invited; nobody listed yet");
    launchers(); games(1);
    auto h = host.Read(); Check(h.ready && h.count == 1 && RowFor(h, 12) && RowFor(h, 12)->state == PeerState::Online && RowFor(h, 12)->name == "Guest" && lan.writes == 0, "the teammate is listed, Steam's rich presence is not used");
    host.Invite(12); games(1); launchers(); games(1);
    auto g = guest.Read(); Check(g.stage == CardStage::Invited && g.from == 11 && g.fromName == "Host", "the invitation arrives");
    guest.Accept(); games(1); Check(ge.bridge.joins.size() == 1 && ge.bridge.joins[0] == std::make_pair(Id(100), Id(11)), "accept joins the host's room");
    launchers(); games(1); Check(RowFor(host.Read(), 12)->state == PeerState::Joining, "the answer arrives");
    AtHall(ge, 100, 11); ge.bridge.st.backend = 2; ge.bridge.st.joinState = 7; gp = Room(100, 11, 12, {11, 12}); hp = Room(100, 11, 11, {11, 12}); games(2);
    Check(guest.Read().stage == CardStage::Joined && RowFor(host.Read(), 12)->state == PeerState::InRoom && host.Read().roomCount == 2, "in the room");
    Check(Text(hb.root + lb::SayName) == "EldenNR-LanSay 1\n\n\n", "the invitation is withdrawn");
    Put(hb.root + lb::RoomName, lb::RoomMagic + std::to_string(lb::UnixMs() - 16000) + "\n12\t\t\n"); games(1);
    Check(host.Read().lan && host.Read().count == 0 && Logged("ABYSS_LAN_BOARD|room=stale") == 1, "launcher closed: the list empties");
    // the launcher holding the file open does not lose a record
    lb::here = &hb; const HANDLE held = CreateFileW((hb.root + lb::SayName).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    Check(!lb::SetPresence(nullptr, InviteKey, "later") && hb.unsaid, "refused while held"); CloseHandle(held);
    lb::Count(nullptr, 4); Check(Text(hb.root + lb::SayName) == "EldenNR-LanSay 1\nlater\n\n" && !hb.unsaid, "written on the next step"); lb::here = &lb::board;
    // the emulator's backend behind a real-Steam launch turns it off
    he.bridge.st.backend = 1; games(1); Check(!host.Read().lan, "another backend: off");
    for (const auto& b : {hb.root, gb.root}) { for (const wchar_t* f : {lb::SayName, lb::RoomName, lb::SayTemp}) DeleteFileW((b + f).c_str()); RemoveDirectoryW(b.c_str()); }
    RemoveDirectoryW(base.c_str());

    SetEnvironmentVariableW(L"ELDENNR_LAN_MODE", L"steam"); SetEnvironmentVariableW(L"ELDENNR_LAN_RUN_ROOT", L"C:\\run"); SetEnvironmentVariableW(L"ELDENNR_STEAM_LAN", nullptr);
    Check(!Net::LanLaunch(), "an ordinary Steam game: Steam's own invite window");
    SetEnvironmentVariableW(L"ELDENNR_STEAM_LAN", L"1"); Check(Net::LanLaunch(), "a launcher room on real Steam");
    SetEnvironmentVariableW(L"ELDENNR_LAN_MODE", L"esl"); Check(Net::LanLaunch() && !lb::Launched(), "the emulator as before");
    for (const wchar_t* v : {L"ELDENNR_LAN_MODE", L"ELDENNR_LAN_RUN_ROOT", L"ELDENNR_STEAM_LAN"}) SetEnvironmentVariableW(v, nullptr);
}

// ---- the game's own 邀请成员 (abyss_lan_native_invite.h): slots from the flat wrappers, then fake
// emulator interfaces whose vtables get the hooks, called the way the game calls them.
namespace fake_native {
int invites, connects, overlays; std::uint64_t lobby; std::string page; bool overlayReal;
void __fastcall Invite(void*, std::uint64_t l) { ++invites; lobby = l; }
void __fastcall Connect(void*, const char*) { ++connects; }
void __fastcall Overlay(void*, const char* p) { ++overlays; page = p ? p : ""; }
bool __fastcall Enabled(void*) { return overlayReal; }
void __fastcall Other(void*) {}
void* friendsVt[0x260 / 8 + 1]; void* utilsVt[0x20];
struct Iface { void** vt; } friends{friendsVt}, utils{utilsVt};
template <class F, class... A> auto Call(Iface& i, int off, A... a) { return reinterpret_cast<F>(i.vt[off / 8])(&i, a...); }
}  // namespace fake_native
static void NativeInvite(const wchar_t* steamApi) {
    namespace n = abyss_lan_native; namespace f = fake_native;
    using InviteFn = void(__fastcall*)(void*, std::uint64_t); using TextFn = void(__fastcall*)(void*, const char*); using BoolFn = bool(__fastcall*)(void*);
    const unsigned char rexJump[] = {0x48, 0x8B, 0x01, 0x48, 0xFF, 0xA0, 0x08, 0x01, 0x00, 0x00}, jump[] = {0x48, 0x8B, 0x01, 0xFF, 0xA0, 0x58, 0x02, 0x00, 0x00},
        shortJump[] = {0x48, 0x8B, 0x01, 0xFF, 0x60, 0x18}, odd[] = {0x48, 0x8B, 0x01, 0xFF, 0xA0, 0x09, 0x01, 0x00, 0x00}, call[] = {0x48, 0x8B, 0x01, 0xFF, 0x90, 0x08, 0x01, 0x00, 0x00},
        other[] = {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8D, 0x0D, 0x00, 0x00, 0x00};
    Check(n::SlotOffset(rexJump) == 0x108 && n::SlotOffset(jump) == 0x258 && n::SlotOffset(shortJump) == 0x18, "flat wrapper slots decode");
    Check(n::SlotOffset(odd) == -1 && n::SlotOffset(call) == -1 && n::SlotOffset(other) == -1 && n::SlotOffset(nullptr) == -1, "anything else is no slot");
    Check(n::InvitePage("LobbyInvite") && n::InvitePage("lobbyinvite") && n::InvitePage("Friends"), "invite pages");
    Check(!n::InvitePage("Achievements") && !n::InvitePage("") && !n::InvitePage(nullptr), "other pages pass");
    if (steamApi) {   // the game's own steam_api64.dll (4df999c0): the slots this build expects
        const HMODULE api = LoadLibraryExW(steamApi, nullptr, DONT_RESOLVE_DLL_REFERENCES);
        Check(api != nullptr, "steam_api64.dll loads");
        const n::Slots s = n::SlotsFrom(api);
        Check(s.invite == 0x108 && s.inviteConnect == 0x258 && s.overlay == 0xE0 && s.overlayEnabled == 0x88, "the game's steam_api64 names the slots");
        FreeLibrary(api);
    }
    Check(n::SlotsFrom(nullptr).invite == -1, "no steam_api64: no slots");

    for (auto& e : f::friendsVt) e = reinterpret_cast<void*>(&f::Other);
    for (auto& e : f::utilsVt) e = reinterpret_cast<void*>(&f::Other);
    f::friendsVt[0x108 / 8] = reinterpret_cast<void*>(&f::Invite); f::friendsVt[0x258 / 8] = reinterpret_cast<void*>(&f::Connect);
    f::friendsVt[0xE0 / 8] = reinterpret_cast<void*>(&f::Overlay); f::utilsVt[0x88 / 8] = reinterpret_cast<void*>(&f::Enabled);
    const n::Slots slots{0x108, 0x258, 0xE0, 0x88};
    logs.clear(); n::state.log = TestLog;
    // a LAN game with no bridge yet: nothing goes in
    n::Track(false, &f::friends, &f::utils, nullptr, TestLog);
    Check(!n::state.tried && !n::state.active && f::friendsVt[0x108 / 8] == reinterpret_cast<void*>(&f::Invite), "not on LAN: no hooks");
    Check(n::Install(&f::friends, &f::utils, slots) == 4 && Logged("ABYSS_LAN_NATIVE_HOOK|call=") == 4, "four hooks go in");
    n::state.tried = true;
    Check(n::Install(&f::friends, &f::utils, slots) == 4 && Logged("ABYSS_LAN_NATIVE_HOOK|call=") == 4, "a second install changes nothing");
    // hooked but not active (real Steam behind a LAN launch): everything reaches the emulator
    f::Call<InviteFn>(f::friends, 0x108, 76561198000000077ull);
    f::Call<TextFn>(f::friends, 0x258, "+connect"); f::Call<TextFn>(f::friends, 0xE0, "LobbyInvite");
    f::overlayReal = false;
    Check(f::invites == 1 && f::lobby == 76561198000000077ull && f::connects == 1 && f::overlays == 1 && !n::TakeOpen(), "inactive: passed through");
    Check(!f::Call<BoolFn>(f::utils, 0x88), "inactive: the overlay is what it is");
    // LAN with the emulator behind it
    n::Track(true, &f::friends, &f::utils, nullptr, TestLog);
    Check(n::state.active && Logged("ABYSS_LAN_NATIVE_ACTIVE|on=1") == 1, "active on LAN");
    f::Call<InviteFn>(f::friends, 0x108, 76561198000000077ull);
    Check(f::invites == 1 && n::TakeOpen() && !n::TakeOpen(), "invite button opens the list, once");
    f::Call<TextFn>(f::friends, 0x258, "+connect");
    f::Call<TextFn>(f::friends, 0xE0, "Friends");
    Check(f::connects == 1 && f::overlays == 1 && n::TakeOpen() && Logged("ABYSS_LAN_NATIVE_INVITE|call=") == 3, "connect-string and the friends page too");
    f::Call<TextFn>(f::friends, 0xE0, "Achievements");
    Check(f::overlays == 2 && f::page == "Achievements" && !n::TakeOpen() && Logged("ABYSS_LAN_NATIVE_OVERLAY|page=Achievements") == 1, "other pages pass, logged");
    Check(f::Call<BoolFn>(f::utils, 0x88) && f::Call<BoolFn>(f::utils, 0x88) && Logged("ABYSS_LAN_NATIVE_OVERLAY_ENABLED") == 1, "the overlay reads as working, said once");
    f::overlayReal = true; Check(f::Call<BoolFn>(f::utils, 0x88), "a working overlay stays working");
    // [Lan] native_invite=0, or the bridge drops LAN: back to the emulator
    n::state.wanted = false; n::Track(true, &f::friends, &f::utils, nullptr, TestLog);
    f::Call<InviteFn>(f::friends, 0x108, 5ull); f::overlayReal = false;
    Check(!n::state.active && f::invites == 2 && !n::TakeOpen() && !f::Call<BoolFn>(f::utils, 0x88), "switched off: passed through");
    n::state.wanted = true; n::Track(true, &f::friends, &f::utils, nullptr, TestLog); n::Track(false, &f::friends, &f::utils, nullptr, TestLog);
    f::Call<InviteFn>(f::friends, 0x108, 6ull);
    Check(f::invites == 3 && !n::TakeOpen() && Logged("ABYSS_LAN_NATIVE_ACTIVE|on=0") == 2, "LAN off: passed through");
    // a slot that is not there, or an entry outside any module, is left alone
    void* original = nullptr; std::vector<unsigned char> heap(16);
    Check(!n::Patch(&f::friends, -1, "none", reinterpret_cast<void*>(&f::Other), original) && Logged("ABYSS_LAN_NATIVE_HOOK|call=none|ok=0|reason=slot") == 1, "no slot: no patch");
    f::friendsVt[0x10 / 8] = heap.data();
    Check(!n::Patch(&f::friends, 0x10, "loose", reinterpret_cast<void*>(&f::Other), original) && f::friendsVt[0x10 / 8] == heap.data() && !original &&
          Logged("ABYSS_LAN_NATIVE_HOOK|call=loose|ok=0|reason=target") == 1, "an entry outside any module: no patch");
    n::state.log = nullptr;
}

int main(int argc, char** argv) {
    const std::wstring steamApi = argc > 1 ? std::wstring(argv[1], argv[1] + std::strlen(argv[1])) : std::wstring();
    try {
        Codec();
        Invitations();
        FriendFlicker();
        BoardRooms();
        NativeInvite(steamApi.empty() ? nullptr : steamApi.c_str());
    } catch (const std::exception& e) {
        std::cerr << "FAIL after " << checks << " checks: " << e.what() << "\n";
        for (std::size_t i = logs.size() > 30 ? logs.size() - 30 : 0; i < logs.size(); ++i) std::cerr << "  " << logs[i] << "\n";
        return 1;
    }
    std::cout << "LAN invite tests PASS (" << checks << " checks)\n";
    return 0;
}

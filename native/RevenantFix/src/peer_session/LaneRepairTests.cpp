// Two LaneRepair engines over a model of the LAN emulator's message sessions.
// The model follows what the shipped steamclient64.dll did in the harness
// in the offline harness: NEW to an existing
// connection only updates the peer id and sends no ACCEPT; DATA whose sender id
// does not match is dropped; CloseSessionWithUser sends END and erases; END
// marks dead. Each direction is one FIFO shared by SNM and legacy traffic.
#include "LaneRepair.hpp"
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>
using namespace peer_session::lane;

static int checks = 0, failed = 0;
static void Check(bool ok, const char* label) {
    ++checks;
    if (!ok) { ++failed; std::printf("FAIL %s\n", label); }
}
constexpr uint64_t kA = 0x0110000100000101ULL, kB = 0x0110000100000202ULL;
constexpr int kGameChannel = 5;

struct Event {
    enum Kind { New, Accept, End, Data, Legacy } kind;
    unsigned id_from = 0;
    int channel = 0;
    std::string payload;
    uint64_t due = 0;
};
struct Conn { unsigned id = 0, remote = 0; bool dead = false, accepted = false; };

struct World;
struct Side final : Io {
    World* world = nullptr;
    uint64_t self = 0, peer = 0;
    bool runs_engine = true, repair = true, answers = true, game_sends = true, auto_accept = true;
    Engine engine;
    uint32_t epoch = 0;
    std::map<uint64_t, Conn> conns;
    unsigned counter = 0;
    std::deque<std::string> inbox[100];
    std::deque<std::pair<uint64_t, Packet>> legacy_inbox;
    bool held = false;
    std::vector<std::pair<int, std::string>> held_queue;
    uint64_t last_send = 0;
    unsigned game_seq = 0;
    std::vector<unsigned> got;  // game sequence numbers received from the peer
    std::vector<std::string> logs;
    unsigned lane_snm_sends = 0, legacy_beats = 0, closes = 0, holds = 0;

    void Restart(uint32_t new_epoch) {
        engine = Engine{};
        epoch = new_epoch;
        conns.clear();
        for (auto& q : inbox) q.clear();
        legacy_inbox.clear();
        held = false;
        held_queue.clear();
        last_send = 0;
        engine.Configure(self, epoch, repair);
    }
    void Push(Event e);
    int SnmSend(int channel, const std::string& data, int flags);
    void CloseConn() { Event e{Event::End}; Push(e); conns.erase(peer); }

    // Io
    bool SendLegacy(uint64_t, const Packet& p) override {
        if (p.type == kLegacyBeat) ++legacy_beats;
        Event e{Event::Legacy};
        e.payload.assign(reinterpret_cast<const char*>(&p), sizeof p);
        Push(e);
        return true;
    }
    int SendSnm(uint64_t, const Packet& p) override {
        ++lane_snm_sends;
        return SnmSend(kChannel, std::string(reinterpret_cast<const char*>(&p), sizeof p), 8);
    }
    bool HasSession(uint64_t) override { return conns.count(peer) != 0; }
    void Close(uint64_t) override { ++closes; CloseConn(); }
    bool Accept(uint64_t) override {
        auto it = conns.find(peer);
        if (it == conns.end()) return false;
        it->second.accepted = true;
        return true;
    }
    void Hold(uint64_t) override { held = true; ++holds; }
    uint32_t Release(uint64_t) override {
        held = false;
        auto queue = std::move(held_queue);
        held_queue.clear();
        for (auto& m : queue) SnmSend(m.first, m.second, 8);
        return static_cast<uint32_t>(queue.size());
    }
    void Log(const char* line) override { logs.emplace_back(line); }

    // The game's own send, through the hook.
    void GameSend(uint64_t now) {
        char text[32];
        std::snprintf(text, sizeof text, "%u", ++game_seq);
        last_send = now;
        if (held) held_queue.emplace_back(kGameChannel, text);
        else SnmSend(kGameChannel, text, 8);
    }
    unsigned Count(const char* needle) const {
        unsigned n = 0;
        for (auto& l : logs) n += l.find(needle) != std::string::npos;
        return n;
    }
};

struct World {
    Side a, b;
    std::deque<Event> wire[2];  // 0: a->b, 1: b->a
    uint64_t now = 0;
    bool drop_next_new_from_b = false;
    World(bool repair_a = true, bool repair_b = true) {
        a.world = b.world = this;
        a.self = kA; a.peer = kB; b.self = kB; b.peer = kA;
        a.repair = repair_a; b.repair = repair_b;
        a.Restart(0x1111); b.Restart(0x2222);
    }
    Side& Other(Side& s) { return &s == &a ? b : a; }
    void Deliver(Side& to, Event& e) {
        Side& from = Other(to);
        auto it = to.conns.find(from.self);
        switch (e.kind) {
        case Event::New:
            if (it == to.conns.end()) {
                Conn c; c.id = ++to.counter; c.remote = e.id_from;
                to.conns[from.self] = c;
                Event acc{Event::Accept}; acc.id_from = c.id; to.Push(acc);
                if (to.auto_accept) to.conns[from.self].accepted = true;  // game accepts the session request
            } else {
                it->second.remote = e.id_from;
                it->second.dead = false;
            }
            break;
        case Event::Accept:
            if (it != to.conns.end()) it->second.remote = e.id_from;
            break;
        case Event::End:
            if (it != to.conns.end()) it->second.dead = true;
            break;
        case Event::Data:
            if (it != to.conns.end() && it->second.remote == e.id_from) to.inbox[e.channel].push_back(e.payload);
            break;
        case Event::Legacy: {
            Packet p;
            std::memcpy(&p, e.payload.data(), sizeof p);
            to.legacy_inbox.emplace_back(from.self, p);
            break;
        }
        }
    }
    void Pump(Side& s) {
        // Provider dispatch first, then what RevenantFix reads on its tick.
        while (!s.inbox[kChannel].empty()) {
            Packet p;
            std::memcpy(&p, s.inbox[kChannel].front().data(), sizeof p);
            s.inbox[kChannel].pop_front();
            if (s.runs_engine) s.engine.OnSnm(s.peer, p, now, s);
        }
        while (!s.legacy_inbox.empty()) {
            auto m = s.legacy_inbox.front();
            s.legacy_inbox.pop_front();
            if (!s.runs_engine) continue;
            if (!s.answers && m.second.type == kRequest) continue;
            s.engine.OnLegacy(m.first, m.second, now, s);
        }
        while (!s.inbox[kGameChannel].empty()) {
            s.got.push_back(static_cast<unsigned>(std::stoul(s.inbox[kGameChannel].front())));
            s.inbox[kGameChannel].pop_front();
        }
        if (s.runs_engine) {
            s.engine.NoteLocalSend(s.peer, s.last_send);
            s.engine.Advance(now, s);
        }
    }
    // 10 ms steps; RevenantFix ticks every 100 ms, games send every 200 ms.
    void Run(uint64_t until) {
        while (now < until) {
            now += 10;
            for (int d = 0; d < 2; ++d) {
                Side& to = d == 0 ? b : a;
                while (!wire[d].empty() && wire[d].front().due <= now) {
                    Event e = wire[d].front();
                    wire[d].pop_front();
                    Deliver(to, e);
                }
            }
            if (now % 100 == 0) { Pump(a); Pump(b); }
            if (now % 200 == 0) {
                if (a.game_sends) a.GameSend(now);
                if (b.game_sends) b.GameSend(now);
            }
        }
    }
};

void Side::Push(Event e) {
    if (e.kind == Event::New && this == &world->b && world->drop_next_new_from_b) {
        world->drop_next_new_from_b = false;
        return;
    }
    e.due = world->now + 20;
    world->wire[this == &world->a ? 0 : 1].push_back(e);
}
int Side::SnmSend(int channel, const std::string& data, int flags) {
    auto it = conns.find(peer);
    if (it == conns.end() || (it->second.dead && (flags & 32))) {
        Conn c; c.id = ++counter; c.accepted = true;
        conns[peer] = c;
        Event n{Event::New}; n.id_from = c.id; Push(n);
        it = conns.find(peer);
    }
    if (it->second.dead) return 3;
    Event d{Event::Data}; d.id_from = it->second.id; d.channel = channel; d.payload = data;
    Push(d);
    return 1;
}

// Every game message sent at or after `from_seq` arrived exactly once, in order.
static bool InOrderFrom(const Side& receiver, unsigned from_seq, unsigned last_seq) {
    unsigned expect = from_seq;
    for (unsigned v : receiver.got) {
        if (v < from_seq) continue;
        if (v != expect) return false;
        ++expect;
    }
    return expect > last_seq;
}
static unsigned SeqAt(const Side& s) { return s.game_seq; }
static void Dump(const Side& s, const char* name) {
    for (auto& l : s.logs) std::printf("  %s %s\n", name, l.c_str());
}

static void Healthy() {
    World w;
    w.Run(60000);
    Check(w.a.Count("lane_stale") == 0 && w.b.Count("lane_stale") == 0, "healthy pair never looks stale");
    Check(w.a.engine.Stats().repairs == 0 && w.b.engine.Stats().repairs == 0, "healthy pair never repairs");
    Check(w.a.holds == 0 && w.b.holds == 0 && w.a.closes == 0 && w.b.closes == 0, "healthy pair never holds or closes");
    Check(InOrderFrom(w.b, 1, SeqAt(w.a) - 2) && InOrderFrom(w.a, 1, SeqAt(w.b) - 2), "healthy pair delivers everything");
    Check(w.a.lane_snm_sends > 40 && w.a.legacy_beats > 40, "beats run on both lanes once peers know each other");
}

static void RestartB(bool by_close) {
    World w;
    w.Run(20000);
    if (by_close) {
        w.b.CloseConn();  // nrsc LeaveLobby closes every peer session, then rejoins
    } else {
        w.b.Restart(0x3333);
        w.b.game_sends = false;
        w.Run(22000);
        w.b.game_sends = true;
    }
    const unsigned a_seq_after_break = SeqAt(w.a) + 1;
    w.Run(24000);
    bool lost = true;
    for (unsigned v : w.b.got) if (v >= a_seq_after_break) lost = false;
    Check(lost, by_close ? "model reproduces A->B loss after B closes its session" : "model reproduces A->B loss after B restarts");
    w.Run(60000);
    const auto& sb = w.b.engine.Stats();
    const auto& sa = w.a.engine.Stats();
    Check(sb.stale == 1 && sb.repairs == 1 && sb.completed == 1, "receiver detects once and completes one repair");
    Check(sa.answered == 1 && sa.repairs == 0, "sender answers; it starts no repair of its own");
    Check(sb.recovered == 1 && w.b.Count("lane_recovered") == 1, "receiver logs SNM beats arriving again");
    Check(w.a.holds == 1 && w.b.holds == 1 && w.a.closes == 1 && w.b.closes == 1, "one hold and one close per side");
    // Everything A's game sent from the moment B asked arrives, in order.
    unsigned first = 0;
    for (unsigned v : w.b.got) if (v >= a_seq_after_break) { first = v; break; }
    Check(first && InOrderFrom(w.b, first, SeqAt(w.a) - 2), "A->B delivers every message after the repair, in order");
    const unsigned b_from = SeqAt(w.b) > 150 ? SeqAt(w.b) - 150 : 1;
    Check(InOrderFrom(w.a, b_from, SeqAt(w.b) - 2), "B->A unaffected by the repair");
    Check(w.a.held_queue.empty() && w.b.held_queue.empty() && !w.a.held && !w.b.held, "no sends left held");
    w.Run(120000);
    Check(w.b.engine.Stats().repairs == 1 && w.a.engine.Stats().repairs == 0, "no repair loop after recovery");
    if (failed) { Dump(w.a, "A"); Dump(w.b, "B"); }
}

static void BothWays() {
    World w;
    w.Run(20000);
    w.b.Restart(0x4444);
    w.drop_next_new_from_b = true;  // B's CONNECTION_NEW lost: both directions mismatch
    w.Run(24000);
    const unsigned a_mark = SeqAt(w.a), b_mark = SeqAt(w.b);
    bool a_to_b = false, b_to_a = false;
    for (unsigned v : w.b.got) if (v > a_mark - 10) a_to_b = true;
    for (unsigned v : w.a.got) if (v > 100 && v <= b_mark) b_to_a = true;
    Check(!a_to_b && !b_to_a, "model reproduces loss in both directions");
    w.Run(70000);
    const unsigned repairs = w.a.engine.Stats().repairs + w.b.engine.Stats().repairs;
    const unsigned completed = w.a.engine.Stats().completed + w.b.engine.Stats().completed;
    Check(completed == 1, "one completed repair fixes both directions");
    Check(repairs <= 2, "simultaneous detections resolve by id, no request storm");
    const unsigned a_last = SeqAt(w.a), b_last = SeqAt(w.b);
    w.Run(80000);
    Check(InOrderFrom(w.b, a_last, SeqAt(w.a) - 2) && InOrderFrom(w.a, b_last, SeqAt(w.b) - 2), "both directions deliver after the repair");
    if (failed) { Dump(w.a, "A"); Dump(w.b, "B"); }
}

static void ObserveOnly() {
    World w(false, false);
    w.Run(20000);
    w.b.Restart(0x5555);
    w.Run(60000);
    Check(w.b.Count("lane_stale") == 1 && w.b.Count("repair=off_not_lan") == 1, "observe-only logs the stale lane once");
    Check(w.a.holds + w.b.holds + w.a.closes + w.b.closes == 0, "observe-only never holds or closes");
    Check(w.a.engine.Stats().repairs + w.b.engine.Stats().repairs == 0, "observe-only never requests");
}

static void OldPeer() {
    World w;
    w.a.runs_engine = false;  // A has an older RevenantFix
    w.Run(60000);
    Check(w.b.lane_snm_sends == 0, "no SNM beats toward a peer that never sent a legacy beat");
    Check(w.b.legacy_beats >= 10 && w.b.legacy_beats <= 13, "legacy beats toward an unknown peer only every 5 s");
    w.b.Restart(0x6666);
    w.Run(120000);
    Check(w.b.engine.Stats().repairs == 0 && w.b.holds == 0, "never repairs against an old peer");
}

static void NoAnswer() {
    World w;
    w.Run(20000);
    w.b.Restart(0x7777);
    w.a.answers = false;  // A ignores requests
    w.Run(200000);
    const auto& s = w.b.engine.Stats();
    Check(s.repairs == kMaxFailedRepairs && s.timeouts == kMaxFailedRepairs, "unanswered requests time out and stop after three");
    Check(w.b.Count("step=gave_up") == 1, "giving up is logged once");
    Check(!w.b.held && w.b.held_queue.empty(), "timeouts release held sends");
    // Held time is bounded by the step timeout each attempt.
    Check(w.b.Count("step=timeout") == kMaxFailedRepairs, "each attempt ends in one timeout");
}

static void Idle() {
    World w;
    w.a.game_sends = w.b.game_sends = false;
    w.Run(60000);
    Check(w.a.legacy_beats + w.b.legacy_beats + w.a.lane_snm_sends + w.b.lane_snm_sends == 0, "no beats without game traffic");
}

static void Validation() {
    struct NullIo final : Io {
        unsigned calls = 0;
        bool SendLegacy(uint64_t, const Packet&) override { ++calls; return true; }
        int SendSnm(uint64_t, const Packet&) override { ++calls; return 1; }
        bool HasSession(uint64_t) override { return true; }
        void Close(uint64_t) override { ++calls; }
        bool Accept(uint64_t) override { ++calls; return true; }
        void Hold(uint64_t) override { ++calls; }
        uint32_t Release(uint64_t) override { return 0; }
        void Log(const char*) override {}
    } io;
    Engine e;
    e.Configure(kA, 0x1234, true);
    Packet p; p.type = kRequest; p.sender = kB; p.target = kA; p.epoch = 9; p.value = 5; p.flags = kFlagRepairs;
    Packet bad = p; bad.sender = kA + 7;
    e.OnLegacy(kB, bad, 1000, io);
    bad = p; bad.target = kA + 1; e.OnLegacy(kB, bad, 1000, io);
    bad = p; bad.magic = 0; e.OnLegacy(kB, bad, 1000, io);
    bad = p; bad.version = 2; e.OnLegacy(kB, bad, 1000, io);
    bad = p; bad.epoch = 0; e.OnLegacy(kB, bad, 1000, io);
    Check(io.calls == 0, "spoofed, misaddressed or foreign packets are ignored");
    e.OnLegacy(kB, p, 1000, io);
    Check(io.calls == 3, "valid request: hold, close, closed reply");
    Packet go = p; go.type = kGo; go.value = 6;
    e.OnLegacy(kB, go, 1100, io);
    Check(io.calls == 3, "go with a wrong nonce is ignored");
    e.Advance(1000 + kStepTimeoutMs + 1, io);
    Check(e.Lookup(kB)->stage == Stage::Idle, "sender side times out too");
}

int main() {
    Healthy();
    RestartB(false);
    RestartB(true);
    BothWays();
    ObserveOnly();
    OldPeer();
    NoAnswer();
    Idle();
    Validation();
    std::printf("LANE_REPAIR_TESTS checks=%d passed=%d failed=%d model=gbe_fork_harness_semantics\n", checks, checks - failed, failed);
    return failed ? 1 : 0;
}

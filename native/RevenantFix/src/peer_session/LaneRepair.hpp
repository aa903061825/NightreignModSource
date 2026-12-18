#pragma once
#include <cstdint>
#include <cstdio>

// One-way SteamNetworkingMessages repair for the LAN emulator (gbe_fork).
//
// The emulator keeps a per-peer message connection with a local id and the
// peer's id. When one side restarts or closes its session (lobby leave), the
// side that kept running still has its old connection. The new side's
// CONNECTION_NEW only updates the old side's peer id; no ACCEPT comes back, so
// the new side never learns the old side's id and drops everything the old
// side sends (DATA id mismatch). Both report Connected and every send returns
// OK; the legacy P2P lane keeps working. Verified against the shipped
// steamclient64.dll
//
// Detection: each side sends a 1 s beat on both lanes to peers it is talking
// to. The legacy beat carries how many SNM beats were sent; the receiver sees
// the SNM lane dead when that count runs ahead of what arrived.
// Repair (receiver Y cannot hear sender X), all control over the legacy lane,
// which shares the emulator's per-peer TCP stream with SNM:
//   Y: hold sends to X, Request ->
//   X: hold sends to Y, CloseSessionWithUser(Y), Closed ->
//   Y: CloseSessionWithUser(X), Go ->
//   X: SNM beat (fresh CONNECTION_NEW; Y has no connection, so it ACCEPTs),
//      flush held sends, Done ->
//   Y: AcceptSessionWithUser(X), flush held sends.
// Both sides end with fresh, matching connections.
namespace peer_session::lane {

constexpr uint32_t kMagic = 0x4C4D4E53;  // "SNML"
constexpr uint16_t kVersion = 1;
// RevenantFix channels: 77 SNM control, 78 legacy startup preflight.
constexpr int kChannel = 79;
enum Type : uint8_t { kLegacyBeat = 1, kSnmBeat = 2, kRequest = 3, kClosed = 4, kGo = 5, kDone = 6 };
constexpr uint8_t kFlagRepairs = 1;  // sender answers repair requests

#pragma pack(push, 1)
struct Packet {
    uint32_t magic = kMagic;
    uint16_t version = kVersion;
    uint8_t type = 0;
    uint8_t flags = 0;
    uint64_t sender = 0;
    uint64_t target = 0;
    uint32_t epoch = 0;  // sender process instance
    uint32_t value = 0;  // beats: SNM beats sent toward target; repair: nonce
};
#pragma pack(pop)
static_assert(sizeof(Packet) == 32);

constexpr uint64_t kBeatMs = 1000;
constexpr uint64_t kUnknownPeerBeatMs = 5000;  // until the peer is seen running this code
constexpr uint64_t kActiveMs = 15000;          // local SNM sends toward the peer this recent
constexpr uint64_t kLegacyFreshMs = 3000;
constexpr uint32_t kMissingBeats = 5;
constexpr uint64_t kSilentMs = 5000;
constexpr uint64_t kStepTimeoutMs = 3000;
constexpr uint64_t kCooldownMs = 20000;
constexpr uint32_t kMaxFailedRepairs = 3;  // per peer instance
constexpr int kMaxPeers = 16;

enum class Stage : uint8_t { Idle, Asked, GoSent, ClosedWait };
inline const char* StageName(Stage s) {
    switch (s) {
    case Stage::Idle: return "idle";
    case Stage::Asked: return "asked";
    case Stage::GoSent: return "go_sent";
    default: return "closed_wait";
    }
}

// Side effects, implemented by the runtime (real provider) or a fixture.
struct Io {
    virtual bool SendLegacy(uint64_t peer, const Packet& p) = 0;
    virtual int SendSnm(uint64_t peer, const Packet& p) = 0;  // direct, never held
    virtual bool HasSession(uint64_t peer) = 0;
    virtual void Close(uint64_t peer) = 0;
    virtual bool Accept(uint64_t peer) = 0;
    virtual void Hold(uint64_t peer) = 0;
    virtual uint32_t Release(uint64_t peer) = 0;  // flush held sends in order; returns count
    virtual void Log(const char* line) = 0;
protected:
    ~Io() = default;
};

struct Peer {
    uint64_t id = 0;
    uint64_t last_local_send = 0;
    uint32_t epoch = 0;  // peer instance; 0 = never heard from its RevenantFix
    bool repairs = false;
    bool have_beat = false;
    uint64_t last_legacy = 0;
    uint32_t reported = 0;   // peer's SNM beats sent toward us
    uint32_t baseline = 0;   // reported value counting starts from
    uint32_t snm_seq = 0;    // newest SNM beat that arrived
    uint64_t last_snm = 0;
    uint64_t silence_from = 0;
    uint32_t snm_sent = 0;   // our SNM beats toward the peer
    uint64_t next_beat = 0;
    Stage stage = Stage::Idle;
    uint32_t nonce = 0;
    uint64_t stage_since = 0;
    uint64_t last_repair = 0;
    uint32_t failed = 0;
    bool stale_noted = false;
    bool await_recovery = false;
};

struct Counters {
    uint32_t stale = 0, repairs = 0, completed = 0, timeouts = 0, answered = 0, recovered = 0;
};

class Engine {
    Peer peers_[kMaxPeers]{};
    uint64_t self_ = 0;
    uint32_t epoch_ = 0;
    bool repair_ = false;
    uint32_t nonce_counter_ = 0;
    Counters counters_{};

    template <typename... A> void Log(Io& io, const char* fmt, A... a) {
        char line[400];
        std::snprintf(line, sizeof line, fmt, a...);
        io.Log(line);
    }
    Peer* Find(uint64_t id) {
        for (auto& p : peers_) if (p.id == id) return &p;
        return nullptr;
    }
    Peer* FindOrAdd(uint64_t id) {
        if (Peer* p = Find(id)) return p;
        for (auto& p : peers_) if (!p.id) { p = Peer{}; p.id = id; return &p; }
        return nullptr;  // table full: the peer is simply not covered
    }
    Packet Make(uint8_t type, uint64_t target, uint32_t value) const {
        Packet p;
        p.type = type;
        p.flags = repair_ ? kFlagRepairs : 0;
        p.sender = self_;
        p.target = target;
        p.epoch = epoch_;
        p.value = value;
        return p;
    }
    void NewInstance(Peer& p, uint32_t epoch, uint64_t now, Io& io) {
        if (p.stage != Stage::Idle) Finish(p, now, io, "peer_restarted");
        p.epoch = epoch;
        p.have_beat = false;
        p.reported = p.baseline = p.snm_seq = 0;
        p.last_snm = 0;
        p.silence_from = now;
        p.failed = 0;
        p.stale_noted = p.await_recovery = false;
    }
    void Finish(Peer& p, uint64_t now, Io& io, const char* outcome) {
        const uint32_t flushed = io.Release(p.id);
        Log(io, "lane_repair peer=%016llx step=%s stage=%s nonce=%08x flushed=%u",
            (unsigned long long)p.id, outcome, StageName(p.stage), p.nonce, flushed);
        p.stage = Stage::Idle;
        p.last_repair = now;
        // Count missing beats afresh from here.
        p.baseline = p.reported;
        p.silence_from = now;
        p.stale_noted = false;
    }
    void Begin(Peer& p, uint64_t now, Io& io) {
        p.stage = Stage::Asked;
        p.nonce = (epoch_ * 2654435761u) ^ (++nonce_counter_ * 40503u) ^ static_cast<uint32_t>(p.id);
        if (!p.nonce) p.nonce = 1;
        p.stage_since = now;
        ++counters_.repairs;
        io.Hold(p.id);
        io.SendLegacy(p.id, Make(kRequest, p.id, p.nonce));
        Log(io, "lane_repair peer=%016llx role=receiver step=request nonce=%08x", (unsigned long long)p.id, p.nonce);
    }

public:
    void Configure(uint64_t self, uint32_t epoch, bool repair) {
        self_ = self;
        epoch_ = epoch;
        repair_ = repair;
    }
    const Counters& Stats() const { return counters_; }
    const Peer* Lookup(uint64_t id) const {
        for (auto& p : peers_) if (p.id == id) return &p;
        return nullptr;
    }
    int PeerCount() const {
        int n = 0;
        for (auto& p : peers_) n += p.id && p.epoch ? 1 : 0;
        return n;
    }
    void NoteLocalSend(uint64_t peer, uint64_t when) {
        if (!peer || peer == self_) return;
        if (Peer* p = FindOrAdd(peer)) if (when > p->last_local_send) p->last_local_send = when;
    }

    void OnLegacy(uint64_t from, const Packet& in, uint64_t now, Io& io) {
        if (!self_ || in.magic != kMagic || in.version != kVersion || !from ||
            in.sender != from || in.target != self_ || !in.epoch) return;
        Peer* p = FindOrAdd(from);
        if (!p) return;
        if (in.epoch != p->epoch) {
            NewInstance(*p, in.epoch, now, io);
            Log(io, "lane_peer peer=%016llx epoch=%08x repairs=%d", (unsigned long long)from, in.epoch,
                (in.flags & kFlagRepairs) ? 1 : 0);
        }
        p->repairs = (in.flags & kFlagRepairs) != 0;
        p->last_legacy = now;
        switch (in.type) {
        case kLegacyBeat:
            if (!p->have_beat) {
                p->have_beat = true;
                p->baseline = in.value;
                p->silence_from = now;
            }
            p->reported = in.value;
            break;
        case kRequest: {
            // The peer cannot hear us. Equal ids cannot happen (sender != self).
            if (!repair_) {
                Log(io, "lane_repair peer=%016llx role=sender step=refused reason=repair_off", (unsigned long long)from);
                break;
            }
            if (p->stage == Stage::ClosedWait) {
                if (p->nonce == in.value) io.SendLegacy(from, Make(kClosed, from, p->nonce));
                break;
            }
            if ((p->stage == Stage::Asked || p->stage == Stage::GoSent) && self_ < from) break;  // ours proceeds
            // Our own request (if any) yields; keep holding what it queued.
            io.Hold(from);
            io.Close(from);
            p->stage = Stage::ClosedWait;
            p->nonce = in.value;
            p->stage_since = now;
            ++counters_.answered;
            io.SendLegacy(from, Make(kClosed, from, p->nonce));
            Log(io, "lane_repair peer=%016llx role=sender step=closed nonce=%08x", (unsigned long long)from, p->nonce);
            break;
        }
        case kClosed:
            if (p->stage != Stage::Asked || p->nonce != in.value) break;
            io.Close(from);
            p->stage = Stage::GoSent;
            p->stage_since = now;
            io.SendLegacy(from, Make(kGo, from, p->nonce));
            Log(io, "lane_repair peer=%016llx role=receiver step=go nonce=%08x", (unsigned long long)from, p->nonce);
            break;
        case kGo: {
            if (p->stage != Stage::ClosedWait || p->nonce != in.value) break;
            // First SNM traffic after both sides closed opens a fresh session from here.
            const int result = io.SendSnm(from, Make(kSnmBeat, from, ++p->snm_sent));
            const uint32_t nonce = p->nonce;
            Finish(*p, now, io, "reopened");
            io.SendLegacy(from, Make(kDone, from, nonce));
            Log(io, "lane_repair peer=%016llx role=sender step=done_sent nonce=%08x reopen_result=%d",
                (unsigned long long)from, nonce, result);
            break;
        }
        case kDone: {
            if (p->stage != Stage::GoSent || p->nonce != in.value) break;
            const bool accepted = io.Accept(from);
            Log(io, "lane_repair peer=%016llx role=receiver step=accept accepted=%d", (unsigned long long)from, accepted ? 1 : 0);
            Finish(*p, now, io, "completed");
            p->failed = 0;
            p->await_recovery = true;
            ++counters_.completed;
            break;
        }
        default: break;
        }
    }

    void OnSnm(uint64_t from, const Packet& in, uint64_t now, Io& io) {
        if (!self_ || in.magic != kMagic || in.version != kVersion || in.type != kSnmBeat ||
            !from || in.sender != from || in.target != self_ || !in.epoch) return;
        Peer* p = FindOrAdd(from);
        if (!p) return;
        if (in.epoch != p->epoch) NewInstance(*p, in.epoch, now, io);
        // The sender's reopen beat lands mid-repair; report recovery once, after it.
        if (p->stage == Stage::Idle && (p->stale_noted || p->await_recovery)) {
            Log(io, "lane_recovered peer=%016llx silent_ms=%llu after_repair=%d", (unsigned long long)from,
                (unsigned long long)(now - (p->last_snm > p->silence_from ? p->last_snm : p->silence_from)),
                p->await_recovery ? 1 : 0);
            if (p->await_recovery) ++counters_.recovered;
            p->stale_noted = p->await_recovery = false;
        }
        p->last_snm = now;
        if (in.value > p->snm_seq) p->snm_seq = in.value;
    }

    void Advance(uint64_t now, Io& io) {
        if (!self_) return;
        for (auto& p : peers_) {
            if (!p.id) continue;
            if (p.stage != Stage::Idle) {
                if (now - p.stage_since > kStepTimeoutMs) {
                    ++counters_.timeouts;
                    ++p.failed;
                    Finish(p, now, io, "timeout");
                    if (p.failed == kMaxFailedRepairs)
                        Log(io, "lane_repair peer=%016llx step=gave_up failed=%u", (unsigned long long)p.id, p.failed);
                }
                continue;  // no beats while sends to the peer are held
            }
            const bool active = p.last_local_send && now - p.last_local_send <= kActiveMs;
            if (active && now >= p.next_beat) {
                p.next_beat = now + (p.epoch ? kBeatMs : kUnknownPeerBeatMs);
                // SNM beats only to peers running this code, and only over an
                // existing session: never open a session for RevenantFix's probe.
                if (p.epoch && io.HasSession(p.id)) io.SendSnm(p.id, Make(kSnmBeat, p.id, ++p.snm_sent));
                io.SendLegacy(p.id, Make(kLegacyBeat, p.id, p.snm_sent));
            }
            if (!active || !p.epoch || !p.have_beat || now - p.last_legacy > kLegacyFreshMs) continue;
            const uint32_t base = p.snm_seq > p.baseline ? p.snm_seq : p.baseline;
            const uint32_t missing = p.reported > base ? p.reported - base : 0;
            const uint64_t heard = p.last_snm > p.silence_from ? p.last_snm : p.silence_from;
            if (missing < kMissingBeats || now - heard < kSilentMs) continue;
            const bool can = repair_ && p.repairs && p.failed < kMaxFailedRepairs &&
                             (!p.last_repair || now - p.last_repair >= kCooldownMs);
            if (!p.stale_noted) {
                p.stale_noted = true;
                ++counters_.stale;
                Log(io, "lane_stale peer=%016llx missing=%u silent_ms=%llu legacy_age_ms=%llu repair=%s",
                    (unsigned long long)p.id, missing, (unsigned long long)(now - heard),
                    (unsigned long long)(now - p.last_legacy),
                    can ? "start" : !repair_ ? "off_not_lan" : !p.repairs ? "off_peer" :
                    p.failed >= kMaxFailedRepairs ? "gave_up" : "cooldown");
            }
            if (can) Begin(p, now, io);
        }
    }

    // Shutdown or hook disabled: never leave sends held.
    void ReleaseAll(uint64_t now, Io& io) {
        for (auto& p : peers_) if (p.id && p.stage != Stage::Idle) Finish(p, now, io, "disabled");
    }
};
}  // namespace peer_session::lane

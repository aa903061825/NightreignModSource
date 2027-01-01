#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

// This is the production state machine, also used by ProtocolTests. It contains
// no game calls and never treats a successful transport send as a receipt.
namespace ew::protocol {
using U64 = std::uint64_t;
constexpr std::size_t MaximumMembers = 16;
constexpr std::size_t WireBytes = 104;
constexpr std::uint32_t WireMagic = 0x324D5745U; // EWM2, private emote protocol (v4: sticker hashes).
constexpr std::uint16_t WireVersion = 2;
constexpr std::uint32_t Capabilities = 0x0B; // native gesture sender + sticker receiver + sticker transfer.
constexpr std::uint32_t RequestEcho = 4;
constexpr U64 HandshakeMs = 5000, HelloMs = 1000, RetryMs = 300, RetryLifetimeMs = 1800;
constexpr std::uint32_t DurationMs = 3000, MinimumDurationMs = 1000, MaximumDurationMs = 10000;
// Teammates show a little more than that, so an honest line is never lost, and drop the rest:
// an older DLL allowed an emote every 0.5 s without end.
constexpr U64 SendIntervalMs = 500, ChatIntervalMs = 600, ShowIntervalMs = 250, WindowMs = 10000, MinuteMs = 60000;
constexpr unsigned SendInWindow = 4, SendInMinute = 15, ShowInWindow = 6, ShowInMinute = 20;
// What mods send by themselves (EmoteMods.cpp) is counted apart and never uses up the player's own. Together the two are
// exactly what teammates show, older DLLs included.
constexpr U64 ModIntervalMs = 1000; constexpr unsigned ModInWindow = 2, ModInMinute = 5;
static_assert(SendInWindow + ModInWindow <= ShowInWindow && SendInMinute + ModInMinute <= ShowInMinute);
template<U64 Interval, unsigned InWindow, unsigned InMinute> class Pace {
    std::array<U64, InMinute> times_{}; std::size_t next_ = 0;
public:
    bool Ready(U64 now) const noexcept {
        unsigned window = 0, minute = 0;
        for (const U64 t : times_) if (t && now >= t) {
            if (now - t < Interval) return false;
            window += now - t < WindowMs ? 1U : 0U; minute += now - t < MinuteMs ? 1U : 0U;
        }
        return window < InWindow && minute < InMinute;
    }
    void Note(U64 now) noexcept { times_[next_++ % times_.size()] = now; }
};
using SendPace = Pace<SendIntervalMs, SendInWindow, SendInMinute>;
using ChatPace = Pace<ChatIntervalMs, SendInWindow, SendInMinute>;
using ShowPace = Pace<ShowIntervalMs, ShowInWindow, ShowInMinute>;
using ModPace = Pace<ModIntervalMs, ModInWindow, ModInMinute>;
enum class Kind : std::uint16_t { Hello = 1, Event = 2, Ack = 3 };
enum class Lane : unsigned { None = 0, Messages = 1, Legacy = 2, Both = 3 };
enum class Rejection : unsigned {
    None, Malformed, NoRoster, NotMember, SenderMismatch, WrongSession,
    RetiredSession, NotConfirmed, Sequence, RateLimited, UnexpectedAck
};
using Hash = std::array<std::uint8_t, 32>;
// GestureParam rows offered by Nightreign's own gesture menu (disableParam_NT
// set in the shipped regulation), plus 91 盘腿坐 and 98 有何贵干 whose rows and
// animations ship but are not in that menu. Anything else is rejected on both ends.
constexpr int Gestures[] = {0, 2, 7, 8, 20, 21, 22, 23, 24, 30, 50, 52, 60, 70, 71, 91, 98};
inline bool ValidGesture(int id) noexcept { for (const int g : Gestures) if (g == id) return true; return false; }
inline bool HasSticker(const Hash& h) noexcept { for (const auto b : h) if (b) return true; return false; }
struct Choice { int gesture = -1; Hash sticker{}; std::uint32_t durationMs = DurationMs; };
inline bool ValidChoice(const Choice& c) noexcept {
    return (c.gesture == -1 || ValidGesture(c.gesture)) && (c.gesture >= 0 || HasSticker(c.sticker)) &&
        c.durationMs >= MinimumDurationMs && c.durationMs <= MaximumDurationMs;
}
inline bool Individual(U64 id) noexcept {
    return ((id >> 56) & 255) == 1 && ((id >> 52) & 15) == 1 &&
        ((id >> 32) & 0xFFFFF) == 1 && static_cast<std::uint32_t>(id) != 0;
}
struct Binding { U64 id = 0, actor = 0, handle = 0; bool local = false; char name[96]{}; };
inline bool SameBinding(const Binding& a, const Binding& b) noexcept {
    return a.id == b.id && a.actor == b.actor && a.handle == b.handle && a.local == b.local;
}
struct Frame {
    Kind kind = Kind::Hello;
    std::uint32_t flags = Capabilities;
    U64 sender = 0, nonce = 0, receiverNonce = 0, sequence = 0, ack = 0;
    Choice choice{};
};
using Bytes = std::array<std::uint8_t, WireBytes>;
inline void Put16(std::uint8_t* p, std::uint16_t v) noexcept { p[0] = static_cast<std::uint8_t>(v); p[1] = static_cast<std::uint8_t>(v >> 8); }
inline void Put32(std::uint8_t* p, std::uint32_t v) noexcept { for (unsigned i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (i * 8)); }
inline void Put64(std::uint8_t* p, U64 v) noexcept { for (unsigned i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (i * 8)); }
inline std::uint16_t Get16(const std::uint8_t* p) noexcept { return static_cast<std::uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8)); }
inline std::uint32_t Get32(const std::uint8_t* p) noexcept { std::uint32_t v = 0; for (unsigned i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(p[i]) << (i * 8); return v; }
inline U64 Get64(const std::uint8_t* p) noexcept { U64 v = 0; for (unsigned i = 0; i < 8; ++i) v |= static_cast<U64>(p[i]) << (i * 8); return v; }
inline bool ValidFrame(const Frame& f) noexcept {
    if (!Individual(f.sender) || !f.nonce) return false;
    if (f.kind == Kind::Hello) return (f.flags & ~RequestEcho) == Capabilities && !f.sequence && !f.ack &&
        f.choice.gesture == -1 && !HasSticker(f.choice.sticker) && f.choice.durationMs == 0;
    if (f.kind == Kind::Event) return !f.flags && f.receiverNonce && f.sequence && !f.ack && ValidChoice(f.choice);
    if (f.kind == Kind::Ack) return !f.flags && f.receiverNonce && !f.sequence && f.ack &&
        f.choice.gesture == -1 && !HasSticker(f.choice.sticker) && !f.choice.durationMs;
    return false;
}
inline Bytes Encode(const Frame& f) noexcept {
    Bytes b{};
    Put32(b.data(), WireMagic); Put16(b.data() + 4, WireVersion); Put16(b.data() + 6, static_cast<std::uint16_t>(f.kind));
    Put32(b.data() + 8, static_cast<std::uint32_t>(WireBytes)); Put32(b.data() + 12, f.flags);
    Put64(b.data() + 16, f.sender); Put64(b.data() + 24, f.nonce); Put64(b.data() + 32, f.receiverNonce);
    Put64(b.data() + 40, f.sequence); Put64(b.data() + 48, f.ack);
    Put32(b.data() + 56, static_cast<std::uint32_t>(f.choice.gesture)); Put32(b.data() + 60, f.choice.durationMs);
    std::memcpy(b.data() + 64, f.choice.sticker.data(), 32);
    return b;
}
inline bool Decode(const void* data, std::size_t size, Frame& output) noexcept {
    if (!data || size != WireBytes) return false;
    const auto* p = static_cast<const std::uint8_t*>(data);
    if (Get32(p) != WireMagic || Get16(p + 4) != WireVersion || Get32(p + 8) != WireBytes || Get64(p + 96)) return false;
    Frame f; f.kind = static_cast<Kind>(Get16(p + 6)); f.flags = Get32(p + 12);
    f.sender = Get64(p + 16); f.nonce = Get64(p + 24); f.receiverNonce = Get64(p + 32);
    f.sequence = Get64(p + 40); f.ack = Get64(p + 48);
    f.choice.gesture = static_cast<std::int32_t>(Get32(p + 56)); f.choice.durationMs = Get32(p + 60);
    std::memcpy(f.choice.sticker.data(), p + 64, 32);
    if (!ValidFrame(f)) return false;
    output = f; return true;
}
struct Popup { Binding member{}; Choice choice{}; U64 serial = 0, receivedAt = 0, expiresAt = 0; bool remote = false; };
struct Directed { U64 peer = 0; Frame frame{}; Lane lane = Lane::None; };
struct Pending { Frame frame{}; U64 createdAt = 0, sentAt = 0; bool active = false; };
struct Peer {
    Binding member{};
    U64 nonce = 0, helloAt = 0, confirmedAt = 0, lastHelloSent = 0, highestSequence = 0, lastEventAt = 0;
    bool helloReceived = false, confirmed = false, sentHello = false, receivedEvent = false;
    Lane lane = Lane::None;
    std::array<U64, 16> retired{}; std::size_t retiredNext = 0;
    std::array<U64, 8> recentSequences{}; std::size_t sequenceNext = 0;
    ShowPace shown{};
    std::array<Pending, 8> pending{};
};
// excess: acknowledged like any event, but over what one person may show (no popup).
struct ReceiveResult { bool accepted = false, event = false, duplicate = false, acknowledgement = false; Rejection reason = Rejection::None; bool excess = false; };

class Protocol {
public:
    U64 self = 0, nonce = 0, context = 0, sequence = 0;
    U64 localEvents = 0, remoteEvents = 0, acknowledgements = 0, rejected = 0, retransmissions = 0, dropped = 0;
    SendPace pace{}; bool rosterReady = false;
    U64 localEventAt = 0; bool localFromMod = false; // the last emote sent from here
    Rejection lastReject = Rejection::None;
    std::array<Peer, MaximumMembers> peers{};
    std::array<Popup, MaximumMembers> popups{};

    Peer* Find(U64 id) noexcept { for (auto& p : peers) if (p.member.id == id) return &p; return nullptr; }
    const Peer* Find(U64 id) const noexcept { for (const auto& p : peers) if (p.member.id == id) return &p; return nullptr; }
    bool Compatible(const Peer& p, U64 now) const noexcept {
        return rosterReady && p.member.id && !p.member.local && p.confirmed && p.helloReceived && p.nonce &&
            now >= p.confirmedAt && now - p.confirmedAt < HandshakeMs;
    }
    unsigned ConnectedCount(U64 now) const noexcept {
        if (!rosterReady) return 0;
        unsigned n = 0; for (const auto& p : peers) if (p.member.id && !p.member.local && p.helloReceived && now >= p.helloAt && now - p.helloAt < HandshakeMs) ++n; return n;
    }
    unsigned CompatibleCount(U64 now) const noexcept { unsigned n = 0; for (const auto& p : peers) if (Compatible(p, now)) ++n; return n; }
    std::size_t MemberCount() const noexcept { std::size_t n = 0; for (const auto& p : peers) if (p.member.id) ++n; return n; }

    // Call on every authoritative roster refresh. The caller supplies a new
    // random nonce, used only when world/local actor/party bindings change.
    bool SetRoster(U64 local, U64 newNonce, U64 newContext, const Binding* members, std::size_t count, U64 now) noexcept {
        bool valid = Individual(local) && newNonce && newContext && members && count && count <= MaximumMembers;
        unsigned locals = 0;
        if (valid) for (std::size_t i = 0; i < count; ++i) {
            const auto& m = members[i];
            if (!Individual(m.id) || !m.actor || !m.handle || (m.local && m.id != local) || (!m.local && m.id == local)) valid = false;
            if (m.local) ++locals;
            for (std::size_t j = 0; j < i; ++j) if (members[j].id == m.id) valid = false;
        }
        if (!valid || locals != 1) { ClearRoster(); return false; }
        bool changed = !nonce || self != local || context != newContext || MemberCount() != count;
        for (std::size_t i = 0; !changed && i < count; ++i) { const auto* old = Find(members[i].id); if (!old || !SameBinding(old->member, members[i])) changed = true; }
        if (changed) {
            peers = {}; popups = {}; ClearOutbox();
            self = local; nonce = newNonce; context = newContext; sequence = 0; rosterReady = true;
            for (std::size_t i = 0; i < count; ++i) peers[i].member = members[i];
        } else for (std::size_t i = 0; i < count; ++i) if (auto* p = Find(members[i].id)) p->member = members[i];
        rosterReady = true;
        Expire(now); return changed;
    }
    // Brief source interruptions suspend all event traffic. Preserve the exact
    // actor/session and sequence fence only until the caller's bounded grace
    // period expires; an unchanged binding then needs fresh received hellos.
    void SuspendRoster() noexcept {
        if (!rosterReady) return;
        rosterReady = false; popups = {}; ClearOutbox();
        for (auto& p : peers) if (p.member.id && !p.member.local) {
            p.confirmed = p.helloReceived = p.sentHello = false; p.lane = Lane::None;
            for (auto& pending : p.pending) pending = {};
        }
    }
    void ClearRoster() noexcept {
        peers = {}; popups = {}; ClearOutbox(); rosterReady = false; self = nonce = context = sequence = 0;
    }
    void Expire(U64 now) noexcept {
        for (auto& popup : popups) if (popup.member.id && (now < popup.receivedAt || now >= popup.expiresAt)) popup = {};
        for (auto& p : peers) if (p.member.id && !p.member.local) {
            if (p.confirmed && !Compatible(p, now)) { p.confirmed = false; p.lane = Lane::None; ClearPopup(p.member.id); for (auto& pending : p.pending) pending = {}; }
            for (auto& pending : p.pending) if (pending.active && (now < pending.createdAt || now - pending.createdAt >= RetryLifetimeMs)) { pending = {}; ++dropped; }
        }
    }
    Frame Hello(const Peer& p) const noexcept {
        Frame f; f.flags = Capabilities | (p.confirmed ? 0U : RequestEcho);
        f.sender = self; f.nonce = nonce; f.receiverNonce = p.nonce; f.choice.durationMs = 0; return f;
    }
    void Tick(U64 now) noexcept {
        Expire(now); if (!rosterReady) return;
        for (auto& p : peers) if (p.member.id && !p.member.local) {
            if (!p.sentHello || now < p.lastHelloSent || now - p.lastHelloSent >= HelloMs) {
                Enqueue(p.member.id, Hello(p), Lane::Both); p.sentHello = true; p.lastHelloSent = now;
            }
            if (Compatible(p, now)) for (auto& pending : p.pending) if (pending.active && now >= pending.sentAt && now - pending.sentAt >= RetryMs) {
                Enqueue(p.member.id, pending.frame, Lane::Both); pending.sentAt = now; ++retransmissions;
            }
        }
    }
    bool Sendable(const Choice& choice) const noexcept {
        return rosterReady && self && nonce && ValidChoice(choice) && sequence != (std::numeric_limits<U64>::max)();
    }
    bool CanSubmit(const Choice& choice, U64 now) const noexcept { return Sendable(choice) && pace.Ready(now); }
    // A mod's emote waits its turn: not right after another one (teammates would refuse it), and not over one the player
    // picked that is still showing.
    bool CanSubmitMod(const Choice& choice, U64 now) const noexcept {
        if (!Sendable(choice) || (localEventAt && now >= localEventAt && now - localEventAt < SendIntervalMs)) return false;
        if (!localFromMod) for (const auto& popup : popups) if (popup.member.id == self && now < popup.expiresAt) return false;
        return true;
    }
    bool Submit(const Choice& choice, U64 now, bool mod = false) noexcept {
        Expire(now); if (mod ? !CanSubmitMod(choice, now) : !CanSubmit(choice, now)) return false;
        ++sequence; if (!mod) pace.Note(now); ++localEvents; localEventAt = now; localFromMod = mod;
        if (const auto* local = Find(self)) Show(local->member, choice, sequence, now, false);
        for (auto& p : peers) if (Compatible(p, now)) {
            Frame f; f.kind = Kind::Event; f.flags = 0; f.sender = self; f.nonce = nonce; f.receiverNonce = p.nonce; f.sequence = sequence; f.choice = choice;
            Pending* slot = nullptr; for (auto& pending : p.pending) if (!pending.active) { slot = &pending; break; }
            if (!slot) { ++dropped; continue; }
            *slot = {}; slot->frame = f; slot->createdAt = slot->sentAt = now; slot->active = true;
            Enqueue(p.member.id, f, p.lane);
        }
        return true;
    }
    ReceiveResult Receive(U64 transportSender, const void* data, std::size_t size, U64 now, Lane lane) noexcept {
        Frame f; if (!Decode(data, size, f)) return Reject(Rejection::Malformed);
        return Receive(transportSender, f, now, lane);
    }
    ReceiveResult Receive(U64 transportSender, const Frame& f, U64 now, Lane lane) noexcept {
        Expire(now);
        if (!ValidFrame(f) || (lane != Lane::Messages && lane != Lane::Legacy)) return Reject(Rejection::Malformed);
        if (!rosterReady) return Reject(Rejection::NoRoster);
        if (!Individual(transportSender) || transportSender != f.sender) return Reject(Rejection::SenderMismatch);
        auto* p = Find(transportSender); if (!p || p->member.local) return Reject(Rejection::NotMember);
        if (f.kind == Kind::Hello) {
            if (std::find(p->retired.begin(), p->retired.end(), f.nonce) != p->retired.end()) return Reject(Rejection::RetiredSession);
            // A hello addressed to an older local body/session cannot change
            // our peer's nonce or extend its confirmation lifetime.
            if (f.receiverNonce && f.receiverNonce != nonce) return Reject(Rejection::WrongSession);
            const bool changed = p->nonce != f.nonce;
            const bool reply = changed || !p->confirmed || !f.receiverNonce || (f.flags & RequestEcho) != 0;
            if (changed) {
                if (p->nonce) p->retired[p->retiredNext++ % p->retired.size()] = p->nonce;
                p->nonce = f.nonce; p->confirmed = false; p->lane = Lane::None; p->highestSequence = 0; p->receivedEvent = false;
                p->recentSequences = {}; p->sequenceNext = 0; for (auto& pending : p->pending) pending = {}; ClearPopup(p->member.id);
            }
            p->helloReceived = true; p->helloAt = now;
            if (f.receiverNonce == nonce) { p->confirmed = true; p->confirmedAt = now; if (p->lane == Lane::None) p->lane = lane; }
            if (reply) Enqueue(p->member.id, Hello(*p), lane);
            return {true, false, false, false, Rejection::None};
        }
        if (f.nonce != p->nonce || f.receiverNonce != nonce) return Reject(Rejection::WrongSession);
        if (!Compatible(*p, now)) return Reject(Rejection::NotConfirmed);
        if (f.kind == Kind::Ack) {
            for (auto& pending : p->pending) if (pending.active && pending.frame.sequence == f.ack) {
                pending = {}; ++acknowledgements; return {true, false, false, true, Rejection::None};
            }
            // Duplicate ACKs are harmless; they do not count as new receipts.
            return Reject(Rejection::UnexpectedAck);
        }
        const bool duplicate = std::find(p->recentSequences.begin(), p->recentSequences.end(), f.sequence) != p->recentSequences.end();
        if (!duplicate && f.sequence <= p->highestSequence) return Reject(Rejection::Sequence);
        if (!duplicate && p->receivedEvent && (now < p->lastEventAt || now - p->lastEventAt < ShowIntervalMs)) return Reject(Rejection::RateLimited);
        Frame ack; ack.kind = Kind::Ack; ack.flags = 0; ack.sender = self; ack.nonce = nonce; ack.receiverNonce = p->nonce;
        ack.ack = f.sequence; ack.choice.durationMs = 0; Enqueue(p->member.id, ack, lane);
        if (duplicate) return {true, false, true, false, Rejection::None};
        p->highestSequence = f.sequence; p->recentSequences[p->sequenceNext++ % p->recentSequences.size()] = f.sequence;
        p->lastEventAt = now; p->receivedEvent = true; ++remoteEvents;
        const bool excess = !p->shown.Ready(now);
        if (!excess) { p->shown.Note(now); Show(p->member, f.choice, f.sequence, now, true); }
        return {true, true, false, false, Rejection::None, excess};
    }
    bool Pop(Directed& out) noexcept {
        if (!outCount_) return false; out = outbox_[outRead_]; outRead_ = (outRead_ + 1) % outbox_.size(); --outCount_; return true;
    }
    std::size_t PendingCount() const noexcept { std::size_t n = 0; for (const auto& p : peers) for (const auto& pending : p.pending) if (pending.active) ++n; return n; }
private:
    std::array<Directed, 256> outbox_{}; std::size_t outRead_ = 0, outCount_ = 0;
    void ClearOutbox() noexcept { outRead_ = outCount_ = 0; }
    void Enqueue(U64 peer, const Frame& f, Lane lane) noexcept {
        if (outCount_ == outbox_.size()) { ++dropped; return; }
        outbox_[(outRead_ + outCount_) % outbox_.size()] = {peer, f, lane}; ++outCount_;
    }
    ReceiveResult Reject(Rejection reason) noexcept { ++rejected; lastReject = reason; return {false, false, false, false, reason}; }
    void ClearPopup(U64 id) noexcept { for (auto& popup : popups) if (popup.member.id == id) popup = {}; }
    void Show(const Binding& member, const Choice& choice, U64 serial, U64 now, bool remote) noexcept {
        Popup* slot = nullptr; for (auto& popup : popups) if (popup.member.id == member.id) { slot = &popup; break; }
        if (!slot) for (auto& popup : popups) if (!popup.member.id) { slot = &popup; break; }
        if (!slot) return;
        *slot = {}; slot->member = member; slot->choice = choice; slot->serial = serial; slot->receivedAt = now;
        slot->expiresAt = now + choice.durationMs; slot->remote = remote;
    }
};
}

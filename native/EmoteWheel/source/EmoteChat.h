#pragma once
#include "EmoteProtocol.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

// Party text chat on the private emote channel (quick phrases from the wheel
// and typed lines). Pure state machine shared by the DLL and ChatTests: no
// Steam, window or file calls. The caller authorizes every frame first (party
// member, confirmed emote handshake, both session nonces), exactly like sticker
// transfers; this layer validates the text, de-duplicates, rate-limits,
// acknowledges and retries. Older DLLs drop these frames (unknown magic).
namespace ew::chat {
using U64 = std::uint64_t;
constexpr std::uint32_t Magic = 0x31435745U; // EWC1
constexpr std::uint16_t Version = 1;
constexpr std::size_t HeaderBytes = 48, MaximumTextBytes = 150, MaximumCodepoints = 50;
constexpr std::size_t MaximumPeers = protocol::MaximumMembers, LineCount = 24, PendingPerPeer = 8;
constexpr U64 RetryMs = 400, LifetimeMs = 3000;
// The sender's own limit is stricter than what receivers accept, so honest
// lines are never dropped by a teammate's rate limit.
constexpr U64 SendIntervalMs = 600, SendWindowMs = 10000; constexpr unsigned SendWindowCount = 6;
constexpr U64 ReceiveIntervalMs = 250, ReceiveWindowMs = 10000; constexpr unsigned ReceiveWindowCount = 10;
enum class Kind : std::uint16_t { Text = 1, Ack = 2 };
constexpr std::uint16_t FlagPhrase = 1; // picked from the wheel; display only
struct Header { Kind kind = Kind::Text; std::uint16_t flags = 0, length = 0; U64 sender = 0, nonce = 0, receiverNonce = 0, sequence = 0; };

// ---- Text rules ------------------------------------------------------------------
// Decodes one UTF-8 code point; 0 on malformed input (overlong, surrogate, > U+10FFFF).
inline std::size_t NextCodepoint(const char* text, std::size_t size, char32_t& out) noexcept {
    const auto* p = reinterpret_cast<const unsigned char*>(text);
    if (!size) return 0;
    const unsigned c = p[0];
    std::size_t n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
    if (!n || n > size) return 0;
    char32_t v = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
    for (std::size_t i = 1; i < n; ++i) { if ((p[i] & 0xC0) != 0x80) return 0; v = (v << 6) | (p[i] & 0x3F); }
    if ((n == 2 && v < 0x80) || (n == 3 && v < 0x800) || (n == 4 && v < 0x10000) || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return 0;
    out = v; return n;
}
// Control, bidi-override, line-separator and invisible format characters are
// never shown (they could break the log layout or disguise the text).
inline bool AllowedCodepoint(char32_t c) noexcept {
    if (c < 0x20 || (c >= 0x7F && c <= 0x9F)) return false;
    if (c == 0x061C || c == 0x180E || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F)) return false;
    if (c == 0xFEFF || (c >= 0xFFF0 && c <= 0xFFFF) || (c & 0xFFFE) == 0xFFFE) return false;
    return true;
}
inline bool Space(char32_t c) noexcept { return c == 0x20 || c == 0xA0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200A); }
// Strict receive-side check: valid UTF-8, allowed characters, not blank, within limits.
inline bool ValidText(const char* text, std::size_t size) noexcept {
    if (!text || !size || size > MaximumTextBytes) return false;
    std::size_t at = 0, count = 0; bool visible = false;
    while (at < size) {
        char32_t c = 0; const std::size_t n = NextCodepoint(text + at, size - at, c);
        if (!n || !AllowedCodepoint(c)) return false;
        if (!Space(c)) visible = true;
        at += n; if (++count > MaximumCodepoints) return false;
    }
    return visible;
}
// Send-side cleanup of what the player typed: drops what ValidText would reject,
// folds whitespace runs into one space, trims, and cuts at the limits on a
// character boundary. Returns an empty string when nothing visible is left.
inline std::string Clean(const char* text, std::size_t size) {
    std::string out; std::size_t count = 0, at = 0; bool pendingSpace = false;
    while (text && at < size && count < MaximumCodepoints) {
        char32_t c = 0; std::size_t n = NextCodepoint(text + at, size - at, c);
        if (!n) { ++at; continue; }
        const std::size_t start = at; at += n;
        if (!AllowedCodepoint(c)) { if (c == '\t' || c == '\n' || c == '\r') pendingSpace = !out.empty(); continue; }
        if (Space(c)) { pendingSpace = !out.empty(); continue; }
        const std::size_t need = n + (pendingSpace ? 1 : 0);
        if (out.size() + need > MaximumTextBytes || count + (pendingSpace ? 2 : 1) > MaximumCodepoints) break;
        if (pendingSpace) { out += ' '; ++count; pendingSpace = false; }
        out.append(text + start, n); ++count;
    }
    return out;
}
inline std::size_t Codepoints(const char* text, std::size_t size) noexcept {
    std::size_t at = 0, count = 0;
    while (at < size) { char32_t c = 0; const std::size_t n = NextCodepoint(text + at, size - at, c); at += n ? n : 1; ++count; }
    return count;
}

// ---- Wire ------------------------------------------------------------------------
inline bool IsChat(const void* data, std::size_t size) noexcept {
    return data && size >= 4 && protocol::Get32(static_cast<const std::uint8_t*>(data)) == Magic;
}
struct Packet { std::array<std::uint8_t, HeaderBytes + MaximumTextBytes> bytes{}; std::size_t size = 0; };
inline Packet Encode(const Header& h, const char* text) noexcept {
    Packet p; auto* b = p.bytes.data();
    protocol::Put32(b, Magic); protocol::Put16(b + 4, Version); protocol::Put16(b + 6, static_cast<std::uint16_t>(h.kind));
    protocol::Put64(b + 8, h.sender); protocol::Put64(b + 16, h.nonce); protocol::Put64(b + 24, h.receiverNonce); protocol::Put64(b + 32, h.sequence);
    const std::uint16_t length = h.kind == Kind::Text ? static_cast<std::uint16_t>(std::min<std::size_t>(h.length, MaximumTextBytes)) : 0;
    protocol::Put16(b + 40, length); protocol::Put16(b + 42, h.flags);
    if (length && text) std::memcpy(b + HeaderBytes, text, length);
    p.size = HeaderBytes + length; return p;
}
inline bool Decode(const void* data, std::size_t size, Header& out, const char*& text) noexcept {
    text = nullptr;
    if (!data || size < HeaderBytes || size > HeaderBytes + MaximumTextBytes) return false;
    const auto* p = static_cast<const std::uint8_t*>(data);
    if (protocol::Get32(p) != Magic || protocol::Get16(p + 4) != Version || protocol::Get32(p + 44)) return false;
    Header h; h.kind = static_cast<Kind>(protocol::Get16(p + 6));
    h.sender = protocol::Get64(p + 8); h.nonce = protocol::Get64(p + 16); h.receiverNonce = protocol::Get64(p + 24); h.sequence = protocol::Get64(p + 32);
    h.length = protocol::Get16(p + 40); h.flags = protocol::Get16(p + 42);
    if (!protocol::Individual(h.sender) || !h.nonce || !h.receiverNonce || !h.sequence || size != HeaderBytes + h.length) return false;
    const char* body = reinterpret_cast<const char*>(p + HeaderBytes);
    if (h.kind == Kind::Text) { if (!ValidText(body, h.length)) return false; }
    else if (h.kind != Kind::Ack || h.length || h.flags) return false;
    out = h; text = h.kind == Kind::Text ? body : nullptr; return true;
}

// ---- State -----------------------------------------------------------------------
// One log line: own (local) or a teammate's. serial grows by one per line for
// the life of the process, so the overlay can tell which lines are new.
struct Line {
    U64 serial = 0, member = 0, at = 0, sequence = 0;
    bool local = false, phrase = false;
    unsigned peers = 0, acked = 0, failed = 0;   // local lines: teammates sent to / confirmed / given up on
    std::uint16_t length = 0; char text[MaximumTextBytes + 1]{}; char name[96]{};
};
// What the caller knows about one teammate this tick (from the emote handshake).
struct PeerView { U64 id = 0, nonce = 0; bool compatible = false; };
struct Outgoing { U64 peer = 0; Packet packet{}; };
enum class SubmitResult { Sent, LocalOnly, TooFast, Invalid, NoSession };
struct ReceiveResult { bool accepted = false, text = false, duplicate = false, ack = false; const char* reason = nullptr; };

class Chat {
public:
    U64 self = 0, nonce = 0, sequence = 0, serial = 0;
    U64 sent = 0, received = 0, acknowledgements = 0, rejected = 0, retries = 0, expired = 0, dropped = 0;
    std::array<Line, LineCount> lines{}; std::size_t lineNext = 0;

    // A new local session (roster rebind) restarts sequences and forgets every
    // teammate's receive state; the visible log stays.
    void SetSession(U64 newSelf, U64 newNonce) noexcept {
        if (newSelf == self && newNonce == nonce) return;
        self = newSelf; nonce = newNonce; sequence = 0; peers_ = {}; outRead_ = outCount_ = 0;
    }
    void ClearSession() noexcept { SetSession(0, 0); }
    bool CanSubmit(U64 now) const noexcept {
        if (lastSendAt_ && now >= lastSendAt_ && now - lastSendAt_ < SendIntervalMs) return false;
        unsigned recent = 0; for (const U64 t : sendTimes_) if (t && now >= t && now - t < SendWindowMs) ++recent;
        return recent < SendWindowCount;
    }
    // Text must already be Clean(). Teammates that are not compatible right now
    // simply do not get it (the line shows how many were reached).
    SubmitResult Submit(const std::string& text, bool phrase, const char* name, const PeerView* views, std::size_t count, U64 now) noexcept {
        if (!ValidText(text.data(), text.size())) return SubmitResult::Invalid;
        if (!CanSubmit(now)) return SubmitResult::TooFast;
        lastSendAt_ = now; sendTimes_[sendNext_++ % sendTimes_.size()] = now;
        Line& line = AddLine(self, name, text.data(), text.size(), phrase, true, now);
        if (!self || !nonce) return SubmitResult::LocalOnly;
        line.sequence = ++sequence;
        for (std::size_t i = 0; views && i < count; ++i) {
            const PeerView& v = views[i];
            if (!v.compatible || !v.id || v.id == self || !v.nonce) continue;
            PeerState* p = Peer(v.id, v.nonce, true); if (!p) continue;
            Pending* slot = nullptr; for (auto& q : p->pending) if (!q.active) { slot = &q; break; }
            if (!slot) { ++dropped; continue; }
            *slot = {}; slot->active = true; slot->sequence = line.sequence; slot->line = line.serial; slot->created = slot->sentAt = now;
            slot->flags = phrase ? FlagPhrase : 0; slot->length = static_cast<std::uint16_t>(text.size()); std::memcpy(slot->text, text.data(), text.size());
            ++line.peers; SendText(*p, *slot);
        }
        return line.peers ? SubmitResult::Sent : SubmitResult::LocalOnly;
    }
    // header/text come from Decode(); the caller has already checked that the
    // sender is a confirmed party member and peerNonce is its current session.
    ReceiveResult Receive(U64 transportSender, const Header& h, const char* text, U64 peerNonce, const char* name, U64 now) noexcept {
        if (!self || !nonce) return Reject("no_session");
        if (h.sender != transportSender || h.sender == self) return Reject("sender_mismatch");
        if (h.nonce != peerNonce || h.receiverNonce != nonce) return Reject("wrong_session");
        PeerState* p = Peer(h.sender, h.nonce, true); if (!p) return Reject("peer_table_full");
        if (h.kind == Kind::Ack) {
            for (auto& q : p->pending) if (q.active && q.sequence == h.sequence) {
                q.active = false; ++acknowledgements;
                if (Line* line = Find(q.line)) ++line->acked;
                return {true, false, false, true, nullptr};
            }
            return Reject("unexpected_ack");
        }
        const bool duplicate = std::find(p->recent.begin(), p->recent.end(), h.sequence) != p->recent.end();
        if (!duplicate) {
            if (h.sequence <= p->highest) return Reject("old_sequence");
            if (p->lastAt && now >= p->lastAt && now - p->lastAt < ReceiveIntervalMs) return Reject("rate_limited");
            unsigned recent = 0; for (const U64 t : p->times) if (t && now >= t && now - t < ReceiveWindowMs) ++recent;
            if (recent >= ReceiveWindowCount) return Reject("rate_limited");
        }
        Header ack; ack.kind = Kind::Ack; ack.sender = self; ack.nonce = nonce; ack.receiverNonce = p->nonce; ack.sequence = h.sequence;
        Enqueue(p->id, Encode(ack, nullptr));
        if (duplicate) return {true, false, true, false, nullptr};
        p->highest = h.sequence; p->recent[p->recentNext++ % p->recent.size()] = h.sequence;
        p->lastAt = now; p->times[p->timeNext++ % p->times.size()] = now; ++received;
        Line& line = AddLine(h.sender, name, text, h.length, (h.flags & FlagPhrase) != 0, false, now);
        line.sequence = h.sequence;
        return {true, true, false, false, nullptr};
    }
    // Retries unacknowledged lines and gives up after LifetimeMs (or when the
    // teammate is no longer compatible / changed session).
    void Tick(U64 now, const PeerView* views, std::size_t count) noexcept {
        for (auto& p : peers_) if (p.id) {
            const PeerView* v = nullptr; for (std::size_t i = 0; views && i < count; ++i) if (views[i].id == p.id) v = &views[i];
            const bool live = v && v->compatible && v->nonce == p.nonce;
            for (auto& q : p.pending) if (q.active) {
                if (!live || now < q.created || now - q.created >= LifetimeMs) { Fail(q); continue; }
                if (now >= q.sentAt && now - q.sentAt >= RetryMs) { q.sentAt = now; ++retries; SendText(p, q); }
            }
            if (!v || v->nonce != p.nonce) { bool busy = false; for (const auto& q : p.pending) busy |= q.active; if (!busy) p = {}; }
        }
    }
    bool Pop(Outgoing& out) noexcept {
        if (!outCount_) return false; out = outbox_[outRead_]; outRead_ = (outRead_ + 1) % outbox_.size(); --outCount_; return true;
    }
    std::size_t PendingCount() const noexcept { std::size_t n = 0; for (const auto& p : peers_) for (const auto& q : p.pending) n += q.active ? 1 : 0; return n; }
    // Lines oldest first (at most LineCount).
    template<class F> void ForEachLine(F&& f) const {
        for (std::size_t k = 0; k < lines.size(); ++k) { const Line& l = lines[(lineNext + k) % lines.size()]; if (l.serial) f(l); }
    }
    // A line that never left this PC (no party): shown in the log like any other.
    Line& AddLocal(const std::string& text, bool phrase, const char* name, U64 now) noexcept { return AddLine(self, name, text.data(), text.size(), phrase, true, now); }
private:
    struct Pending { U64 sequence = 0, line = 0, created = 0, sentAt = 0; std::uint16_t flags = 0, length = 0; char text[MaximumTextBytes]{}; bool active = false; };
    struct PeerState {
        U64 id = 0, nonce = 0, highest = 0, lastAt = 0;
        std::array<U64, 16> recent{}; std::size_t recentNext = 0;
        std::array<U64, ReceiveWindowCount> times{}; std::size_t timeNext = 0;
        std::array<Pending, PendingPerPeer> pending{};
    };
    std::array<PeerState, MaximumPeers> peers_{};
    std::array<Outgoing, 64> outbox_{}; std::size_t outRead_ = 0, outCount_ = 0;
    std::array<U64, SendWindowCount> sendTimes_{}; std::size_t sendNext_ = 0; U64 lastSendAt_ = 0;

    PeerState* Peer(U64 id, U64 peerNonce, bool create) noexcept {
        for (auto& p : peers_) if (p.id == id) {
            if (p.nonce != peerNonce) { for (auto& q : p.pending) if (q.active) Fail(q); p = {}; p.id = id; p.nonce = peerNonce; }
            return &p;
        }
        if (!create) return nullptr;
        for (auto& p : peers_) if (!p.id) { p = {}; p.id = id; p.nonce = peerNonce; return &p; }
        return nullptr;
    }
    void SendText(const PeerState& p, const Pending& q) noexcept {
        Header h; h.kind = Kind::Text; h.flags = q.flags; h.length = q.length; h.sender = self; h.nonce = nonce; h.receiverNonce = p.nonce; h.sequence = q.sequence;
        Enqueue(p.id, Encode(h, q.text)); ++sent;
    }
    void Fail(Pending& q) noexcept { if (Line* line = Find(q.line)) ++line->failed; q.active = false; ++expired; }
    void Enqueue(U64 peer, const Packet& packet) noexcept {
        if (outCount_ == outbox_.size()) { ++dropped; return; }
        auto& o = outbox_[(outRead_ + outCount_) % outbox_.size()]; o.peer = peer; o.packet = packet; ++outCount_;
    }
    ReceiveResult Reject(const char* reason) noexcept { ++rejected; return {false, false, false, false, reason}; }
    Line* Find(U64 lineSerial) noexcept { for (auto& l : lines) if (l.serial == lineSerial && lineSerial) return &l; return nullptr; }
    Line& AddLine(U64 member, const char* name, const char* text, std::size_t size, bool phrase, bool local, U64 now) noexcept {
        Line& line = lines[lineNext++ % lines.size()]; line = {};
        line.serial = ++serial; line.member = member; line.at = now; line.local = local; line.phrase = phrase;
        line.length = static_cast<std::uint16_t>(std::min(size, MaximumTextBytes)); if (text) std::memcpy(line.text, text, line.length);
        if (name) strncpy_s(line.name, name, _TRUNCATE);
        return line;
    }
};
}

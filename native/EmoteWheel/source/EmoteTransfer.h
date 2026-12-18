#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

// Sticker file transfer on the private emote channel. Pure state machine (no
// Steam or file calls) shared by the DLL and TransferTests. Session
// authorization (roster + handshake nonces) is enforced by the caller before
// Receive(); this layer only moves verified bytes.
namespace ew::transfer {
using U64 = std::uint64_t;
using Hash = std::array<std::uint8_t, 32>;
constexpr std::uint32_t Magic = 0x31545745U; // EWT1
constexpr std::uint16_t Version = 1;
constexpr std::size_t HeaderBytes = 80, ChunkBytes = 8192;
constexpr std::uint32_t MaximumBytes = 4u * 1024u * 1024u;
constexpr U64 StallMs = 2500, FailedRetryMs = 30000, OfferRepeatMs = 15000;
constexpr unsigned MaximumAttempts = 6, MaximumIncoming = 2, MaximumPrefetchPerPeer = 24, ChunksPerTick = 1;
// Prefetch shares each teammate's Steam connection with the game: at most 32 MB
// per teammate per game run (the rest is fetched when used), sent at 64 KB/s
// per teammate. Stickers the local player sent in the last minute go at full speed.
constexpr U64 PrefetchBytesPerPeer = 32ull * 1024u * 1024u, PrefetchBytesPerSecond = 64u * 1024u, RecentUseMs = 60000;
enum class Kind : std::uint16_t { Offer = 1, Want = 2, Chunk = 3, Missing = 4 };
struct Header {
    Kind kind = Kind::Offer; U64 sender = 0, nonce = 0, receiverNonce = 0; Hash hash{};
    std::uint32_t total = 0, offset = 0, length = 0;
};
inline void Put16(std::uint8_t* p, std::uint16_t v) noexcept { p[0] = static_cast<std::uint8_t>(v); p[1] = static_cast<std::uint8_t>(v >> 8); }
inline void Put32(std::uint8_t* p, std::uint32_t v) noexcept { for (unsigned i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (i * 8)); }
inline void Put64(std::uint8_t* p, U64 v) noexcept { for (unsigned i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (i * 8)); }
inline std::uint16_t Get16(const std::uint8_t* p) noexcept { return static_cast<std::uint16_t>(p[0] | (static_cast<unsigned>(p[1]) << 8)); }
inline std::uint32_t Get32(const std::uint8_t* p) noexcept { std::uint32_t v = 0; for (unsigned i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(p[i]) << (i * 8); return v; }
inline U64 Get64(const std::uint8_t* p) noexcept { U64 v = 0; for (unsigned i = 0; i < 8; ++i) v |= static_cast<U64>(p[i]) << (i * 8); return v; }
inline bool NonZero(const Hash& h) noexcept { for (auto b : h) if (b) return true; return false; }
inline bool IsTransfer(const void* data, std::size_t size) noexcept {
    return data && size >= 4 && Get32(static_cast<const std::uint8_t*>(data)) == Magic;
}
inline bool Valid(const Header& h) noexcept {
    if (!h.sender || !h.nonce || !h.receiverNonce || !NonZero(h.hash) || !h.total || h.total > MaximumBytes) return false;
    switch (h.kind) {
    case Kind::Offer: case Kind::Missing: return !h.offset && !h.length;
    case Kind::Want: return h.offset < h.total && !h.length;
    case Kind::Chunk: return h.length && h.length <= ChunkBytes && h.offset < h.total && h.length <= h.total - h.offset;
    }
    return false;
}
inline std::vector<std::uint8_t> Encode(const Header& h, const std::uint8_t* payload = nullptr) {
    std::vector<std::uint8_t> b(HeaderBytes + (h.kind == Kind::Chunk ? h.length : 0), 0);
    Put32(b.data(), Magic); Put16(b.data() + 4, Version); Put16(b.data() + 6, static_cast<std::uint16_t>(h.kind));
    Put64(b.data() + 8, h.sender); Put64(b.data() + 16, h.nonce); Put64(b.data() + 24, h.receiverNonce);
    std::memcpy(b.data() + 32, h.hash.data(), 32);
    Put32(b.data() + 64, h.total); Put32(b.data() + 68, h.offset); Put32(b.data() + 72, h.length);
    if (h.kind == Kind::Chunk && payload) std::memcpy(b.data() + HeaderBytes, payload, h.length);
    return b;
}
inline bool Decode(const void* data, std::size_t size, Header& out, const std::uint8_t*& payload) noexcept {
    payload = nullptr;
    if (!data || size < HeaderBytes || size > HeaderBytes + ChunkBytes) return false;
    const auto* p = static_cast<const std::uint8_t*>(data);
    if (Get32(p) != Magic || Get16(p + 4) != Version || Get32(p + 76)) return false;
    Header h; h.kind = static_cast<Kind>(Get16(p + 6));
    h.sender = Get64(p + 8); h.nonce = Get64(p + 16); h.receiverNonce = Get64(p + 24);
    std::memcpy(h.hash.data(), p + 32, 32);
    h.total = Get32(p + 64); h.offset = Get32(p + 68); h.length = Get32(p + 72);
    if (!Valid(h) || size != HeaderBytes + (h.kind == Kind::Chunk ? h.length : 0)) return false;
    out = h; payload = h.kind == Kind::Chunk ? p + HeaderBytes : nullptr; return true;
}

// Storage bridge implemented by the sticker library (and by test fakes).
struct Store {
    virtual ~Store() = default;
    virtual bool Has(const Hash& hash) = 0;
    // Shareable bytes for a sticker this client owns (built-in or custom).
    virtual std::shared_ptr<const std::vector<std::uint8_t>> Bytes(const Hash& hash) = 0;
    // Must verify the content hash; returning false discards the bytes.
    virtual bool Complete(const Hash& hash, std::vector<std::uint8_t>&& bytes, U64 from) = 0;
    // A teammate offered or sent this sticker just now (keeps it out of cache trimming).
    virtual void Touch(const Hash&) {}
};
struct Outgoing { U64 peer = 0; Header header{}; std::vector<std::uint8_t> bytes; };
enum class Status { None, Queued, Receiving, Failed };

class Manager {
public:
    explicit Manager(Store& store) noexcept : store_(store) {}
    U64 bytesSent = 0, bytesReceived = 0, completed = 0, failed = 0, rejected = 0;

    // Sticker referenced by a received event (urgent) or by an Offer (prefetch).
    void Need(const Hash& hash, U64 peer, std::uint32_t total, bool urgent, U64 now) {
        if (!NonZero(hash) || !peer) return;
        store_.Touch(hash);
        if ((total && total > MaximumBytes) || store_.Has(hash)) return;
        if (auto* in = Find(hash)) { if (urgent && !in->urgent) { in->urgent = true; in->peer = in->active ? in->peer : peer; } return; }
        for (auto& f : failedList_) if (f.hash == hash && now >= f.at && now - f.at < FailedRetryMs) return;
        if (!urgent) {
            unsigned prefetch = 0; U64 bytes = Prefetched(peer);
            for (const auto& in : incoming_) if (in.peer == peer && !in.urgent) { ++prefetch; bytes += in.total; }
            if (prefetch >= MaximumPrefetchPerPeer || bytes + total > PrefetchBytesPerPeer) return;
        }
        Incoming in; in.hash = hash; in.peer = peer; in.total = total; in.urgent = urgent; in.queuedAt = now;
        incoming_.push_back(std::move(in));
    }
    // Announce a locally owned sticker to a compatible peer (prefetch).
    void Offer(U64 peer, const Hash& hash, std::uint32_t total, U64 now) {
        if (!peer || !NonZero(hash) || !total || total > MaximumBytes) return;
        for (auto& o : offers_) if (o.peer == peer && o.hash == hash) { if (now >= o.at && now - o.at < OfferRepeatMs) return; o.at = now; Emit(peer, Kind::Offer, hash, total, 0, nullptr); return; }
        offers_.push_back({peer, hash, now});
        Emit(peer, Kind::Offer, hash, total, 0, nullptr);
    }
    // The local player just sent this sticker; teammates fetching it now get full speed.
    void Used(const Hash& hash, U64 now) {
        if (!NonZero(hash)) return;
        used_.erase(std::remove_if(used_.begin(), used_.end(), [&](const UseRecord& u) { return u.hash == hash || now < u.at || now - u.at >= RecentUseMs; }), used_.end());
        if (used_.size() >= 64) used_.erase(used_.begin());
        used_.push_back({hash, now});
    }
    void Receive(U64 peer, const Header& h, const std::uint8_t* payload, U64 now) {
        if (!Valid(h) || h.sender != peer) { ++rejected; return; }
        switch (h.kind) {
        case Kind::Offer: Need(h.hash, peer, h.total, false, now); break;
        case Kind::Want: {
            auto bytes = store_.Bytes(h.hash);
            // The requester may not know the size yet (event-referenced sticker);
            // the owner's actual bytes are authoritative.
            if (!bytes || bytes->empty() || bytes->size() > MaximumBytes || h.offset >= bytes->size()) { Emit(peer, Kind::Missing, h.hash, h.total, 0, nullptr); break; }
            Stream* s = nullptr; for (auto& x : streams_) if (x.peer == peer && x.hash == h.hash) s = &x;
            if (!s) { streams_.push_back({peer, h.hash, std::move(bytes), h.offset}); }
            else s->next = std::min(s->next, h.offset);
            break;
        }
        case Kind::Missing: {
            auto* in = Find(h.hash);
            if (in && in->peer == peer) Fail(*in, now);
            break;
        }
        case Kind::Chunk: {
            auto* in = Find(h.hash);
            if (!in || in->peer != peer || !in->active) { ++rejected; break; }
            if (!in->total) in->total = h.total;
            if (in->total != h.total) { ++rejected; Fail(*in, now); break; }
            if (in->buffer.empty()) { in->buffer.assign(h.total, 0); in->chunks.assign((h.total + ChunkBytes - 1) / ChunkBytes, false); }
            if (h.offset % ChunkBytes) { ++rejected; break; }
            const std::size_t index = h.offset / ChunkBytes;
            const std::uint32_t expected = std::min<std::uint32_t>(static_cast<std::uint32_t>(ChunkBytes), h.total - h.offset);
            if (index >= in->chunks.size() || h.length != expected) { ++rejected; break; }
            if (!in->chunks[index]) {
                std::memcpy(in->buffer.data() + h.offset, payload, h.length);
                in->chunks[index] = true; in->received += h.length; bytesReceived += h.length;
            }
            in->lastProgress = now;
            if (in->received == in->total) {
                const Hash hash = in->hash; const bool prefetch = !in->urgent; const std::uint32_t total = in->total;
                std::vector<std::uint8_t> data = std::move(in->buffer);
                Remove(hash);
                if (store_.Complete(hash, std::move(data), peer)) { ++completed; if (prefetch) AddPrefetched(peer, total); }
                else { ++failed; failedList_.push_back({hash, now}); }
            }
            break;
        }
        }
    }
    // Drive requests, stall recovery and paced chunk sending.
    void Tick(U64 now) {
        unsigned active = 0; for (const auto& in : incoming_) if (in.active) ++active;
        // Urgent requests first, then prefetch in arrival order.
        for (int pass = 0; pass < 2 && active < MaximumIncoming; ++pass)
            for (auto& in : incoming_) if (!in.active && active < MaximumIncoming && (pass == 1 || in.urgent)) {
                if (store_.Has(in.hash)) continue;
                in.active = true; in.lastProgress = now; ++active; Request(in, now);
            }
        for (auto it = incoming_.begin(); it != incoming_.end();) {
            if (store_.Has(it->hash)) { it = incoming_.erase(it); continue; }
            if (it->active && now >= it->lastProgress && now - it->lastProgress >= StallMs && now - it->requestedAt >= StallMs) {
                if (it->attempts >= MaximumAttempts) { const Hash h = it->hash; ++failed; failedList_.push_back({h, now}); it = incoming_.erase(it); continue; }
                Request(*it, now);
            }
            ++it;
        }
        // Recently used stickers first at full speed, then prefetch within each teammate's allowance.
        const U64 elapsed = lastTick_ && now > lastTick_ ? std::min<U64>(now - lastTick_, 1000) : 0; lastTick_ = now;
        for (auto& a : allowance_) a.second = std::min<U64>(a.second + elapsed * PrefetchBytesPerSecond / 1000, 2 * ChunkBytes);
        unsigned budget = ChunksPerTick;
        for (int pass = 0; pass < 2 && budget; ++pass)
            for (std::size_t n = 0; n < streams_.size() && budget; ++n) {
                auto& s = streams_[(cursor_ + n) % streams_.size()];
                if (s.next >= s.bytes->size()) continue;
                const bool fast = RecentlyUsed(s.hash, now);
                if (fast != (pass == 0)) continue;
                const auto total = static_cast<std::uint32_t>(s.bytes->size());
                const auto length = std::min<std::uint32_t>(static_cast<std::uint32_t>(ChunkBytes), total - s.next);
                if (!fast) { U64& allowance = Allowance(s.peer); if (allowance < length) continue; allowance -= length; }
                Emit(s.peer, Kind::Chunk, s.hash, total, s.next, s.bytes->data() + s.next, length);
                s.next += length; bytesSent += length; --budget;
            }
        if (!streams_.empty()) cursor_ = (cursor_ + 1) % streams_.size();
        streams_.erase(std::remove_if(streams_.begin(), streams_.end(), [](const Stream& s) { return s.next >= s.bytes->size(); }), streams_.end());
        if (failedList_.size() > 64) failedList_.erase(failedList_.begin(), failedList_.begin() + 32);
    }
    // A failed transport send rewinds that stream so the chunk is re-sent later.
    void SendFailed(const Outgoing& o) noexcept {
        if (o.header.kind != Kind::Chunk) return;
        for (auto& s : streams_) if (s.peer == o.peer && s.hash == o.header.hash) { s.next = std::min(s.next, o.header.offset); return; }
    }
    // Peer left or its session was replaced: forget everything tied to it.
    void Drop(U64 peer) {
        streams_.erase(std::remove_if(streams_.begin(), streams_.end(), [&](const Stream& s) { return s.peer == peer; }), streams_.end());
        incoming_.erase(std::remove_if(incoming_.begin(), incoming_.end(), [&](const Incoming& i) { return i.peer == peer; }), incoming_.end());
        offers_.erase(std::remove_if(offers_.begin(), offers_.end(), [&](const OfferRecord& o) { return o.peer == peer; }), offers_.end());
        outbox_.erase(std::remove_if(outbox_.begin(), outbox_.end(), [&](const Outgoing& o) { return o.peer == peer; }), outbox_.end());
        allowance_.erase(std::remove_if(allowance_.begin(), allowance_.end(), [&](const auto& a) { return a.first == peer; }), allowance_.end());
    }
    // Prefetch totals (prefetched_) last for the whole game run, across sessions.
    void Clear() { streams_.clear(); incoming_.clear(); offers_.clear(); outbox_.clear(); allowance_.clear(); }
    bool Pop(Outgoing& out) {
        if (outbox_.empty()) return false;
        out = std::move(outbox_.front()); outbox_.erase(outbox_.begin()); return true;
    }
    Status State(const Hash& hash, float& progress) const noexcept {
        progress = 0;
        for (const auto& in : incoming_) if (in.hash == hash) {
            if (!in.active) return Status::Queued;
            progress = in.total ? static_cast<float>(in.received) / static_cast<float>(in.total) : 0.0f;
            return Status::Receiving;
        }
        for (const auto& f : failedList_) if (f.hash == hash) return Status::Failed;
        return Status::None;
    }
    std::size_t IncomingCount() const noexcept { return incoming_.size(); }
    std::size_t StreamCount() const noexcept { return streams_.size(); }
    U64 Prefetched(U64 peer) const noexcept { for (const auto& p : prefetched_) if (p.first == peer) return p.second; return 0; }
    // Identity used in outgoing headers; refreshed by the caller every tick.
    void SetIdentity(U64 self, U64 nonce) noexcept { self_ = self; nonce_ = nonce; }
    void SetPeerNonce(U64 peer, U64 nonce) noexcept {
        for (auto& p : peerNonces_) if (p.first == peer) { p.second = nonce; return; }
        peerNonces_.push_back({peer, nonce});
    }
private:
    struct Incoming {
        Hash hash{}; U64 peer = 0; std::uint32_t total = 0, received = 0; bool urgent = false, active = false;
        unsigned attempts = 0; U64 queuedAt = 0, requestedAt = 0, lastProgress = 0;
        std::vector<std::uint8_t> buffer; std::vector<bool> chunks;
    };
    struct Stream { U64 peer = 0; Hash hash{}; std::shared_ptr<const std::vector<std::uint8_t>> bytes; std::uint32_t next = 0; };
    struct OfferRecord { U64 peer = 0; Hash hash{}; U64 at = 0; };
    struct FailedRecord { Hash hash{}; U64 at = 0; };
    struct UseRecord { Hash hash{}; U64 at = 0; };
    Store& store_;
    std::vector<Incoming> incoming_; std::vector<Stream> streams_; std::vector<OfferRecord> offers_; std::vector<FailedRecord> failedList_;
    std::vector<Outgoing> outbox_; std::vector<std::pair<U64, U64>> peerNonces_, prefetched_, allowance_;
    std::vector<UseRecord> used_;
    std::size_t cursor_ = 0; U64 self_ = 0, nonce_ = 0, lastTick_ = 0;
    bool RecentlyUsed(const Hash& h, U64 now) const noexcept { for (const auto& u : used_) if (u.hash == h && now >= u.at && now - u.at < RecentUseMs) return true; return false; }
    U64& Allowance(U64 peer) {
        for (auto& a : allowance_) if (a.first == peer) return a.second;
        allowance_.push_back({peer, ChunkBytes}); return allowance_.back().second;
    }
    void AddPrefetched(U64 peer, U64 bytes) {
        for (auto& p : prefetched_) if (p.first == peer) { p.second += bytes; return; }
        prefetched_.push_back({peer, bytes});
    }
    Incoming* Find(const Hash& h) noexcept { for (auto& in : incoming_) if (in.hash == h) return &in; return nullptr; }
    void Remove(const Hash& h) { incoming_.erase(std::remove_if(incoming_.begin(), incoming_.end(), [&](const Incoming& i) { return i.hash == h; }), incoming_.end()); }
    void Fail(Incoming& in, U64 now) { const Hash h = in.hash; ++failed; failedList_.push_back({h, now}); Remove(h); }
    U64 PeerNonce(U64 peer) const noexcept { for (const auto& p : peerNonces_) if (p.first == peer) return p.second; return 0; }
    void Request(Incoming& in, U64 now) {
        ++in.attempts; in.requestedAt = now;
        std::uint32_t offset = 0;
        if (!in.chunks.empty()) { while (offset / ChunkBytes < in.chunks.size() && in.chunks[offset / ChunkBytes]) offset += static_cast<std::uint32_t>(ChunkBytes); }
        // Total may still be unknown for event-referenced stickers; the sender validates.
        Emit(in.peer, Kind::Want, in.hash, in.total ? in.total : MaximumBytes, in.total ? std::min(offset, in.total - 1) : 0, nullptr);
    }
    void Emit(U64 peer, Kind kind, const Hash& hash, std::uint32_t total, std::uint32_t offset, const std::uint8_t* payload, std::uint32_t length = 0) {
        Outgoing o; o.peer = peer; o.header.kind = kind; o.header.sender = self_; o.header.nonce = nonce_; o.header.receiverNonce = PeerNonce(peer);
        o.header.hash = hash; o.header.total = total; o.header.offset = offset; o.header.length = length;
        if (outbox_.size() >= 512) return;
        o.bytes = Encode(o.header, payload);
        outbox_.push_back(std::move(o));
    }
};
}

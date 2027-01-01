#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "EmoteApi.h"
#include "EmoteProtocol.h"
#include "EmoteRosterAdapter.h"
#include "EmoteLibrary.h"
#include "EmoteTransfer.h"
#include "EmoteLog.h"
#include "EmoteMute.h"
#include "EmoteWords.h"
#include "EmoteSilence.h"
#include "EmoteModNote.h"
#include "../../common/CombatTelemetry/PeerNetworkIdentity.h"
#include "../../common/CombatTelemetry/NrarSnapshotAbi.h"
#include "../../common/CombatTelemetry/RoomPeerIdentity.h"
#include <bcrypt.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

namespace ew {
namespace {
using protocol::U64;
using protocol::Lane;
// Checked against the project's native transport sources/configuration before
// allocation. Telemetry uses 19794; neither queue is read or closed here.
constexpr int Channel = 19815;
struct SteamNetworkIdentity {
    std::int32_t type = 16, size = 8; U64 steam = 0; std::array<std::uint8_t, 120> unused{};
};
static_assert(sizeof(SteamNetworkIdentity) == 136 && offsetof(SteamNetworkIdentity, steam) == 8);
struct MessagePrefix { void* data = nullptr; std::int32_t bytes = 0; std::uint32_t connection = 0; SteamNetworkIdentity peer{}; };
static_assert(offsetof(MessagePrefix, peer) == 16);

// A narrow independent adapter is necessary: the existing SteamTransport owns
// telemetry Frames/Ledger and hard-codes its channel. Bind the same proven ABI,
// without copying statistics or depending on the statistics feature switch.
struct Transport {
    using Getter = void*(__cdecl*)();
    using SendFn = bool(__cdecl*)(void*, U64, const void*, std::uint32_t, int, int);
    using AvailableFn = bool(__cdecl*)(void*, std::uint32_t*, int);
    using ReadFn = bool(__cdecl*)(void*, void*, std::uint32_t, std::uint32_t*, U64*, int);
    using AcceptFn = bool(__cdecl*)(void*, U64);
    using CloseFn = bool(__cdecl*)(void*, U64, int);
    using MessageSendFn = int(__cdecl*)(void*, const SteamNetworkIdentity*, const void*, std::uint32_t, int, int);
    using MessageReceiveFn = int(__cdecl*)(void*, int, void**, int);
    using MessageAcceptFn = bool(__cdecl*)(void*, const SteamNetworkIdentity*);
    using MessageCloseFn = bool(__cdecl*)(void*, const SteamNetworkIdentity*, int);
    using MessageReleaseFn = void(__cdecl*)(void*);
    void* legacy = nullptr; SendFn send = nullptr; AvailableFn available = nullptr; ReadFn read = nullptr; AcceptFn accept = nullptr; CloseFn close = nullptr;
    void* messages = nullptr; MessageSendFn messageSend = nullptr; MessageReceiveFn messageReceive = nullptr;
    MessageAcceptFn messageAccept = nullptr; MessageCloseFn messageClose = nullptr; MessageReleaseFn release = nullptr;
    U64 sent = 0, received = 0, failed = 0, malformed = 0, messagesTx = 0, messagesRx = 0, legacyTx = 0, legacyRx = 0;
    struct OpenPeer { U64 id = 0, acceptedAt = 0; bool attempted = false; };
    std::array<OpenPeer, protocol::MaximumMembers> open{};
    bool Modern() const noexcept { return messages && messageSend && messageReceive && messageAccept && messageClose && release; }
    bool Legacy() const noexcept { return legacy && send && available && read && accept && close; }
    bool Ready() const noexcept { return Modern() || Legacy(); }
    void Bind(HMODULE module) noexcept {
        if (!module) return;
        __try {
            const auto modernGet = reinterpret_cast<Getter>(GetProcAddress(module, "SteamAPI_SteamNetworkingMessages_SteamAPI_v002"));
            if (!messages && modernGet) messages = modernGet();
            messageSend = reinterpret_cast<MessageSendFn>(GetProcAddress(module, "SteamAPI_ISteamNetworkingMessages_SendMessageToUser"));
            messageReceive = reinterpret_cast<MessageReceiveFn>(GetProcAddress(module, "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel"));
            messageAccept = reinterpret_cast<MessageAcceptFn>(GetProcAddress(module, "SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser"));
            messageClose = reinterpret_cast<MessageCloseFn>(GetProcAddress(module, "SteamAPI_ISteamNetworkingMessages_CloseChannelWithUser"));
            release = reinterpret_cast<MessageReleaseFn>(GetProcAddress(module, "SteamAPI_SteamNetworkingMessage_t_Release"));
            const auto legacyGet = reinterpret_cast<Getter>(GetProcAddress(module, "SteamAPI_SteamNetworking_v006"));
            if (!legacy && legacyGet) legacy = legacyGet();
            send = reinterpret_cast<SendFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_SendP2PPacket"));
            available = reinterpret_cast<AvailableFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_IsP2PPacketAvailable"));
            read = reinterpret_cast<ReadFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_ReadP2PPacket"));
            accept = reinterpret_cast<AcceptFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_AcceptP2PSessionWithUser"));
            close = reinterpret_cast<CloseFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_CloseP2PChannelWithUser"));
        } __except (EXCEPTION_EXECUTE_HANDLER) { messages = legacy = nullptr; }
    }
    bool Send(U64 peer, const protocol::Bytes& bytes, Lane lane) noexcept { return Send(peer, bytes.data(), bytes.size(), lane); }
    bool Send(U64 peer, const std::uint8_t* data, std::size_t size, Lane lane) noexcept {
        bool ok = false;
        __try {
            if (lane == Lane::Messages && Modern()) {
                SteamNetworkIdentity identity; identity.steam = peer;
                // Reliable messages, using the game's already-initialized backend.
                ok = messageSend(messages, &identity, data, static_cast<std::uint32_t>(size), 8, Channel) == 1; ++messagesTx;
            } else if (lane == Lane::Legacy && Legacy()) {
                ok = send(legacy, peer, data, static_cast<std::uint32_t>(size), 2, Channel); ++legacyTx;
            } else return false;
        } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
        if (ok) ++sent; else ++failed;
        return ok;
    }
    bool Accept(U64 peer, Lane lane) noexcept {
        __try {
            if (lane == Lane::Messages && Modern()) { SteamNetworkIdentity id; id.steam = peer; return messageAccept(messages, &id); }
            if (lane == Lane::Legacy && Legacy()) return accept(legacy, peer);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        return false;
    }
    void Close(U64 peer) noexcept {
        __try {
            if (Modern()) { SteamNetworkIdentity id; id.steam = peer; (void)messageClose(messages, &id, Channel); }
            if (Legacy()) (void)close(legacy, peer, Channel);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    int ReceiveMessages(void** output, int capacity) noexcept {
        __try { return Modern() ? messageReceive(messages, Channel, output, capacity) : 0; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
    }
    void Release(void* message) noexcept { __try { if (release && message) release(message); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
    bool Available(std::uint32_t& bytes) noexcept { __try { return Legacy() && available(legacy, &bytes, Channel); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
    bool Read(void* buffer, std::uint32_t capacity, std::uint32_t& size, U64& sender) noexcept {
        __try { return Legacy() && read(legacy, buffer, capacity, &size, &sender, Channel); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
};

// In the Roundtable under Seamless the native session table stays empty until
// the expedition flow, so remote actors cannot be resolved natively there.
// RoomPeerIdentity.h (shared with the wardrobe) binds them through the room's
// Steam lobby: one-to-one character-name claims, then the single-unknown rule.

SRWLOCK stateLock = SRWLOCK_INIT;
struct Exclusive { Exclusive() noexcept { AcquireSRWLockExclusive(&stateLock); } ~Exclusive() { ReleaseSRWLockExclusive(&stateLock); } };
struct Shared { Shared() noexcept { AcquireSRWLockShared(&stateLock); } ~Shared() { ReleaseSRWLockShared(&stateLock); } };
protocol::Protocol state;
chat::Chat chatState;    // party chat; same authorization as emote events
Transport transport;
transfer::Manager* transfers = nullptr; // created on first tick (library store must exist)
U64 nextOffer = 0;
// Emotes a mod triggered: what goes out with ours, and what teammates said about theirs (EmoteModNote.h).
std::array<note::Note, 16> sentNotes{}, heardNotes{}; std::size_t sentNote = 0, heardNote = 0;
const char* HeardMod(U64 sender, U64 nonce, U64 sequence) noexcept {
    for (const auto& n : heardNotes) if (n.sequence == sequence && n.sender == sender && n.nonce == nonce) return n.name;
    return nullptr;
}
// Published for the render thread; the manager itself stays worker-owned.
SRWLOCK progressLock = SRWLOCK_INIT;
struct Progress { Hash hash{}; int status = 0; float progress = 0; };
std::vector<Progress> progress;
meter_peer::NativeReader native;
meter_peer::SteamIdentity steamIdentity;
meter_peer::RoomIdentity roomIdentity;
U64 rosterSequence = 0;
U64 nextBind = 0, nextRoster = 0, nextSummary = 0, lastRosterAt = 0, unresolved = 0;
U64 lastSourceStamp = 0, lastSourceSequence = 0;
const char* rosterStatus = "Waiting for authoritative roster";
const char* lastRosterReject = nullptr;
SubmitFailure lastSubmitFailure = SubmitFailure::None;
bool transportLogged = false;
struct ProcessReader {
    template<class T> bool operator()(U64 address, T& output) const noexcept { return meter_peer::Read(address, output); }
};

U64 NewNonce() noexcept {
    U64 value = 0;
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&value), sizeof(value), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        LARGE_INTEGER timer{}; QueryPerformanceCounter(&timer);
        value = static_cast<U64>(timer.QuadPart) ^ (GetTickCount64() << 23) ^ (static_cast<U64>(GetCurrentProcessId()) << 32) ^ reinterpret_cast<U64>(&state);
    }
    if (!value || value == state.nonce) value ^= 0x9E3779B97F4A7C15ULL;
    return value ? value : 1;
}
// Party list read straight from the game's player set (replaces the separate
// NRAR roster probe); Assess() then re-validates every value live.
int CopyRoster(NrarRosterSnapshotV1& snapshot, U64 now) noexcept {
    ProcessReader reader;
    return roster::Build(snapshot, reinterpret_cast<U64>(GetModuleHandleW(nullptr)), now, ++rosterSequence, reader) ? 1 : 0;
}
void Bind(U64 now) noexcept {
    if (now < nextBind) return; nextBind = now + 2000;
    if (auto module = GetModuleHandleW(L"steam_api64.dll")) { steamIdentity.Bind(module); transport.Bind(module); roomIdentity.Bind(module); }
    if (!native.ready) (void)native.Initialize(reinterpret_cast<U64>(GetModuleHandleW(nullptr)));
    if (transport.Ready() && !transportLogged) {
        transportLogged = true;
        Trace("TRANSPORT_READY", "channel=%d|messages=%u|legacy=%u|native_identity=%u|stats_independent=1", Channel, transport.Modern() ? 1U : 0U, transport.Legacy() ? 1U : 0U, native.ready ? 1U : 0U);
    }
}
void MissingRoster(const char* reason, U64 now) noexcept {
    if (state.rosterReady) Trace("ROSTER_LOST", "reason=%s|events_cleared=1", reason);
    if (lastRosterAt && now >= lastRosterAt && now - lastRosterAt < 1500) state.SuspendRoster();
    else {
        if (state.nonce) Trace("ROSTER_BINDINGS_EXPIRED", "old_session=%llu|fresh_session_required=1", state.nonce);
        state.ClearRoster(); lastRosterAt = 0;
        if (transfers) transfers->Clear();
    }
    unresolved = 0; rosterStatus = reason;
}
void RejectRoster(const char* reason, const NrarRosterSnapshotV1& snapshot, int copyResult, U64 now) noexcept {
    MissingRoster(reason, now);
    if (!lastRosterReject || std::strcmp(lastRosterReject, reason) != 0) {
        lastRosterReject = reason;
        Trace("ROSTER_REJECTED", "reason=%s|copy=%d|schema=%u|bytes=%u|valid=%u|fresh=%u|sequence=%llu|snapshot_age_ms=%llu|future_timestamp=%u|members=%u|capacity=%u|world=0x%llX|actor=0x%llX|handle=0x%llX", reason, copyResult, snapshot.schemaVersion, snapshot.structSize, snapshot.valid, snapshot.sourceFresh, snapshot.sequence, now >= snapshot.observedAtMs ? now - snapshot.observedAtMs : 0, snapshot.observedAtMs > now ? 1U : 0U, snapshot.memberCount, snapshot.sourceCapacity, snapshot.world, snapshot.controlledActor, snapshot.controlledHandle);
    }
}
void Roster(U64 now) noexcept {
    if (now < nextRoster) return; nextRoster = now + 200;
    NrarRosterSnapshotV1 snapshot{}; snapshot.structSize = sizeof(snapshot);
    const int copyResult = CopyRoster(snapshot, now);
    if (copyResult <= 0) { RejectRoster("party_list_unavailable", snapshot, copyResult, now); return; }
    const U64 self = steamIdentity.Self();
    if (!meter_peer::Individual(self) || !native.ready) { RejectRoster("authenticated_native_identity_unavailable", snapshot, copyResult, now); return; }
    ProcessReader reader;
    const auto assessment = roster::Assess(snapshot, reinterpret_cast<U64>(GetModuleHandleW(nullptr)), now, reader);
    if (!assessment.Ready()) { RejectRoster(roster::Name(assessment.reason), snapshot, copyResult, now); return; }
    std::array<protocol::Binding, protocol::MaximumMembers> bindings{}; std::size_t count = 0; unsigned localCount = 0; unresolved = 0;
    std::array<meter_peer::RoomIdentity::Pending, protocol::MaximumMembers> pending{}; std::array<std::size_t, protocol::MaximumMembers> pendingRow{};
    std::size_t pendingRows = 0, hidden = 0;
    auto add = [&](U64 identity, const NrarRosterMemberV1& row) noexcept {
        for (std::size_t j = 0; j < count; ++j) if (bindings[j].id == identity) return false;
        auto& member = bindings[count++]; member.id = identity; member.actor = row.actor; member.handle = row.handle; member.local = row.local != 0;
        if (!steamIdentity.Name(identity, member.name, sizeof(member.name))) strcpy_s(member.name, member.local ? "Local player" : "Teammate");
        return true;
    };
    for (std::size_t i = 0; i < snapshot.memberCount; ++i) {
        const auto& row = snapshot.members[i]; if (!row.present) continue;
        if (!assessment.memberLive[i]) { if (!row.local) { ++unresolved; ++hidden; } continue; }
        U64 identity = 0;
        if (row.local) {
            if (row.actor != snapshot.controlledActor || row.handle != snapshot.controlledHandle) continue;
            identity = self; ++localCount;
        } else {
            identity = native.ResolveCached(row.actor, row.handle);
            if (!meter_peer::Individual(identity) || identity == self) {
                ++unresolved;
                if (pendingRows < pending.size()) { pending[pendingRows] = {row.actor, row.handle}; pendingRow[pendingRows++] = i; }
                continue;
            }
        }
        if (!add(identity, row)) { RejectRoster("duplicate_native_party_identity", snapshot, copyResult, now); return; }
    }
    if (localCount == 1) {
        // Called every pass (also with nothing pending) so our own name claim stays published.
        std::array<U64, protocol::MaximumMembers> bound{}; for (std::size_t j = 0; j < count; ++j) bound[j] = bindings[j].id;
        std::array<meter_peer::RoomIdentity::Result, protocol::MaximumMembers> found{};
        roomIdentity.Resolve(self, snapshot.controlledActor, native.ready, pending.data(), pendingRows, hidden, bound.data(), count, found.data());
        for (std::size_t k = 0; k < pendingRows; ++k) {
            if (!meter_peer::Individual(found[k].id) || found[k].id == self) continue;
            const auto& row = snapshot.members[pendingRow[k]];
            if (!add(found[k].id, row)) continue;
            --unresolved;
            if (found[k].fresh) Trace("ROSTER_ROOM_MATCH", "peer=%llu|actor=0x%llX|via=%s|lobby=%llu|native_identity=unavailable", found[k].id, row.actor, meter_peer::RoomIdentity::Name(found[k].via), roomIdentity.Lobby());
        }
        char room[1536];
        if (roomIdentity.Describe(room, sizeof(room))) Trace("ROOM_IDENTITY", "%s", room);
    }
    if (localCount != 1 || !count) { RejectRoster("local_actor_binding_unavailable", snapshot, copyResult, now); return; }
    // World and local body are a local session boundary. SetRoster also compares
    // every native party actor/handle binding, independent of roster ordering.
    U64 context = 1469598103934665603ULL;
    for (const U64 value : {snapshot.world, snapshot.controlledActor, snapshot.controlledHandle}) { context ^= value; context *= 1099511628211ULL; }
    if (!context) context = 1;
    const U64 oldNonce = state.nonce;
    const bool wasReady = state.rosterReady;
    (void)state.SetRoster(self, NewNonce(), context, bindings.data(), count, now);
    if (state.nonce != oldNonce) {
        Trace("ROSTER_BOUND", "self=%llu|members=%zu|unresolved=%llu|world=0x%llX|actor=0x%llX|handle=0x%llX|session=%llu|snapshot_age_ms=%llu|live_validation=1", self, count, unresolved, snapshot.world, snapshot.controlledActor, snapshot.controlledHandle, state.nonce, assessment.timestampAgeMs);
        for (std::size_t i = 0; i < count; ++i) Trace("MEMBER_BOUND", "peer=%llu|local=%u|actor=0x%llX|handle=0x%llX|name=%s", bindings[i].id, bindings[i].local ? 1U : 0U, bindings[i].actor, bindings[i].handle, bindings[i].name);
    } else if (!wasReady && state.rosterReady) Trace("ROSTER_RESUMED", "session=%llu|snapshot_age_ms=%llu|live_validation=1|new_hello_required=1", state.nonce, assessment.timestampAgeMs);
    lastSourceStamp = snapshot.observedAtMs; lastSourceSequence = snapshot.sequence; lastRosterReject = nullptr;
    lastRosterAt = now; rosterStatus = unresolved ? "Some party identities are still pending" : "Authoritative party identities ready";
}
void Reconcile(U64 now) noexcept {
    for (auto& opened : transport.open) if (opened.id) {
        const auto* peer = state.Find(opened.id);
        if (!peer || peer->member.local) {
            transport.Close(opened.id); if (transfers) transfers->Drop(opened.id);
            Trace("PEER_LEFT", "peer=%llu|private_channel_closed=%d|transfers_dropped=1", opened.id, Channel); opened = {};
        }
    }
    if (!state.rosterReady || !transport.Ready()) return;
    for (const auto& peer : state.peers) if (peer.member.id && !peer.member.local) {
        Transport::OpenPeer* found = nullptr;
        for (auto& opened : transport.open) if (opened.id == peer.member.id) { found = &opened; break; }
        if (!found) for (auto& opened : transport.open) if (!opened.id) { opened.id = peer.member.id; found = &opened; break; }
        if (!found || (found->attempted && now >= found->acceptedAt && now - found->acceptedAt < 1000)) continue;
        found->acceptedAt = now; found->attempted = true;
        if (transport.Modern()) (void)transport.Accept(found->id, Lane::Messages);
        if (transport.Legacy()) (void)transport.Accept(found->id, Lane::Legacy);
    }
}
const char* TransferKind(transfer::Kind k) noexcept {
    switch (k) { case transfer::Kind::Offer: return "offer"; case transfer::Kind::Want: return "want"; case transfer::Kind::Chunk: return "chunk"; case transfer::Kind::Missing: return "missing"; }
    return "?";
}
// Sticker bytes are accepted only from a confirmed party member, bound to both
// current handshake nonces (same authorization as emote events).
void ConsumeTransfer(U64 sender, const void* data, std::size_t size, U64 now, Lane lane) noexcept {
    transfer::Header header; const std::uint8_t* payload = nullptr;
    const char* reason = nullptr;
    const auto* peer = state.Find(sender);
    if (!transfers) reason = "not_ready";
    else if (!transfer::Decode(data, size, header, payload)) reason = "malformed";
    else if (!state.rosterReady || !peer || peer->member.local) reason = "not_member";
    else if (header.sender != sender) reason = "sender_mismatch";
    else if (!state.Compatible(*peer, now)) reason = "not_confirmed";
    else if (header.nonce != peer->nonce || header.receiverNonce != state.nonce) reason = "wrong_session";
    if (!reason && header.kind == transfer::Kind::Offer && mute::Hides(sender, mute::Emote)) return; // 屏蔽表情: no prefetch
    if (reason) {
        ++transport.malformed;
        static logging::FirstReasons reasons;
        if (reasons.First(reason)) Trace("TRANSFER_REJECTED", "peer=%llu|lane=%u|bytes=%zu|reason=%s", sender, static_cast<unsigned>(lane), size, reason);
        return;
    }
    try { transfers->Receive(sender, header, payload, now); } catch (...) { Trace("TRANSFER_FAILED", "reason=cpp_exception|peer=%llu", sender); return; }
}
// Chat lines: same authorization as sticker transfers. Never put message text in Trace.
void ConsumeChat(U64 sender, const void* data, std::size_t size, U64 now, Lane lane) noexcept {
    chat::Header header; const char* text = nullptr;
    const char* reason = nullptr;
    const auto* peer = state.Find(sender);
    if (!chat::Decode(data, size, header, text)) reason = "malformed";
    else if (!state.rosterReady || !peer || peer->member.local) reason = "not_member";
    else if (header.sender != sender) reason = "sender_mismatch";
    else if (!state.Compatible(*peer, now)) reason = "not_confirmed";
    else if (header.nonce != peer->nonce || header.receiverNonce != state.nonce) reason = "wrong_session";
    chat::ReceiveResult result{};
    // The packet stays alive through Receive. Keep the original byte count even if Mask shortens it.
    // 屏蔽词: a teammate's line (an older DLL sends anything) arrives with the words as *. Never longer than the original.
    std::string masked; unsigned maskedWords = 0;
    if (!reason && header.kind == chat::Kind::Text && text && header.length) {
        try {
            masked = words::Mask(std::string_view(text, header.length));
            if (masked.size() <= header.length && masked != std::string_view(text, header.length)) { text = masked.data(); header.length = static_cast<std::uint16_t>(masked.size()); maskedWords = 1; }
        } catch (...) {}
    }
    if (!reason) { result = chatState.Receive(sender, header, text, peer->nonce, peer->member.name, now); if (!result.accepted) reason = result.reason; }
    if (maskedWords && result.text) Trace("CHAT_MASKED", "peer=%llu|seq=%llu|text_bytes=%u", sender, header.sequence, header.length);
    if (reason) {
        ++transport.malformed;
        static logging::FirstReasons reasons;
        if (reasons.First(reason)) Trace("CHAT_REJECTED", "peer=%llu|lane=%u|bytes=%zu|reason=%s", sender, static_cast<unsigned>(lane), size, reason);
        return;
    }
    if (result.text) Trace("CHAT_RX", "peer=%llu|seq=%llu|text_bytes=%u|phrase=%u|lane=%u", sender, header.sequence, header.length, (header.flags & chat::FlagPhrase) ? 1U : 0U, static_cast<unsigned>(lane));
}
void ConsumeNote(U64 sender, const void* data, std::size_t size, U64 now) noexcept {
    note::Note n; const auto* peer = state.Find(sender);
    if (!note::Decode(data, size, n) || !state.rosterReady || !peer || peer->member.local || n.sender != sender ||
        !state.Compatible(*peer, now) || n.nonce != peer->nonce || n.receiverNonce != state.nonce) { ++transport.malformed; return; }
    if (!HeardMod(sender, n.nonce, n.sequence)) heardNotes[heardNote++ % heardNotes.size()] = n;
}
void Consume(U64 sender, const void* data, std::size_t size, U64 now, Lane lane) noexcept {
    ++transport.received; if (lane == Lane::Messages) ++transport.messagesRx; else ++transport.legacyRx;
    if (chat::IsChat(data, size)) { ConsumeChat(sender, data, size, now, lane); return; }
    if (transfer::IsTransfer(data, size)) { ConsumeTransfer(sender, data, size, now, lane); return; }
    if (note::Is(data, size)) { ConsumeNote(sender, data, size, now); return; }
    protocol::Frame frame;
    const bool decoded = protocol::Decode(data, size, frame);
    const auto result = decoded ? state.Receive(sender, frame, now, lane) : state.Receive(sender, data, size, now, lane);
    if (!result.accepted) {
        static std::array<bool, static_cast<std::size_t>(protocol::Rejection::UnexpectedAck) + 1> seen{};
        const auto reason = static_cast<unsigned>(result.reason);
        if (reason < seen.size() && !seen[reason]) {
            seen[reason] = true;
            Trace("PACKET_REJECTED", "peer=%llu|lane=%u|bytes=%zu|reason=%u", sender, static_cast<unsigned>(lane), size, reason);
        }
        return;
    }
    if (result.event) {
        const bool sticker = protocol::HasSticker(frame.choice.sticker);
        bool builtin = false;
        const bool have = sticker && library::Has(frame.choice.sticker, &builtin);
        const auto hex = sticker ? gif::HashHex(frame.choice.sticker) : "-";
        // 屏蔽表情: the event is still acknowledged, but its bubble never shows and its sticker is not fetched.
        // Same for more of them than one person may show (result.excess).
        const bool muted = result.excess || mute::Hides(sender, mute::Emote);
        // An unknown sticker is fetched from the sender right away (urgent).
        if (!muted && sticker && !have && transfers) { try { transfers->Need(frame.choice.sticker, sender, 0, true, now); } catch (...) {} }
        if (!muted && sticker && have) library::Request(frame.choice.sticker);
        const auto* heardFrom = HeardMod(sender, frame.nonce, frame.sequence);
        Trace("EVENT_RX", "peer=%llu|seq=%llu|gesture=%d|sticker=%.16s|sticker_cached=%u|ttl_ms=%u|lane=%u|remote_gesture_call=0|muted=%u|excess=%u|mod=%s", sender, frame.sequence, frame.choice.gesture,
            hex.c_str(), have ? 1U : 0U, frame.choice.durationMs, static_cast<unsigned>(lane), muted ? 1U : 0U, result.excess ? 1U : 0U, heardFrom ? heardFrom : "-");
    }
}
bool AcceptableSize(std::int64_t n) noexcept {
    return n == static_cast<std::int64_t>(protocol::WireBytes) ||
        (n >= static_cast<std::int64_t>(chat::HeaderBytes) && n <= static_cast<std::int64_t>(chat::HeaderBytes + chat::MaximumTextBytes)) ||
        (n >= static_cast<std::int64_t>(transfer::HeaderBytes) && n <= static_cast<std::int64_t>(transfer::HeaderBytes + transfer::ChunkBytes));
}
std::array<std::uint8_t, transfer::HeaderBytes + transfer::ChunkBytes> packetStorage{};
struct PacketView { std::size_t size = 0; const std::uint8_t* data() const noexcept { return packetStorage.data(); } } packet;
bool CopyBytes(U64 from, std::size_t size, PacketView& out) noexcept {
    if (size > packetStorage.size()) return false;
    __try { std::memcpy(packetStorage.data(), reinterpret_cast<const void*>(from), size); out.size = size; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void Poll(U64 now) noexcept {
    if (transport.Modern()) {
        std::array<void*, 32> messages{}; const int count = transport.ReceiveMessages(messages.data(), static_cast<int>(messages.size()));
        if (count < 0 || count > static_cast<int>(messages.size())) { ++transport.malformed; static bool logged = false; if (!logged) { logged = true; Trace("RECEIVE_FAILED", "lane=messages|count=%d", count); } }
        else for (int i = 0; i < count; ++i) {
            void* raw = messages[static_cast<std::size_t>(i)]; MessagePrefix prefix{};
            if (raw && meter_peer::Read(reinterpret_cast<U64>(raw), prefix) && AcceptableSize(prefix.bytes) && prefix.data &&
                prefix.peer.type == 16 && prefix.peer.size == 8 && CopyBytes(reinterpret_cast<U64>(prefix.data), static_cast<std::size_t>(prefix.bytes), packet)) {
                Consume(prefix.peer.steam, packet.data(), packet.size, now, Lane::Messages);
            } else { ++transport.malformed; static bool logged = false; if (!logged) { logged = true; Trace("PACKET_MALFORMED", "lane=messages|bytes=%d", prefix.bytes); } }
            transport.Release(raw);
        }
    }
    if (transport.Legacy()) for (unsigned budget = 0; budget < 32; ++budget) {
        std::uint32_t advertised = 0; if (!transport.Available(advertised)) break;
        static std::array<std::uint8_t, 65536> bytes{}; std::uint32_t read = 0; U64 sender = 0;
        if (!transport.Read(bytes.data(), static_cast<std::uint32_t>(bytes.size()), read, sender)) {
            ++transport.malformed; static bool logged = false; if (!logged) { logged = true; Trace("RECEIVE_FAILED", "lane=legacy|advertised=%u", advertised); } break;
        }
        if (!AcceptableSize(read) || advertised != read) { ++transport.malformed; static bool logged = false; if (!logged) { logged = true; Trace("PACKET_MALFORMED", "lane=legacy|peer=%llu|bytes=%u|advertised=%u", sender, read, advertised); } continue; }
        Consume(sender, bytes.data(), read, now, Lane::Legacy);
    }
}
void Flush() noexcept {
    protocol::Directed outbound;
    for (unsigned budget = 0; budget < 256 && state.Pop(outbound); ++budget) {
        if (!state.rosterReady || !state.Find(outbound.peer)) continue;
        const auto bytes = protocol::Encode(outbound.frame);
        for (const auto lane : {Lane::Messages, Lane::Legacy}) {
            if (outbound.lane != Lane::Both && outbound.lane != lane) continue;
            if ((lane == Lane::Messages && !transport.Modern()) || (lane == Lane::Legacy && !transport.Legacy())) continue;
            if (outbound.frame.kind == protocol::Kind::Event) for (note::Note n : sentNotes) if (n.sequence == outbound.frame.sequence && n.nonce == outbound.frame.nonce) {
                n.receiverNonce = outbound.frame.receiverNonce; const auto mark = note::Encode(n);
                (void)transport.Send(outbound.peer, mark.data(), mark.size(), lane);
            }
            const bool ok = transport.Send(outbound.peer, bytes, lane);
            if (!ok) {
                static std::array<logging::RepeatState, 3> failures{};
                if (failures[static_cast<unsigned>(lane)].ShouldLog(0, GetTickCount64()))
                    Trace("SEND_FAILED", "peer=%llu|kind=%u|seq=%llu|ack=%llu|lane=%u", outbound.peer, static_cast<unsigned>(outbound.frame.kind), outbound.frame.sequence, outbound.frame.ack, static_cast<unsigned>(lane));
            }
        }
    }
}
Lane PeerLane(const protocol::Peer& p) noexcept {
    if (p.lane == Lane::Messages && transport.Modern()) return Lane::Messages;
    if (p.lane == Lane::Legacy && transport.Legacy()) return Lane::Legacy;
    return transport.Modern() ? Lane::Messages : Lane::Legacy;
}
void Transfers(U64 now) noexcept {
    try {
        if (!transfers) transfers = new transfer::Manager(library::Store());
        transfers->SetIdentity(state.self, state.nonce);
        if (state.rosterReady) {
            for (const auto& p : state.peers) if (p.member.id && !p.member.local && state.Compatible(p, now)) transfers->SetPeerNonce(p.member.id, p.nonce);
            // Prefetch: announce custom stickers so teammates have them before use.
            if (now >= nextOffer) {
                nextOffer = now + 5000;
                const auto wheel = library::Wheel(), modStickers = library::ModStickers();
                for (const auto& p : state.peers) if (p.member.id && !p.member.local && state.Compatible(p, now))
                {
                    for (const auto& info : wheel) if (info.origin == library::Origin::Custom && info.bytes) transfers->Offer(p.member.id, info.hash, info.bytes, now);
                    for (const auto& info : modStickers) if (info.bytes) transfers->Offer(p.member.id, info.hash, info.bytes, now);
                }
            }
        }
        transfers->Tick(now);
        transfer::Outgoing out;
        for (unsigned budget = 0; budget < 64 && transfers->Pop(out); ++budget) {
            const auto* p = state.Find(out.peer);
            if (!state.rosterReady || !p || p->member.local || !state.Compatible(*p, now)) continue;
            const bool ok = transport.Send(out.peer, out.bytes.data(), out.bytes.size(), PeerLane(*p));
            if (!ok) transfers->SendFailed(out);
            if (!ok) {
                static logging::RepeatState failures;
                if (failures.ShouldLog(0, now)) Trace("TRANSFER_SEND_FAILED", "peer=%llu|kind=%s|hash=%.16s|total=%u|offset=%u|bytes=%zu", out.peer, TransferKind(out.header.kind), gif::HashHex(out.header.hash).c_str(), out.header.total, out.header.offset, out.bytes.size());
            }
        }
        // Publish progress of stickers referenced by current popups.
        std::vector<Progress> next;
        for (const auto& popup : state.popups) if (popup.member.id && protocol::HasSticker(popup.choice.sticker)) {
            Progress item; item.hash = popup.choice.sticker; float value = 0;
            const auto status = transfers->State(item.hash, value);
            item.status = status == transfer::Status::Queued ? 1 : status == transfer::Status::Receiving ? 2 : status == transfer::Status::Failed ? 3 : 0;
            item.progress = value; next.push_back(item);
        }
        AcquireSRWLockExclusive(&progressLock); progress.swap(next); ReleaseSRWLockExclusive(&progressLock);
    } catch (...) { Trace("TRANSFER_FAILED", "reason=cpp_exception"); }
}
std::size_t ChatPeers(std::array<chat::PeerView, protocol::MaximumMembers>& views, U64 now) noexcept {
    std::size_t n = 0;
    if (state.rosterReady) for (const auto& p : state.peers) if (p.member.id && !p.member.local) views[n++] = {p.member.id, p.nonce, state.Compatible(p, now)};
    return n;
}
void ChatTick(U64 now) noexcept {
    // The chat session follows the emote session (the nonce changes on every rebind).
    if (state.nonce) chatState.SetSession(state.self, state.nonce); else chatState.ClearSession();
    std::array<chat::PeerView, protocol::MaximumMembers> views{};
    const std::size_t count = ChatPeers(views, now);
    chatState.Tick(now, views.data(), count);
    chat::Outgoing out;
    for (unsigned budget = 0; budget < 64 && chatState.Pop(out); ++budget) {
        const auto* p = state.Find(out.peer);
        if (!state.rosterReady || !p || p->member.local || !state.Compatible(*p, now)) continue;
        const bool ok = transport.Send(out.peer, out.packet.bytes.data(), out.packet.size, PeerLane(*p));
        if (!ok) { static logging::RepeatState failures; if (failures.ShouldLog(0, now)) Trace("CHAT_SEND_FAILED", "peer=%llu|bytes=%zu", out.peer, out.packet.size); }
    }
}
void CopyMember(const protocol::Binding& input, Member& output) noexcept {
    output = {}; output.id = input.id; output.actor = input.actor; output.handle = input.handle; output.local = input.local;
    std::memcpy(output.name, input.name, sizeof(output.name)); output.name[sizeof(output.name) - 1] = 0;
}
void LogPeerStates(U64 now) noexcept {
    struct PeerLog { U64 id = 0, session = 0, remote = 0; bool compatible = false; };
    static std::array<PeerLog, protocol::MaximumMembers> previous{};
    for (auto& item : previous) if (item.id && !state.Find(item.id)) item = {};
    for (const auto& peer : state.peers) if (peer.member.id && !peer.member.local) {
        PeerLog* found = nullptr;
        for (auto& item : previous) if (item.id == peer.member.id) { found = &item; break; }
        if (!found) for (auto& item : previous) if (!item.id) { found = &item; break; }
        if (!found) continue;
        const bool compatible = state.Compatible(peer, now);
        if (found->id != peer.member.id || found->session != state.nonce || found->remote != peer.nonce || found->compatible != compatible) {
            Trace("PEER_STATE", "peer=%llu|session=%llu|remote_session=%llu|compatible=%u|lane=%u", peer.member.id, state.nonce, peer.nonce, compatible ? 1U : 0U, static_cast<unsigned>(peer.lane));
            *found = {peer.member.id, state.nonce, peer.nonce, compatible};
        }
    }
}
}

void NetworkTick() noexcept {
    Exclusive lock; const U64 now = GetTickCount64();
    Bind(now); Roster(now); Reconcile(now); Poll(now); state.Tick(now); Flush(); ChatTick(now); Transfers(now);
    LogPeerStates(now);
    if (now >= nextSummary) {
        nextSummary = now + 5000;
        Trace("NETWORK_STATE", "transport=%u|roster=%u|self=%llu|members=%zu|unresolved=%llu|hello_peers=%u|compatible=%u|tx=%llu|rx=%llu|acks=%llu|rejected=%llu|pending=%zu|messages_tx=%llu|messages_rx=%llu|legacy_tx=%llu|legacy_rx=%llu|identity_reason=%s|source_sequence=%llu|source_timestamp_age_ms=%llu|last_live_validation_age_ms=%llu|chat_tx=%llu|chat_rx=%llu|chat_acks=%llu|chat_expired=%llu", transport.Ready() ? 1U : 0U, state.rosterReady ? 1U : 0U, state.self, state.MemberCount(), unresolved, state.ConnectedCount(now), state.CompatibleCount(now), transport.sent, transport.received, state.acknowledgements, state.rejected + transport.malformed, state.PendingCount(), transport.messagesTx, transport.messagesRx, transport.legacyTx, transport.legacyRx, native.failure, lastSourceSequence, lastSourceStamp && now >= lastSourceStamp ? now - lastSourceStamp : 0, lastRosterAt && now >= lastRosterAt ? now - lastRosterAt : 0,
            chatState.sent, chatState.received, chatState.acknowledgements, chatState.expired);
        if (transfers) Trace("TRANSFER_STATE", "bytes_tx=%llu|bytes_rx=%llu|completed=%llu|failed=%llu|rejected=%llu|incoming=%u|streams=%u", transfers->bytesSent, transfers->bytesReceived, transfers->completed, transfers->failed, transfers->rejected, static_cast<unsigned>(transfers->IncomingCount()), static_cast<unsigned>(transfers->StreamCount()));
    }
}
namespace {
bool PartyFresh(U64 now) noexcept { return state.rosterReady && lastRosterAt && now >= lastRosterAt && now - lastRosterAt <= 1000; }
// After Submit took it: the picture marked as in use.
void Submitted(const Choice& choice, U64 now, const char* mod) noexcept {
    const bool sticker = protocol::HasSticker(choice.sticker);
    const auto hex = sticker ? gif::HashHex(choice.sticker) : "-";
    if (sticker && transfers) { try { transfers->Used(choice.sticker, now); } catch (...) {} }
    Trace("EVENT_LOCAL", "seq=%llu|gesture=%d|sticker=%.16s|compatible_peers=%u|native_gesture_queued=%u|mod=%s", state.sequence, choice.gesture, hex.c_str(), state.CompatibleCount(now), choice.gesture >= 0 ? 1U : 0U, mod ? mod : "-");
    // Steam calls remain worker-owned. The worker drains this bounded queue.
}
}
ModSubmit NetworkSubmitMod(const Choice& choice, const char* mod) noexcept {
    if (choice.gesture >= 0 || !protocol::HasSticker(choice.sticker) || !library::Has(choice.sticker)) return ModSubmit::Unavailable;
    if (silence::Active()) return ModSubmit::Muted;
    Exclusive lock; const U64 now = GetTickCount64();
    if (!PartyFresh(now)) return ModSubmit::NoParty;
    if (!state.Submit(choice, now, true)) return ModSubmit::Wait;
    auto& n = sentNotes[sentNote++ % sentNotes.size()]; n = {}; n.sender = state.self; n.nonce = state.nonce; n.sequence = state.sequence; strncpy_s(n.name, mod, _TRUNCATE);
    Submitted(choice, now, n.name);
    return ModSubmit::Sent;
}
bool NetworkSubmit(const Choice& choice) noexcept {
    const bool sticker = protocol::HasSticker(choice.sticker);
    bool builtin = false;
    const bool owned = !sticker || library::Has(choice.sticker, &builtin);
    Exclusive lock; const U64 now = GetTickCount64(); const protocol::Choice request = choice;
    lastSubmitFailure = SubmitFailure::None;
    if (sticker && silence::Active()) lastSubmitFailure = SubmitFailure::Muted;
    else if (!PartyFresh(now)) lastSubmitFailure = SubmitFailure::RosterUnavailable;
    else if (!protocol::ValidChoice(request)) lastSubmitFailure = SubmitFailure::InvalidChoice;
    else if (!owned) lastSubmitFailure = SubmitFailure::StickerUnavailable;
    else if (!state.CanSubmit(request, now)) lastSubmitFailure = SubmitFailure::Cooldown;
    if (lastSubmitFailure != SubmitFailure::None) {
        Trace("SUBMIT_REJECTED", "reason=%u|roster=%u|roster_reason=%s|gesture=%d|sticker=%.16s|duration=%u|cooldown_ms=%llu", static_cast<unsigned>(lastSubmitFailure), state.rosterReady ? 1U : 0U, rosterStatus, choice.gesture, sticker ? gif::HashHex(choice.sticker).c_str() : "-", choice.durationMs, protocol::SendIntervalMs); return false;
    }
    if (choice.gesture >= 0 && !QueueGesture(choice.gesture)) { lastSubmitFailure = SubmitFailure::GestureUnavailable; Trace("SUBMIT_REJECTED", "gesture=%d|reason=native_gesture_queue_not_ready", choice.gesture); return false; }
    if (!state.Submit(request, now)) return false;
    Submitted(choice, now, nullptr);
    return true;
}
void NetworkSnapshot(Snapshot& output) noexcept {
    Shared lock; const U64 now = GetTickCount64(); output = {};
    output.lastSubmitFailure = lastSubmitFailure;
    output.transportReady = transport.Ready(); output.rosterReady = state.rosterReady; output.gestureReady = GestureReady();
    output.self = state.self; output.connectedPeers = state.ConnectedCount(now); output.compatiblePeers = state.CompatibleCount(now);
    output.tx = transport.sent; output.rx = transport.received; output.acks = state.acknowledgements; output.rejected = state.rejected + transport.malformed;
    if (transfers) {
        output.transferIncoming = transfers->IncomingCount(); output.transferStreams = transfers->StreamCount(); output.transferCompleted = transfers->completed;
        output.transferFailed = transfers->failed; output.bytesSent = transfers->bytesSent; output.bytesReceived = transfers->bytesReceived;
    }
    output.chatSent = chatState.sent; output.chatReceived = chatState.received; output.chatAcks = chatState.acknowledgements;
    output.chatExpired = chatState.expired; output.chatRejected = chatState.rejected;
    for (const auto& peer : state.peers) if (peer.member.id && output.memberCount < 16) CopyMember(peer.member, output.members[output.memberCount++]);
    for (const auto& popup : state.popups) if (popup.member.id && now >= popup.receivedAt && now < popup.expiresAt && output.popupCount < 16) {
        if (popup.remote && mute::Hides(popup.member.id, mute::Emote)) continue;
        auto& result = output.popups[output.popupCount++]; CopyMember(popup.member, result.member);
        result.choice = popup.choice;
        result.serial = popup.serial; result.receivedAt = popup.receivedAt; result.expiresAt = popup.expiresAt; result.remote = popup.remote;
    }
    if (!transport.Ready()) strcpy_s(output.status, "Waiting for Steam transport");
    else if (!state.rosterReady) strcpy_s(output.status, rosterStatus);
    else sprintf_s(output.status, "Party %u | Hello %u | Compatible %u | ACK %llu | Pending %zu%s", output.memberCount, output.connectedPeers, output.compatiblePeers, output.acks, state.PendingCount(), unresolved ? " | Identity pending" : "");
}
bool NetworkPopupActive() noexcept {
    Shared lock; const U64 now = GetTickCount64();
    for (const auto& popup : state.popups) if (popup.member.id && now < popup.expiresAt && !(popup.remote && mute::Hides(popup.member.id, mute::Emote))) return true;
    return false;
}
chat::SubmitResult ChatSubmit(const std::string& text, bool phrase) noexcept {
    if (silence::Active()) { Trace("CHAT_NOT_SENT", "reason=lobby_mute|text_bytes=%zu", text.size()); return chat::SubmitResult::Muted; }
    Exclusive lock; const U64 now = GetTickCount64();
    const bool party = state.rosterReady && lastRosterAt && now >= lastRosterAt && now - lastRosterAt <= 1000;
    if (state.nonce) chatState.SetSession(state.self, state.nonce);
    std::array<chat::PeerView, protocol::MaximumMembers> views{};
    const std::size_t count = party ? ChatPeers(views, now) : 0;
    char name[96]{};
    const U64 self = state.self ? state.self : steamIdentity.Self();
    if (const auto* local = state.Find(self)) strncpy_s(name, local->member.name, _TRUNCATE);
    else if (!meter_peer::Individual(self) || !steamIdentity.Name(self, name, sizeof(name))) name[0] = 0;
    const auto result = chatState.Submit(text, phrase, name, views.data(), count, now);
    unsigned compatible = 0; for (std::size_t i = 0; i < count; ++i) compatible += views[i].compatible ? 1U : 0U;
    Trace(result == chat::SubmitResult::Sent ? "CHAT_LOCAL" : "CHAT_NOT_SENT", "result=%u|seq=%llu|text_bytes=%zu|phrase=%u|party=%u|compatible_peers=%u",
        static_cast<unsigned>(result), chatState.sequence, text.size(), phrase ? 1U : 0U, party ? 1U : 0U, compatible);
    // Steam calls stay worker-owned: the worker drains the chat outbox.
    return result;
}
std::size_t ChatLines(std::uint64_t after, chat::Line* out, std::size_t capacity) noexcept {
    Shared lock; std::size_t n = 0;
    chatState.ForEachLine([&](const chat::Line& line) { if (line.serial > after && n < capacity) out[n++] = line; });
    return n;
}
std::uint64_t ChatSerial() noexcept { Shared lock; return chatState.serial; }
int StickerTransfer(const Hash& hash, float& value) noexcept {
    value = 0; int status = 0;
    AcquireSRWLockShared(&progressLock);
    for (const auto& item : progress) if (item.hash == hash) { status = item.status; value = item.progress; break; }
    ReleaseSRWLockShared(&progressLock);
    return status;
}
}

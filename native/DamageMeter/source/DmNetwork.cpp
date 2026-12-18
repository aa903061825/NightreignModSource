// Transport ABI and lobby membership adapter adapted from EmoteWheel.
// All storage and channel ownership here belong to this DLL only.
#include "DmNetwork.h"
#include "DmNative.h"
#include "DmGame.h"
#include "DmRuntime.h"
#include "DmRosterAdapter.h"
#include "PeerNetworkIdentity.h"
#include "DmLoadout.h"
#include "DmNetLink.h"
#include "DmLanLink.h"
#include "DmLanFiles.h"
#include <atomic>
#include <bcrypt.h>
#include <cstring>
#include <algorithm>

namespace dm::net {
namespace {
constexpr std::size_t MaximumMembers = 16;
enum class Lane { Messages, Legacy };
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
    link::SessionInfo session = nullptr;   // 联机延迟：GetSessionConnectionInfo（同一个 ISteamNetworkingMessages）
    U64 sent = 0, received = 0, failed = 0, malformed = 0, messagesTx = 0, messagesRx = 0, legacyTx = 0, legacyRx = 0;
    struct OpenPeer { U64 id = 0, acceptedAt = 0; bool attempted = false; };
    std::array<OpenPeer, MaximumMembers> open{};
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
            session = reinterpret_cast<link::SessionInfo>(GetProcAddress(module, "SteamAPI_ISteamNetworkingMessages_GetSessionConnectionInfo"));
            const auto legacyGet = reinterpret_cast<Getter>(GetProcAddress(module, "SteamAPI_SteamNetworking_v006"));
            if (!legacy && legacyGet) legacy = legacyGet();
            send = reinterpret_cast<SendFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_SendP2PPacket"));
            available = reinterpret_cast<AvailableFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_IsP2PPacketAvailable"));
            read = reinterpret_cast<ReadFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_ReadP2PPacket"));
            accept = reinterpret_cast<AcceptFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_AcceptP2PSessionWithUser"));
            close = reinterpret_cast<CloseFn>(GetProcAddress(module, "SteamAPI_ISteamNetworking_CloseP2PChannelWithUser"));
        } __except (EXCEPTION_EXECUTE_HANDLER) { messages = legacy = nullptr; }
    }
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
// The room's Steam lobby (RevenantFix reconnect bridge, same ABI 永夜 uses)
// still lists the members; a single unresolved actor against a single
// unbound lobby member is unambiguous. More than one of each stays pending.
struct LobbyIdentity {
    struct Snapshot {
        std::uint32_t version = 1, size = sizeof(Snapshot);
        U64 master = 0, savedMaster = 0, expedition = 0, owner = 0, self = 0, generation = 0, revision = 0;
        std::uint32_t nativeLive = 0, reserved = 0;
    };
    using Query = std::uint32_t(__cdecl*)(Snapshot*);
    using Getter = void*(__cdecl*)();
    using CountFn = int(__cdecl*)(void*, U64);
    using MemberFn = U64(__cdecl*)(void*, U64, int);
    void* matchmaking = nullptr; CountFn count = nullptr; MemberFn member = nullptr;
    void Bind(HMODULE module) noexcept {
        if (!module || matchmaking) return;
        __try {
            const auto get = reinterpret_cast<Getter>(GetProcAddress(module, "SteamAPI_SteamMatchmaking_v009"));
            count = reinterpret_cast<CountFn>(GetProcAddress(module, "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers"));
            member = reinterpret_cast<MemberFn>(GetProcAddress(module, "SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex"));
            if (get && count && member) matchmaking = get();
        } __except (EXCEPTION_EXECUTE_HANDLER) { matchmaking = nullptr; }
    }
    bool Fetch(Snapshot& snapshot) noexcept {
        const auto module = GetModuleHandleW(L"RevenantFix.dll");
        const auto query = module ? reinterpret_cast<Query>(GetProcAddress(module, "EldenNR_ReconnectAbyssTransportV1")) : nullptr;
        if (!query) return false;
        __try { return query(&snapshot) == 1 && snapshot.version == 1 && snapshot.size == sizeof(snapshot); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    // 这次出征的房间（重连回来还是同一个；永夜认重连也用它）；不在出征里、读不到时为 0
    U64 Expedition() noexcept { Snapshot snapshot{}; return Fetch(snapshot) && snapshot.nativeLive ? snapshot.expedition : 0; }
    // Remote members of the lobby that contains self; 0 when unavailable.
    std::size_t Members(U64 self, std::array<U64, MaximumMembers>& out) noexcept {
        Snapshot snapshot{};
        if (!matchmaking || !Fetch(snapshot)) return 0;
        for (const U64 lobby : {snapshot.nativeLive ? snapshot.expedition : 0, snapshot.master, snapshot.expedition}) {
            if (!lobby) continue;
            std::size_t n = 0; bool hasSelf = false;
            __try {
                const int total = count(matchmaking, lobby);
                if (total < 2 || total > static_cast<int>(MaximumMembers)) continue;
                for (int i = 0; i < total; ++i) {
                    const U64 id = member(matchmaking, lobby, i);
                    if (id == self) hasSelf = true;
                    else if (meter_peer::Individual(id) && n < out.size()) out[n++] = id;
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
            if (hasSelf) return n;
        }
        return 0;
    }
};

#include "DmNetworkRuntime.inl"

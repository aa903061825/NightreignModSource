#pragma once
#include <cstdint>
#include <cstring>

namespace eldennr::lan {
inline constexpr std::uint32_t Magic = 0x4A4E4C45;
inline constexpr std::uint32_t Version = 1;
inline constexpr char Compatibility[] = "EldenNR-LAN-RF101-Join-v1";
enum Backend : std::uint32_t { Unknown=0, Esl=1, Steam=2 };
enum JoinState : std::uint32_t { Idle=0, Queued=1, Requested=2, TransportConnected=3, GameConfirmed=4, TimedOut=5, Rejected=6, HallConfirmed=7 };
enum Error : std::uint32_t { None=0, NotReady=1, BackendMismatch=2, Busy=3, StaleIdentity=4, InvalidRequest=5, NativeException=6, TargetChanged=7, AlreadyInExpedition=8, RequestExpired=9, RoomAlreadyOpen=10, NotAtRoundtable=11, HostLobbyUnseen=12, GuardBlocked=13 };
// HostLobbyUnseen: 15 s after a join request the host's lobby owner / nrsc_lobby_type still had not reached this
// PC (no game traffic from the host: its firewall, or the host's game not on this network). It used to read as
// TargetChanged, which sent players to refresh instead of checking the host's side.
// Map ids are area<<24 | block<<16 | ...; Nightreign's Roundtable Hold is m10_00_00_00 (m11_00 is the ending
// version, m11_10 was Elden Ring's). Status.map is the expedition map family and reads -1 in the hall, so the
// caller passes whether the local character stands in m10_00.
inline constexpr std::uint32_t RoundtableMapBlock = 0x0A00;
inline bool RoundtableMap(std::uint32_t map) noexcept {return (map>>16)==RoundtableMapBlock;}
#pragma pack(push, 8)
struct Request {
    std::uint32_t magic=Magic, version=Version, operation=1, bytes=sizeof(Request);
    std::uint64_t requestId=0, master=0, owner=0, expedition=0, expectedSelf=0;
    std::uint32_t backend=0, reserved=0;
    char token[64]{};
};
struct Status {
    std::uint32_t magic=Magic, version=Version, bytes=sizeof(Status), result=0;
    std::uint64_t pid=0, creation=0, tick=0, self=0, master=0, owner=0, expedition=0;
    std::uint64_t rememberedMaster=0, rememberedExpedition=0, requestId=0;
    std::uint64_t targetMaster=0, targetOwner=0, targetExpedition=0, connectedPeer=0;
    std::uint32_t backend=0, expectedBackend=0, ready=0, phase=0, joinState=Idle, map=0xffffffffu;
    std::uint32_t nativeState=0xffffffffu, error=None, scanGeneration=0, reserved=0;
    char compatibility[64]{};
    char runId[32]{};
};
#pragma pack(pop)
static_assert(sizeof(Request)==128);
static_assert(sizeof(Status)==264);
inline bool ValidRequest(const Request& r) noexcept {
    if(r.magic!=Magic || r.version!=Version || r.bytes!=sizeof(Request) || r.reserved!=0) return false;
    if(r.operation==1) return r.requestId==0 && r.master==0 && r.owner==0 && r.expedition==0 && r.expectedSelf==0 && r.backend==0;
    // The launcher can set this before Steam/ESL has a local identity or a room.
    // 6 / 7: my Steam room takes people who are not Steam friends, or no longer (steam_lan_route.hpp).
    if(r.operation>=4 && r.operation<=7) return r.requestId!=0 && !r.master && !r.owner && !r.expedition && !r.expectedSelf && !r.backend;
    // 3 = open my own room, as the round table's Multiplayer -> Invite button does; it names no room.
    if(r.operation==3) return r.requestId!=0 && r.master==0 && r.owner==0 && r.expedition==0 && r.expectedSelf!=0 && (r.backend==Esl || r.backend==Steam);
    return r.operation==2 && r.requestId!=0 && r.master!=0 && r.owner!=0 && r.expectedSelf!=0 && (r.backend==Esl || r.backend==Steam);
}
inline bool SameToken(const char* a,const char* b) noexcept {
    unsigned char different=0; for(unsigned i=0;i<64;++i) different |= static_cast<unsigned char>(a[i]^b[i]); return different==0;
}
inline bool Pending(std::uint32_t state) noexcept {return state==Queued || state==Requested || state==TransportConnected;}
inline void RememberLiveExpedition(Status& s,bool liveDescriptor) noexcept {
    if(liveDescriptor && s.nativeState==2 && s.self && s.master && s.expedition) {
        s.rememberedMaster=s.master;s.rememberedExpedition=s.expedition;
    }
}
inline Error Admission(const Request& r,const Status& s) noexcept {
    if(!ValidRequest(r) || r.operation!=2) return InvalidRequest;
    if(!s.ready || !s.self) return NotReady;
    if(s.backend!=r.backend || s.backend!=s.expectedBackend) return BackendMismatch;
    if(r.expectedSelf!=s.self || r.owner==s.self) return StaleIdentity;
    if(Pending(s.joinState)) return Busy;
    if(s.requestId && r.requestId<=s.requestId) return RequestExpired;
    // Never tear down a live expedition to satisfy a button click.
    if(s.nativeState==2 && s.phase!=2 && s.expedition && s.expedition!=r.expedition) return AlreadyInExpedition;
    return None;
}
// Opening a room: only at the round table, with no room yet and no join in flight. The game's own
// room state (busy while a create is pending) is checked again on the game thread.
inline Error OpenAdmission(const Request& r,const Status& s,bool atRoundtable) noexcept {
    if(!ValidRequest(r) || r.operation!=3) return InvalidRequest;
    if(!s.ready || !s.self) return NotReady;
    if(s.backend!=r.backend || s.backend!=s.expectedBackend) return BackendMismatch;
    if(r.expectedSelf!=s.self) return StaleIdentity;
    if(Pending(s.joinState)) return Busy;
    if(s.master) return RoomAlreadyOpen;
    if(s.expedition) return AlreadyInExpedition;
    if(!atRoundtable) return NotAtRoundtable;
    return None;
}
// An in-game invitation names only the room; this process's own published identity and backend
// fill the rest. Ids use the launcher's tick scale and always move past the last request.
inline Request InGameRequest(const Status& s,std::uint64_t master,std::uint64_t owner,std::uint64_t ticks) noexcept {
    Request r{};r.operation=2;r.master=master;r.owner=owner;r.expedition=0;r.expectedSelf=s.self;r.backend=s.backend;
    r.requestId=ticks>s.requestId?ticks:s.requestId+1;
    return r;
}
// The player accepts an invitation while a request is still open. The launcher asks by itself and each ask stays open
// for up to a minute, so refusing here turned away every accept . Same room: a fresh ask, or one that
// already has the host connected, is this join (Adopt). An older one, or the launcher's for another room, gives way.
enum class Accept { Admit, Adopt, Replace };
inline Accept AcceptOver(const Status& s,bool fromLauncher,std::uint64_t master,std::uint64_t owner,std::uint64_t ticks) noexcept {
    if(!Pending(s.joinState)) return Accept::Admit;
    const bool same=s.targetMaster==master && s.targetOwner==owner;
    const bool fresh=ticks<s.requestId || ticks-s.requestId<10ull*10000000;   // 10 s in 100 ns ticks
    if(same && (s.joinState!=Requested || fresh)) return Accept::Adopt;
    return same || fromLauncher ? Accept::Replace : Accept::Admit;            // Admit: Admission says Busy
}
inline bool Confirmed(const Status& s,bool nativePeerActive,bool liveDescriptor) noexcept {
    return s.targetMaster && s.master==s.targetMaster && s.owner==s.targetOwner && nativePeerActive &&
           liveDescriptor && s.nativeState==2 && s.expedition &&
           (!s.targetExpedition || s.expedition==s.targetExpedition);
}
}

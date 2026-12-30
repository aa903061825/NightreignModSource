#include "core.hpp"
#ifdef ELDENNR_ROOM_CAPTURE_VARIANT
#include "room_capture.hpp"
#endif
#include "lan_party.hpp"
#include "lan_party_protocol.hpp"
#include "lan_join_readiness.hpp"
#include "lan_guest_hall.hpp"
#include "lan_hall_watch.hpp"
#include "nrsc_user_join.hpp"
#include "lan_party_abi.h"
#include "coop_guard.hpp"
#include "steam_lan_route.hpp"
#include <sddl.h>
#include <atomic>

// LAN is a control-plane client of the author's existing join path. No socket,
// game pointer, callback injection, or world-state write is accepted over IPC.
namespace revenantfix::internal {
namespace lanparty {
using namespace eldennr::lan;
SRWLOCK lock=SRWLOCK_INIT;
Status published{};
GuestHall publishedHall=GuestHall::Unknown;
GuestEnter guestEnter{};
GuestHallWatch guestWatch{}; // main thread only
unsigned fixedBackend=0;
Request pending{};
bool hasPending=false;
bool pendingFromGame=false, activeFromGame=false;   // queued by the in-game invitation, not the launcher
std::atomic<bool> stopping{false};
std::atomic<bool> enabled{false};
std::atomic<unsigned> scans{0};
std::atomic<unsigned> started{0};
wchar_t expectedDll[32768]{}, runRoot[32768]{};
char token[65]{};
std::uint64_t requestStarted=0, previousExpedition=0;
unsigned requestScanGeneration=0;
HANDLE stopEvent=nullptr;
Request activeRequest{};
bool userJoinDispatched=false;
Request openRequest{};
bool hasOpen=false;   // operation 3, done on the game thread by the next Tick
std::atomic<bool> atRoundtable{false};   // refreshed by Tick for the pipe's admission
#include "lan_join_runtime.inl"
#include "lan_join_dispatch_runtime.inl"
#include "lan_hall_watch_runtime.inl"

// The game's own 大赐福 → 多人游戏 → 邀请 work (nightreign 1.3.3.0): the button's callable
// 0x9f8b80 → 0x9f4ae0 reads the room singleton and calls 0xdfd0c0, which builds the room settings from it and asks
// the session provider for a lobby. Left out: the click sound, and the invite overlay the menu opens once the room
// is up. The button only acts in room states 0 (none), 2 (last create failed) and 6; the others are busy or in a room.
constexpr std::uintptr_t kRoomSingletonRva=0x3c21fc8, kRoomCreateRva=0xdfd0c0, kRoomButtonRva=0x9f4ae0;
constexpr std::uint8_t kRoomCreateHead[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x81,0xec,0x80,0x06};
constexpr std::uint8_t kRoomButtonHead[]={0x48,0x83,0xec,0x48,0x48,0x8b,0x05,0xdd,0xd4,0x22,0x03};  // mov rax,[singleton]
bool SameCode(std::uintptr_t rva,const std::uint8_t* bytes,std::size_t size) {
    if(!g_game_base)return false;
    __try{return std::memcmp(reinterpret_cast<const void*>(g_game_base+rva),bytes,size)==0;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool OpenSupported() {
    return SameCode(kRoomCreateRva,kRoomCreateHead,sizeof(kRoomCreateHead)) && SameCode(kRoomButtonRva,kRoomButtonHead,sizeof(kRoomButtonHead));
}
// The local character's map (ChrIns +0x38, same id as the map files; read live : 0x0A000000 in the hall).
std::uint32_t LocalCharacterMap() {
    const auto* world=static_cast<const std::uint8_t*>(ReadGameGlobalPtr(kWorldChrManPtrRva));
    const auto* player=world?reinterpret_cast<const std::uint8_t*>(ReadU64(world+0x174e8,0)):nullptr;
    return player?ReadU32(player+0x38,0xffffffffu):0xffffffffu;
}
Error OpenRoomNow(std::uint8_t* before,std::uint8_t* after) {
    *before=*after=0xff;
    if(!OpenSupported())return InvalidRequest;
    auto* room=static_cast<const std::uint8_t*>(ReadGameGlobalPtr(kRoomSingletonRva));
    if(!room)return NotReady;
    *before=ReadU8(room+0x70,0xff);
    if(*before!=0 && *before!=2 && *before!=6)return Busy;
    const auto create=ResolveNative<bool(__fastcall*)(const void*)>(kRoomCreateRva);
    bool asked=false;
    __try{asked=create(room);}__except(EXCEPTION_EXECUTE_HANDLER){return NativeException;}
    *after=ReadU8(room+0x70,0xff);
    return asked?None:NativeException;
}
#ifdef ELDENNR_ROOM_OPEN_TEST
// Test build only: on one PC nothing makes the launcher's ask (it waits for a connected teammate), so this build asks
// by itself once the round table has been loaded with no room for 5 s; at most three tries, 10 s apart.
void TickRoomOpenTest() {
    static std::uint64_t since=0,last=0;static unsigned tries=0;
    if(tries>=3)return;
    static std::uint64_t seen=~0ull;
    const auto now=GetTickCount64();
    const auto map=LocalCharacterMap();
    const bool loaded=LocalCharacterLoaded();
    const auto master=ReadBhrcNrscOwnershipSnapshot().master_lobby;
    const std::uint64_t why=(static_cast<std::uint64_t>(map)<<2)|(loaded?2u:0u)|(master?1u:0u);
    if(why!=seen){seen=why;Log("LAN_PARTY open_test wait map=%08x loaded=%d master=%016llx",map,loaded?1:0,
        static_cast<unsigned long long>(master));}
    const bool idle=RoundtableMap(map) && loaded && !master;
    if(!idle){since=0;return;}
    if(!since)since=now;
    if(now-since<5000 || now-last<10000)return;
    last=now;++tries;
    std::uint8_t before=0xff,after=0xff;
    const Error error=OpenRoomNow(&before,&after);
    Log("LAN_PARTY open_test try=%u result=%u room_state=%u->%u",tries,static_cast<unsigned>(error),before,after);
    if(error==None)tries=3;
}
#endif

bool Env(const wchar_t* name,wchar_t* out,DWORD cap) {
    const DWORD n=GetEnvironmentVariableW(name,out,cap); return n>0 && n<cap;
}
std::uint64_t CreationTime() {
    FILETIME c{},e{},k{},u{}; if(!GetProcessTimes(GetCurrentProcess(),&c,&e,&k,&u)) return 0;
    return (static_cast<std::uint64_t>(c.dwHighDateTime)<<32)|c.dwLowDateTime;
}
unsigned ActualBackend() {
    HMODULE steam=GetModuleHandleW(L"steamclient64.dll"); if(!steam) return Unknown;
    wchar_t path[32768]{}; DWORD n=GetModuleFileNameW(steam,path,_countof(path));
    if(!n || n>=_countof(path) || _wcsicmp(path,expectedDll)!=0) return Unknown;
    return fixedBackend;
}
bool Transfer(HANDLE pipe,void* data,DWORD bytes,bool write) {
    OVERLAPPED ov{};ov.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(!ov.hEvent)return false;
    DWORD done=0; BOOL ok=write?WriteFile(pipe,data,bytes,&done,&ov):ReadFile(pipe,data,bytes,&done,&ov);
    if(!ok && GetLastError()==ERROR_IO_PENDING) {
        HANDLE waits[]={stopEvent,ov.hEvent};
        if(WaitForMultipleObjects(2,waits,FALSE,1500)==WAIT_OBJECT_0+1) ok=GetOverlappedResult(pipe,&ov,&done,FALSE);
        else {CancelIoEx(pipe,&ov);GetOverlappedResult(pipe,&ov,&done,TRUE);ok=FALSE;}
    }
    CloseHandle(ov.hEvent);return ok && done==bytes;
}
PSECURITY_DESCRIPTOR PipeSecurity() {
    HANDLE userToken=nullptr; if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&userToken))return nullptr;
    DWORD bytes=0;GetTokenInformation(userToken,TokenUser,nullptr,0,&bytes);
    auto* info=static_cast<TOKEN_USER*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,bytes));
    LPWSTR sid=nullptr;PSECURITY_DESCRIPTOR sd=nullptr;
    if(info && GetTokenInformation(userToken,TokenUser,info,bytes,&bytes) && ConvertSidToStringSidW(info->User.Sid,&sid)) {
        wchar_t sddl[512]{};swprintf_s(sddl,L"D:P(A;;GA;;;SY)(A;;GA;;;%ls)",sid);
        ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl,SDDL_REVISION_1,&sd,nullptr);
    }
    if(sid)LocalFree(sid);if(info)HeapFree(GetProcessHeap(),0,info);CloseHandle(userToken);return sd;
}
void WriteIdentity() {
    wchar_t path[32768]{}; if(swprintf_s(path,L"%ls\\lan-native.json",runRoot)<0)return;
    char json[320]{};const int n=sprintf_s(json,"{\"schemaVersion\":1,\"pid\":%llu,\"creation\":\"%llu\",\"runId\":\"%.*s\"}\n",
        published.pid,published.creation,32,published.runId);
    HANDLE f=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f!=INVALID_HANDLE_VALUE){DWORD wrote=0;WriteFile(f,json,static_cast<DWORD>(n),&wrote,nullptr);CloseHandle(f);}
}
DWORD WINAPI Serve(void*) {
    PSECURITY_DESCRIPTOR sd=PipeSecurity(); if(!sd){LogWarn("LAN_PARTY disabled: current-user pipe ACL unavailable");return 1;}
    SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};wchar_t name[128]{};
    swprintf_s(name,L"\\\\.\\pipe\\EldenNR.LanParty.v1.%lu",GetCurrentProcessId());
    bool first=true;
    while(!stopping.load()) {
        HANDLE pipe=CreateNamedPipeW(name,PIPE_ACCESS_DUPLEX|FILE_FLAG_OVERLAPPED|FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,sizeof(Status),sizeof(Request),0,&sa);
        if(pipe==INVALID_HANDLE_VALUE){LogWarn("LAN_PARTY pipe unavailable error=%lu",GetLastError());break;}
        if(first){WriteIdentity();first=false;}
        OVERLAPPED ov{};ov.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(!ov.hEvent){CloseHandle(pipe);break;}
        BOOL connected=ConnectNamedPipe(pipe,&ov);DWORD err=connected?ERROR_SUCCESS:GetLastError();
        if(err==ERROR_IO_PENDING){HANDLE waits[]={stopEvent,ov.hEvent};DWORD which=WaitForMultipleObjects(2,waits,FALSE,INFINITE);
            if(which==WAIT_OBJECT_0+1){DWORD n=0;connected=GetOverlappedResult(pipe,&ov,&n,FALSE);}else{CancelIoEx(pipe,&ov);DWORD n=0;GetOverlappedResult(pipe,&ov,&n,TRUE);}}
        else if(err==ERROR_PIPE_CONNECTED)connected=TRUE;
        CloseHandle(ov.hEvent);
        if(connected && !stopping.load()) {
            Request request{};
            if(Transfer(pipe,&request,sizeof(request),false)) {
                Status response{};
                AcquireSRWLockExclusive(&lock);
                response=published;
                if(GetTickCount64()-response.tick>2500)response.ready=0;
                if(!SameToken(request.token,token)) {response=Status{};response.result=StaleIdentity;}
                else if(!ValidRequest(request)) response.result=InvalidRequest;
                else if(request.operation==1)SetGuestReply(response,publishedHall,guestEnter);
                else if(request.operation==4 || request.operation==5) {
                    // No join/open state (including its request id or last error) is consumed here.
                    SetCoopGuardRoom(request.operation==4);
                    response.result=response.error=None;
                }
                else if(request.operation==6 || request.operation==7) {
                    if(fixedBackend!=Steam)response.result=BackendMismatch;
                    else {SetSteamRoomOpen(request.operation==6);response.result=response.error=None;}
                }
                else if(request.operation==2) {
                    if(request.requestId==published.requestId && request.master==published.targetMaster &&
                       request.owner==published.targetOwner && request.expedition==published.targetExpedition) { /* idempotent readback */ }
                    else {
                        const Error error=Admission(request,response);
                        if(error!=None)response.result=error;
                        else {guestEnter={request.expedition?0:request.requestId};
                            publishedHall=GuestHall::Checking;
                            pending=request;hasPending=true;pendingFromGame=false;published.joinState=Queued;published.error=None;
                            published.requestId=request.requestId;published.targetMaster=request.master;published.targetOwner=request.owner;
                            published.targetExpedition=request.expedition;response=published;}
                    }
                }
                else if(request.operation==3) {
                    const Error error=OpenSupported()?OpenAdmission(request,response,atRoundtable.load()):InvalidRequest;
                    if(error!=None)response.result=error;
                    else if(!hasOpen){openRequest=request;hasOpen=true;}
                }
                ReleaseSRWLockExclusive(&lock);
                if(Transfer(pipe,&response,sizeof(response),true)) {
                    // A bounded acknowledgement proves the client drained the response
                    // before DisconnectNamedPipe can discard unread buffered data.
                    unsigned char acknowledgement=0;
                    Transfer(pipe,&acknowledgement,1,false);
                }
            }
        }
        DisconnectNamedPipe(pipe);CloseHandle(pipe);
    }
    LocalFree(sd);return 0;
}
void Tick() {
    static std::uint64_t last=0;
    const auto now=GetTickCount64();if(now-last<500)return;last=now;
    Status state{};Request request{},open{};bool submit=false,opening=false;
    if(!TryAcquireSRWLockExclusive(&lock))return;
    state=published;if(hasPending){request=pending;hasPending=false;submit=true;activeFromGame=pendingFromGame;pendingFromGame=false;}
    const auto enter=guestEnter;
    if(hasOpen){open=openRequest;hasOpen=false;opening=true;}
    ReleaseSRWLockExclusive(&lock);
    state.tick=now;state.backend=ActualBackend();state.scanGeneration=scans.load();
    // LAN emulation need not deliver the same lobby callbacks as Steam.
    // Refresh through the existing guarded migration route on the game thread,
    // before publishing cached NRSC ownership to other launchers.
    auto ownership=ReadBhrcNrscOwnershipSnapshot();
    std::uint64_t backendOwner=0;
    if(state.backend==Esl && state.backend==state.expectedBackend && ownership.master_lobby && ownership.local_steam_id) {
        const bool refreshed=RefreshBhrcMasterLobbyOwnerFromSteam(ownership.master_lobby,"lan_presence_owner_refresh");
        if(refreshed && SnapshotNrscSteamControlState().current_master_lobby_id==ownership.master_lobby &&
           SnapshotNrscSteamControlState().local_steam_id==ownership.local_steam_id)
            backendOwner=SnapshotNrscSteamControlState().owner_steam_id;
        ownership=ReadBhrcNrscOwnershipSnapshot();
    }
    const auto liveSelf=ReadLiveLocalSelf();
    state.self=ownership.local_steam_id ? ownership.local_steam_id : liveSelf;state.master=ownership.master_lobby;state.owner=ownership.owner_steam_id;
    // Guests can receive the backend owner change before NRSC's cached field.
    // Publish the verified owner for this exact A/self, never the departed one.
    if(backendOwner && state.master==SnapshotNrscSteamControlState().current_master_lobby_id &&
       state.self==SnapshotNrscSteamControlState().local_steam_id)state.owner=backendOwner;
    if(state.backend==Esl && state.backend==state.expectedBackend)AnswerJoinAsks(state.self,state.master,state.owner,now);
    state.map=ReadCurrentBhrcMapFamily();
    const bool hall=RoundtableMap(LocalCharacterMap()) && LocalCharacterLoaded();
    atRoundtable.store(hall);
    void* team=ReadGameGlobalPtr(kNetModeManagerPtrRva);
    const auto managerId=team?ReadU32(static_cast<const uint8_t*>(team)+8,0):0;
    const auto registry=ReadBhrcNativeManagerRegistry(team,managerId);
    const auto native=ReadBhrcNativeJoinOwnershipSnapshot(registry.manager);
    const auto descriptor=ReadCommittedNativeExpeditionDescriptor();
    const bool live=team && !registry.read_fault && native.native_state==2 && descriptor.valid &&
        descriptor.lobby_id && native.owned_lobby==descriptor.lobby_id;
    state.expedition=live?native.owned_lobby:0;state.nativeState=native.native_state;
    RememberLiveExpedition(state,live);
    // A native start attempt in progress: lobby B owned, an operation pending, or entering or
    // leaving B. Unreadable counts as busy; the hall watch only acts when sure.
    const bool departing=!team || registry.read_fault || (registry.manager && (native.owned_lobby || native.operation ||
        native.native_state==2 || native.native_state==3));
    const bool hallMember=!live && NativeHallMember(state);
    // Never classify a guest with the host-only phase evaluator.
    if(state.master && state.owner==state.self)state.phase=static_cast<unsigned>(EvaluateBhrcExpeditionHostPhase().phase);
    else state.phase=live?static_cast<unsigned>(BhrcExpeditionHostPhase::RunningExpedition):hallMember?static_cast<unsigned>(BhrcExpeditionHostPhase::WaitingHall):static_cast<unsigned>(BhrcExpeditionHostPhase::NoExpedition);
#ifdef ELDENNR_ROOM_CAPTURE_VARIANT
    ObserveRoomStatus(state);
#endif
    state.reserved=ReadinessFlags({liveSelf,ownership.local_steam_id,LocalCharacterLoaded(),
        g_nrsc_lobby_scan && g_native_main_game_update && IsBhrcOldMemberRouteReady() &&
            CurrentUserJoinRoute().callback && CurrentUserJoinRoute().self==liveSelf,
        state.backend && state.backend==state.expectedBackend,
        !Pending(state.joinState) && IsBhrcExpeditionProbePendingStage(SnapshotBhrcExpeditionProbe().stage)});
    state.ready=state.reserved==0;
    if(opening && !submit) {
        std::uint8_t before=0xff,after=0xff;
        Error error=OpenAdmission(open,state,hall);
        if(error==None)error=OpenRoomNow(&before,&after);
        Log("LAN_PARTY open request=%llu result=%u room_state=%u->%u map=%08x",
            static_cast<unsigned long long>(open.requestId),static_cast<unsigned>(error),before,after,LocalCharacterMap());
    }
    if(submit) {
        Status check=state;check.joinState=Idle;check.requestId=0;
        auto guard=Admission(request,check);
        if(guard==None && CoopGuardRefusesJoin(request.master,activeFromGame?"in_game_invite":"launcher"))guard=GuardBlocked;
        state.requestId=request.requestId;state.targetMaster=request.master;state.targetOwner=request.owner;state.targetExpedition=request.expedition;
        if(guard!=None){state.joinState=Rejected;state.error=guard;}
        else {
            requestStarted=now;requestScanGeneration=state.scanGeneration;previousExpedition=state.expedition;
            activeRequest=request;userJoinDispatched=false;
            lobbyRefreshAttempts=lobbyRefreshAccepted=lobbyMissingSeen=0;
            state.joinState=Requested;state.error=None;
            Log("LAN_PARTY join request=%llu source=%s master=%016llx owner=%016llx backend=%u",state.requestId,
                activeFromGame?"in_game_invite":"launcher",
                static_cast<unsigned long long>(request.master),static_cast<unsigned long long>(request.owner),state.backend);
        }
    }
    if(Pending(state.joinState) && state.joinState!=Queued && !userJoinDispatched) {
        lobbyDataMissing=0;
        const unsigned result=RequestOriginalUserJoin(activeRequest);
        if(result==1)userJoinDispatched=true;
        else if(result>=2 || now-requestStarted>15000) {
            state.joinState=Rejected;
            state.error=result==3?NativeException:result==0?HostLobbyUnseen:TargetChanged;
            if(result==0)Log("LAN_PARTY host_lobby_unseen request=%llu master=%016llx owner=%016llx missing=%u refresh=%u accepted=%u seenMask=%x elapsedMs=%llu",
                static_cast<unsigned long long>(state.requestId),static_cast<unsigned long long>(activeRequest.master),
                static_cast<unsigned long long>(activeRequest.owner),lobbyDataMissing,
                lobbyRefreshAttempts,lobbyRefreshAccepted,lobbyMissingSeen,now-requestStarted);
        }
    }
    if(Pending(state.joinState) && state.joinState!=Queued && userJoinDispatched) {
        FollowOwnIntent(now);
        const bool peer=state.targetOwner && IsNrscPeerActive(state.targetOwner);
        if(state.master==state.targetMaster && state.owner==state.targetOwner && peer) {
            state.joinState=TransportConnected;state.connectedPeer=state.targetOwner;
            bool nativePeer=false;
            const bool verifiedPeer=TryReadNrscNativePeerActive(state.targetOwner,&nativePeer) && nativePeer;
            if(ConfirmedHall(state,hallMember,verifiedPeer,state.scanGeneration>requestScanGeneration))state.joinState=HallConfirmed;
            else if(state.scanGeneration>requestScanGeneration && (state.targetExpedition || state.expedition!=previousExpedition) && Confirmed(state,peer,live))state.joinState=GameConfirmed;
        }
        if(state.joinState!=GameConfirmed && state.joinState!=HallConfirmed && now-requestStarted>60000){
            state.joinState=TimedOut;state.error=RequestExpired;
            WithdrawOwnIntent("timed_out"); // a late lobby-data update must not start a join nobody waits for
        }
        else if(state.joinState==GameConfirmed || state.joinState==HallConfirmed)ownIntent={};
    }
    GuestHall guest=GuestHall::Unknown;
    if(!activeFromGame && enter.request==state.requestId && GuestHallTarget(state)) {
        // A itself can be owned by the native manager. A different lobby,
        // an operation, an unreadable manager or a load is not a settled hall.
        const bool moving=!hall || !team || registry.read_fault || native.operation ||
            (native.owned_lobby && native.owned_lobby!=state.master) ||
            native.native_state==3 || (native.native_state==2 && !native.owned_lobby) ||
            SnapshotNrscSteamControlState().expedition_lobby_id;
        auto sight=GuestHall::Checking;
        if(!moving && state.ready && !guestWatch.confirmed && !enter.stopped &&
           state.joinState!=Rejected && now-requestStarted<=90000)
            sight=hallMember?GuestHall::Present:ReadGuestHall(state,enter);
        guest=guestWatch.Observe(state,sight,now);
    } else guestWatch={};
    WatchHallGhosts(state,hall,live,departing,now);
    if(askPublished && !Pending(state.joinState)) {askPublished=false;PublishJoinAsk(nullptr);}
    if(TryAcquireSRWLockExclusive(&lock)) {
        // A new request may have arrived during the game-side reads. Preserve
        // its queued identity rather than overwriting it with an old snapshot.
        if(hasPending){state.requestId=published.requestId;state.targetMaster=published.targetMaster;state.targetOwner=published.targetOwner;
            state.targetExpedition=published.targetExpedition;state.joinState=Queued;state.error=None;guest=publishedHall;}
        else if(guestEnter.request==state.requestId && GuestRequest(state)) {
            if(guest==GuestHall::Stopped)guestEnter.stopped=true;
            if(guestEnter.stopped)guest=GuestHall::Stopped;
            else if(guest==GuestHall::Dropped && !guestEnter.Refused(state))guest=GuestHall::Checking;
        }
        const auto old=published.joinState;
        const bool changed=publishedHall!=guest;
        published=state;publishedHall=guest;ReleaseSRWLockExclusive(&lock);
        if(changed)Log("LAN_PARTY guest_hall request=%llu lobby=%016llx view=%u enter=%u",state.requestId,state.master,
            static_cast<unsigned>(guest),enter.request==state.requestId?enter.response:0u);
        if(old!=state.joinState)Log("LAN_PARTY result request=%llu state=%u error=%u gameplayConfirmed=%d",state.requestId,state.joinState,state.error,(state.joinState==GameConfirmed || state.joinState==HallConfirmed)?1:0);
    }
}
// .NET DateTime.UtcNow.Ticks, the launcher's request ids: either side's next request stays newer.
std::uint64_t RequestTicks() noexcept {
    FILETIME ft{};GetSystemTimeAsFileTime(&ft);
    return ((static_cast<std::uint64_t>(ft.dwHighDateTime)<<32)|ft.dwLowDateTime)+504911232000000000ull;
}
std::uint32_t StatusFromGame(eldennr::lan_abi::StatusV1* out) noexcept {
    if(!out || out->version!=1 || out->size!=sizeof(*out))return 0;
    const std::uint32_t version=out->version,size=out->size;
    *out={};out->version=version;out->size=size;
    if(!enabled.load())return 0;
    AcquireSRWLockShared(&lock);const Status s=published;ReleaseSRWLockShared(&lock);
    out->enabled=1;out->ready=s.ready && GetTickCount64()-s.tick<=2500;out->readiness=s.reserved;out->backend=s.backend;
    out->joinState=s.joinState;out->error=s.error;out->phase=s.phase;out->nativeState=s.nativeState;
    out->self=s.self;out->master=s.master;out->owner=s.owner;out->expedition=s.expedition;
    out->requestId=s.requestId;out->targetMaster=s.targetMaster;out->targetOwner=s.targetOwner;
    return 1;
}
// The player pressed accept on an in-game invitation. The same admission as a launcher request;
// this process supplies its own identity and backend, the invitation only names the room.
std::uint32_t JoinFromGame(std::uint64_t master,std::uint64_t owner,std::uint64_t* requestId) noexcept {
    if(requestId)*requestId=0;
    if(!enabled.load())return NotReady;
    if(CoopGuardRefusesJoin(master,"in_game_invite"))return GuardBlocked;
    Error error=None;Request request{};
    AcquireSRWLockExclusive(&lock);
    Status check=published;
    if(GetTickCount64()-check.tick>2500)check.ready=0;
    const auto ticks=RequestTicks();
    // Only in a real-Steam room (steam_lan_route.hpp); on the emulator an open request is still answered Busy.
    const Accept over=SteamRoomActive()?AcceptOver(check,!(hasPending?pendingFromGame:activeFromGame),master,owner,ticks):Accept::Admit;
    if(over==Accept::Adopt && check.ready) {
        ReleaseSRWLockExclusive(&lock);
        if(requestId)*requestId=check.requestId;
        Log("LAN_PARTY in_game_join request=%llu master=%016llx owner=%016llx admission=0 adopted=1 state=%u",
            static_cast<unsigned long long>(check.requestId),static_cast<unsigned long long>(master),
            static_cast<unsigned long long>(owner),check.joinState);
        return None;
    }
    request=InGameRequest(check,master,owner,ticks);
    if(over==Accept::Replace)check.joinState=Idle;
    else if(hasPending)error=Busy;
    if(error==None)error=Admission(request,check);
    if(error==None) {
        guestEnter={};publishedHall=GuestHall::Unknown;
        pending=request;hasPending=true;pendingFromGame=true;published.joinState=Queued;published.error=None;
        published.requestId=request.requestId;published.targetMaster=master;published.targetOwner=owner;published.targetExpedition=0;
    }
    ReleaseSRWLockExclusive(&lock);
    if(requestId && error==None)*requestId=request.requestId;
    Log("LAN_PARTY in_game_join request=%llu master=%016llx owner=%016llx admission=%u replaced=%d",
        static_cast<unsigned long long>(request.requestId),static_cast<unsigned long long>(master),static_cast<unsigned long long>(owner),error,
        over==Accept::Replace?1:0);
    return error;
}
}
void StartLanParty() {
    using namespace lanparty;
    if(started.exchange(1))return;
    wchar_t wideToken[65]{},runId[33]{},mode[16]{};
    if(!Env(L"ELDENNR_LAN_TOKEN",wideToken,65) || wcslen(wideToken)!=64 ||
       !Env(L"ELDENNR_LAN_RUN_ID",runId,33) || wcslen(runId)!=32 ||
       !Env(L"ELDENNR_LAN_RUN_ROOT",runRoot,_countof(runRoot)) ||
       !Env(L"ELDENNR_LAN_BACKEND_DLL",expectedDll,_countof(expectedDll)) || !Env(L"ELDENNR_LAN_MODE",mode,_countof(mode)))return;
    for(unsigned i=0;i<64;++i){if(!iswxdigit(wideToken[i]))return;token[i]=static_cast<char>(wideToken[i]);}
    for(unsigned i=0;i<32;++i){if(!iswxdigit(runId[i]))return;published.runId[i]=static_cast<char>(runId[i]);}
    published.expectedBackend=wcscmp(mode,L"esl")==0?eldennr::lan::Esl:wcscmp(mode,L"steam")==0?eldennr::lan::Steam:eldennr::lan::Unknown;
    if(!published.expectedBackend)return;
    fixedBackend=published.expectedBackend;
    published.pid=GetCurrentProcessId();published.creation=CreationTime();published.tick=GetTickCount64();
    strcpy_s(published.compatibility,eldennr::lan::Compatibility);
    PersistedReconnectIdentity remembered{};
    if(LoadPersistedReconnectIdentity(&remembered)){published.rememberedMaster=remembered.master_lobby_id;published.rememberedExpedition=remembered.lobby_id;}
    stopEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(!stopEvent)return;
    enabled.store(true);HANDLE worker=CreateThread(nullptr,0,Serve,nullptr,0,nullptr);
    if(worker)CloseHandle(worker);else enabled.store(false);
#ifdef ELDENNR_ROOM_CAPTURE_VARIANT
    if(worker)StartRoomCapture();
#endif
}
void StopLanParty(){
#ifdef ELDENNR_ROOM_CAPTURE_VARIANT
    StopRoomCapture();
#endif
lanparty::enabled.store(false);lanparty::stopping.store(true);if(lanparty::stopEvent)SetEvent(lanparty::stopEvent);}
void ObserveLanPartyLobbyScan(){lanparty::scans.fetch_add(1);}
void ObserveLanPartyLobbyEnter(std::uint64_t lobby,unsigned response) {
    if(!lanparty::enabled.load())return;
    AcquireSRWLockExclusive(&lanparty::lock);
    lanparty::guestEnter.Record(lanparty::published,lobby,response);
    ReleaseSRWLockExclusive(&lanparty::lock);
}
void ObserveLanPartyMember(std::uint64_t lobby,std::uint64_t member,unsigned event) {
    if(!lanparty::enabled.load())return;
    AcquireSRWLockExclusive(&lanparty::lock);
    lanparty::guestEnter.Member(lanparty::published,lobby,member,event);
    ReleaseSRWLockExclusive(&lanparty::lock);
}
bool IsLanPartyEslBackend(){return lanparty::fixedBackend==eldennr::lan::Esl;}
void TickLanPartyMainThread(){
#ifdef ELDENNR_ROOM_OPEN_TEST
    __try{lanparty::TickRoomOpenTest();}__except(EXCEPTION_EXECUTE_HANDLER){LogWarn("LAN_PARTY open_test guarded error");}
#endif
    if(!lanparty::enabled.load())return;
    __try{lanparty::Tick();}__except(EXCEPTION_EXECUTE_HANDLER){lanparty::enabled.store(false);LogWarn("LAN_PARTY disabled after guarded snapshot error; original game flow unchanged");}
}
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_LanPartyStatusV1(eldennr::lan_abi::StatusV1* out) {
    __try {return revenantfix::internal::lanparty::StatusFromGame(out);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_LanPartyJoinV1(std::uint64_t master,std::uint64_t owner,std::uint64_t* requestId) {
    __try {return revenantfix::internal::lanparty::JoinFromGame(master,owner,requestId);}
    __except(EXCEPTION_EXECUTE_HANDLER){return eldennr::lan::NativeException;}
}

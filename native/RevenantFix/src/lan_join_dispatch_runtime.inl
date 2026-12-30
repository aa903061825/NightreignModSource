// Local button intent only. No peer-supplied pointers, callback bytes or success
// events enter this route. The only game-state write is taking back an intent
// this module caused, in the state nrsc's own failure path leaves. A peer's join
// ask can only make the host send the emulator's lobby invite for its own room.
UserJoinRoute CurrentUserJoinRoute() noexcept {
    const auto base=reinterpret_cast<std::uint64_t>(GetModuleHandleW(L"nrsc.dll"));
    return ResolveUserJoinRoute(base,[](std::uint64_t address,unsigned bytes)->std::uint64_t {
        if(bytes==1)return ReadU8(reinterpret_cast<const void*>(address),0);
        if(bytes==4)return ReadU32(reinterpret_cast<const void*>(address),0);
        return ReadU64(reinterpret_cast<const void*>(address),0);
    });
}
// Without the lobby-data request after the 333 entry the intent bit stayed set and
// every later request was refused (60 s timeouts, then error 6 on each
// retry); see IntentBit in nrsc_user_join.hpp.
GameJoinRoute CurrentGameJoinRoute() noexcept {
    return ResolveGameJoinRoute(g_game_base,[](std::uint64_t address,unsigned bytes)->std::uint64_t {
        if(bytes==1)return ReadU8(reinterpret_cast<const void*>(address),0);
        if(bytes==4)return ReadU32(reinterpret_cast<const void*>(address),0);
        return ReadU64(reinterpret_cast<const void*>(address),0);
    });
}
struct OwnIntent { UserJoinIntent intent{}; std::uint64_t started=0,asked=0; bool seen=false,checked=false,quiet=false; };
OwnIntent ownIntent{};
bool askPublished=false;
// Why the last RequestOriginalUserJoin returned 0: bit0 = no lobby owner, bit1 = no nrsc_lobby_type.
unsigned lobbyDataMissing=0;
unsigned lobbyRefreshAttempts=0, lobbyRefreshAccepted=0, lobbyMissingSeen=0;
InviteMemo invited[16]{};
std::uint64_t ReadGameU64(std::uint64_t address,unsigned) {
    std::uint64_t value=0;return TryReadU64(reinterpret_cast<const void*>(address),&value)?value:0;
}
// The emulator's flat Steam API, through the game's own steam_api64.dll.
struct SteamFlat {
    void*(*friends)()=nullptr;
    void*(*matchmaking)()=nullptr;
    int(*friendCount)(void*,int)=nullptr;
    std::uint64_t(*friendAt)(void*,int,int)=nullptr;
    const char*(*presence)(void*,std::uint64_t,const char*)=nullptr;
    bool(*setPresence)(void*,const char*,const char*)=nullptr;
    bool(*invite)(void*,std::uint64_t,std::uint64_t)=nullptr;
    bool(*refresh)(void*,std::uint64_t)=nullptr;
    int(*memberLimit)(void*,std::uint64_t)=nullptr;
    int(*memberCount)(void*,std::uint64_t)=nullptr;
    std::uint64_t(*memberAt)(void*,std::uint64_t,int)=nullptr;
    const char*(*memberData)(void*,std::uint64_t,std::uint64_t,const char*)=nullptr;
};
SteamFlat BindSteamFlat() noexcept {
    SteamFlat s{};
    HMODULE api=GetModuleHandleW(L"steam_api64.dll");
    if(!api)return s;
    const auto at=[api](const char* name){return GetProcAddress(api,name);};
    s.friends=reinterpret_cast<decltype(s.friends)>(at("SteamAPI_SteamFriends_v017"));
    s.matchmaking=reinterpret_cast<decltype(s.matchmaking)>(at("SteamAPI_SteamMatchmaking_v009"));
    s.friendCount=reinterpret_cast<decltype(s.friendCount)>(at("SteamAPI_ISteamFriends_GetFriendCount"));
    s.friendAt=reinterpret_cast<decltype(s.friendAt)>(at("SteamAPI_ISteamFriends_GetFriendByIndex"));
    s.presence=reinterpret_cast<decltype(s.presence)>(at("SteamAPI_ISteamFriends_GetFriendRichPresence"));
    s.setPresence=reinterpret_cast<decltype(s.setPresence)>(at("SteamAPI_ISteamFriends_SetRichPresence"));
    s.invite=reinterpret_cast<decltype(s.invite)>(at("SteamAPI_ISteamMatchmaking_InviteUserToLobby"));
    s.refresh=reinterpret_cast<decltype(s.refresh)>(at("SteamAPI_ISteamMatchmaking_RequestLobbyData"));
    s.memberLimit=reinterpret_cast<decltype(s.memberLimit)>(at("SteamAPI_ISteamMatchmaking_GetLobbyMemberLimit"));
    s.memberCount=reinterpret_cast<decltype(s.memberCount)>(at("SteamAPI_ISteamMatchmaking_GetNumLobbyMembers"));
    s.memberAt=reinterpret_cast<decltype(s.memberAt)>(at("SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex"));
    s.memberData=reinterpret_cast<decltype(s.memberData)>(at("SteamAPI_ISteamMatchmaking_GetLobbyMemberData"));
    return s;
}
bool RequestBackendLobbyData(std::uint64_t lobby) noexcept {
    const auto s=BindSteamFlat();
    if(!s.matchmaking || !s.refresh || !lobby)return false;
    __try {void* matchmaking=s.matchmaking();return matchmaking && s.refresh(matchmaking,lobby);}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
// Joiner: the ask stays in rich presence until the request ends; nullptr clears it.
bool PublishJoinAsk(const JoinAsk* ask) noexcept {
    char text[64]="";
    if(ask && !FormatJoinAsk(*ask,text,sizeof text))return false;
    const auto s=BindSteamFlat();
    if(!s.friends || !s.setPresence)return false;
    __try {void* friends=s.friends();return friends && s.setPresence(friends,JoinAskKey,text);}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
// Host: once a second, answer asks for this player's own master lobby with the
// emulator's lobby invite. Nothing else is done for a peer.
void AnswerJoinAsks(std::uint64_t self,std::uint64_t master,std::uint64_t owner,std::uint64_t now) noexcept {
    static std::uint64_t last=0;
    if(now-last<1000)return;
    last=now;
    if(!self || !master || owner!=self)return;
    const auto s=BindSteamFlat();
    if(!s.friends || !s.matchmaking || !s.friendCount || !s.friendAt || !s.presence || !s.invite)return;
    __try {
        void* friends=s.friends();void* matchmaking=s.matchmaking();
        if(!friends || !matchmaking)return;
        const int count=s.friendCount(friends,4);   // k_EFriendFlagImmediate: the emulator lists LAN players here
        for(int i=0;i<count && i<64;++i) {
            const std::uint64_t asker=s.friendAt(friends,i,4);
            JoinAsk ask{};
            if(!ParseJoinAsk(s.presence(friends,asker,JoinAskKey),&ask) ||
               !HostShouldInvite(ask,asker,self,master,owner) || !RememberInvite(invited,asker,ask.request))continue;
            const bool sent=s.invite(matchmaking,master,asker);
            Log("LAN_PARTY host_invite asker=%016llx lobby=%016llx request=%llu sent=%d",
                static_cast<unsigned long long>(asker),static_cast<unsigned long long>(master),
                static_cast<unsigned long long>(ask.request),sent?1:0);
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
}
bool WithdrawOwnIntent(const char* reason) noexcept {
    const auto own=ownIntent.intent;
    ownIntent={};
    const bool withdrawn=WithdrawOwnUserJoinIntent(CurrentUserJoinRoute().state,own,ReadGameU64,
        [](std::uint64_t address,std::uint64_t value){return WriteU64(reinterpret_cast<void*>(address),value);});
    if(withdrawn)Log("LAN_PARTY user_join_withdrawn reason=%s lobby=%016llx",reason,static_cast<unsigned long long>(own.lobby));
    return withdrawn;
}
// While a request waits. The 333 reaching nrsc shows as its intent slot naming our
// room (user_join_queued). If nrsc has not checked the room 3 s later, ask for the
// lobby data again every 3 s; once it has, log what the check left (slot kept =
// accepted, -7999/-7998 at +0x140 = wrong lobby type/version).
void FollowOwnIntent(std::uint64_t now) noexcept {
    if(!ownIntent.intent.lobby || ownIntent.checked)return;
    const auto state=CurrentUserJoinRoute().state;
    if(!state)return;
    const auto queued=ReadQueuedIntent(state,ReadGameU64);
    const auto lobby=static_cast<unsigned long long>(ownIntent.intent.lobby);
    if(IsOwnQueuedIntent(queued,ownIntent.intent)) {
        if(!ownIntent.seen) {
            ownIntent.seen=true;ownIntent.asked=now;
            Log("LAN_PARTY user_join_queued lobby=%016llx ms=%llu",lobby,static_cast<unsigned long long>(now-ownIntent.started));
            return;
        }
        if(now-ownIntent.asked<3000)return;
        ownIntent.asked=now;
        Log("LAN_PARTY user_join_wait lobby=%016llx lobbyData=%d",lobby,RequestBackendLobbyData(ownIntent.intent.lobby)?1:0);
        return;
    }
    if(!ownIntent.seen && queued.lobby!=ownIntent.intent.lobby) {
        if(!ownIntent.quiet && now-ownIntent.started>10000) {
            ownIntent.quiet=true;
            Log("LAN_PARTY user_join_no_invite lobby=%016llx ms=%llu",lobby,static_cast<unsigned long long>(now-ownIntent.started));
        }
        return;
    }
    ownIntent.checked=true;
    Log("LAN_PARTY user_join_checked lobby=%016llx kept=%d nrscError=%lld ms=%llu",lobby,
        queued.lobby==ownIntent.intent.lobby?1:0,static_cast<long long>(ReadGameU64(state+0x140,8)),
        static_cast<unsigned long long>(now-ownIntent.started));
}
// 0 waits for real backend metadata, 1 asked (LAN: the host for its invite; Steam:
// the original 333 entry), 2 rejects a changed target, 3 rejects an
// unavailable/mismatched local route.
unsigned RequestOriginalUserJoin(const Request& request) noexcept {
    auto route=CurrentUserJoinRoute();
    if(route.callback && (route.flags&0x10) && WithdrawOwnIntent("superseded"))route=CurrentUserJoinRoute();
    if(!route.callback || route.self!=request.expectedSelf || (route.flags&0x10))return 3;
    HMODULE api=GetModuleHandleW(L"steam_api64.dll");
    using InterfaceFn=void*(*)();
    using OwnerFn=std::uint64_t(*)(void*,std::uint64_t);
    using DataFn=const char*(*)(void*,std::uint64_t,const char*);
    using RefreshFn=bool(*)(void*,std::uint64_t);
    const auto getMatch=reinterpret_cast<InterfaceFn>(GetProcAddress(api,"SteamAPI_SteamMatchmaking_v009"));
    const auto getOwner=reinterpret_cast<OwnerFn>(GetProcAddress(api,"SteamAPI_ISteamMatchmaking_GetLobbyOwner"));
    const auto getData=reinterpret_cast<DataFn>(GetProcAddress(api,"SteamAPI_ISteamMatchmaking_GetLobbyData"));
    const auto refresh=reinterpret_cast<RefreshFn>(GetProcAddress(api,"SteamAPI_ISteamMatchmaking_RequestLobbyData"));
    if(!getMatch || !getOwner || !getData || !refresh)return 3;
    __try {
        void* matchmaking=getMatch();if(!matchmaking)return 3;
        auto owner=getOwner(matchmaking,request.master);
        const auto type=getData(matchmaking,request.master,"nrsc_lobby_type");
        // Real Steam names a lobby's owner only to its members. The host's launcher sent this one: signed with the room key on
        // a LAN, through the lobby server (which tells only the room's people) for a Steam room.
        if(!owner && fixedBackend==Steam && SteamRoomActive() && type && *type)owner=request.owner;
        if(!owner || !type || !*type) {
            lobbyDataMissing=(owner?0u:1u)|(type && *type?0u:2u);
            ++lobbyRefreshAttempts;
            lobbyMissingSeen|=1u<<lobbyDataMissing;
            if(refresh(matchmaking,request.master))++lobbyRefreshAccepted;
            return 0;
        }
        const bool master=strcmp(type,"nrsc_ynx3_seamless_master_lobby")==0;
        if(owner!=request.owner || !master)return 2;
        // Re-resolve immediately after the external metadata query.
        const auto current=CurrentUserJoinRoute();
        if(current.callback!=route.callback || current.state!=route.state ||
           current.self!=route.self)return 3;
        const UserJoinIntent intent{request.master,request.owner};
        const auto now=GetTickCount64();
        if(fixedBackend==Esl) {
            if(!ValidUserJoinIntent(current,intent,ReadLiveLocalSelf(),owner,master))return 3;
            const JoinAsk ask{request.master,request.owner,request.requestId};
            if(!PublishJoinAsk(&ask))return 3;
            askPublished=true;
            ownIntent={intent,now,now,false,false,false};
            Log("LAN_PARTY user_join request=%llu route=host_invite asked=1 gameplayConfirmed=0",request.requestId);
            return 1;
        }
        // Steam gives a 333 to every registered handler; so does this. Without the game's nobody joins, so ask neither.
        const auto game=CurrentGameJoinRoute();
        if(game.missing) {
            Log("LAN_PARTY user_join_no_game_route request=%llu check=%u",request.requestId,game.missing);
            return 3;
        }
        const auto call=[](std::uint64_t entry,std::uint64_t callback,const UserJoinIntent* value) {
            using Handler=void(__fastcall*)(void*,const UserJoinIntent*);
            reinterpret_cast<Handler>(entry)(reinterpret_cast<void*>(callback),value);
        };
        if(!DispatchUserJoinIntent(current,intent,ReadLiveLocalSelf(),owner,master,call))return 3;
        call(game.entry,game.callback,&intent);
        const bool queued=(ReadU64(reinterpret_cast<const void*>(current.state),0)&0x10) &&
            ReadU64(reinterpret_cast<const void*>(current.state+0x130),0)==intent.lobby &&
            ReadU64(reinterpret_cast<const void*>(current.state+0x138),0)==intent.friendId;
        ownIntent={intent,now,now,queued,false,false};
        const bool asked=refresh(matchmaking,intent.lobby);
        Log("LAN_PARTY user_join request=%llu originalCallback=333 game=1 queued=%d lobbyData=%d gameplayConfirmed=0",
            request.requestId,queued?1:0,asked?1:0);
        // The NRSC loop may already have consumed the request bit. Returning
        // from the exact original handler proves dispatch, never game success.
        return 1;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return 3;}
}

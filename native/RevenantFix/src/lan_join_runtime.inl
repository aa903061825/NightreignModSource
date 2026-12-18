// Included inside revenantfix::internal::lanparty. All reads/calls run on the
// existing game-thread tick; no callback injection or game-state writes.
std::uint64_t ReadLiveLocalSelf() noexcept {
    HMODULE api=GetModuleHandleW(L"steam_api64.dll");
    if(!api)return 0;
    using InterfaceFn=void*(*)();
    using IdFn=std::uint64_t(*)(void*);
    using LoggedOnFn=bool(*)(void*);
    const auto getId=reinterpret_cast<IdFn>(GetProcAddress(api,"SteamAPI_ISteamUser_GetSteamID"));
    const auto loggedOn=reinterpret_cast<LoggedOnFn>(GetProcAddress(api,"SteamAPI_ISteamUser_BLoggedOn"));
    if(!getId || !loggedOn)return 0;
    for(const char* name : {"SteamAPI_SteamUser_v023","SteamAPI_SteamUser_v022","SteamAPI_SteamUser_v021"}) {
        const auto getUser=reinterpret_cast<InterfaceFn>(GetProcAddress(api,name));
        if(!getUser)continue;
        __try {
            void* user=getUser();
            if(user && loggedOn(user))return getId(user);
        } __except(EXCEPTION_EXECUTE_HANDLER) {return 0;}
    }
    return 0;
}
bool LocalCharacterLoaded() noexcept {
    const auto* world=static_cast<const uint8_t*>(ReadGameGlobalPtr(kWorldChrManPtrRva));
    const auto* data=static_cast<const uint8_t*>(GetPlayerGameDataManager());
    return world && data && ReadU64(world+0x174e8,0) && ReadU64(data+8,0);
}
bool NativeHallMember(const Status& state) {
    if(!state.self || !state.master || !state.owner || state.owner==state.self ||
       state.expedition || !LocalCharacterLoaded())return false;
    bool active=false;
    if(!TryReadNrscNativePeerActive(state.owner,&active) || !active)return false;
    const auto* record=FindSessionRecordByKey(ReadGameGlobalPtr(kNetModeManagerPtrRva),state.owner);
    if(!record)return false;
    const auto identity=BuildBhrcPlayerIdentitySnapshot(state.owner,0,record,-1,-1,0);
    constexpr auto evidence=kBhrcIdentityEvidenceNativeLiveRecord |
        kBhrcIdentityEvidenceWorldChr | kBhrcIdentityEvidencePartyMember;
    constexpr auto valid=kBhrcIdentityValidRecordKey | kBhrcIdentityValidPartyMemberHandle |
        kBhrcIdentityValidPartyMemberSlot;
    const auto after=ReadBhrcNrscOwnershipSnapshot();
    return (identity.evidence_mask&evidence)==evidence && (identity.valid_mask&valid)==valid &&
        identity.steam_id==state.owner && identity.record_key==state.owner &&
        identity.party_member_slot>=0 && identity.party_member_slot<kObservedPartyMemberSlots &&
        identity.party_member_handle && identity.master_lobby_id==state.master &&
        identity.owner_steam_id==state.owner && after.local_steam_id==state.self &&
        after.master_lobby==state.master && after.owner_steam_id==state.owner;
}

// Included inside revenantfix::internal::lanparty, after lan_join_dispatch_runtime.inl.
// Shared hall readings. Only the host acts here, sending the emulator's lobby
// invite for my own room, the same call AnswerJoinAsks makes.
HallGhostWatch hallGhosts{};
bool hallGhostTrustLogged=false;
constexpr unsigned kHallActorRows=8;
// My lobby A's members other than me, with the character name each one claims (length 0 = none).
// False when the list can't be read.
bool ReadHallMembers(const SteamFlat& s,std::uint64_t lobby,std::uint64_t self,std::uint64_t* ids,HallName* claims,
                     unsigned capacity,unsigned* count,GuestRoster* guest=nullptr) noexcept {
    *count=0;
    if(guest)*guest=GuestRoster::Unreadable;
    if(!s.matchmaking || !s.memberCount || !s.memberAt || !lobby)return false;
    __try {
        void* matchmaking=s.matchmaking();
        if(!matchmaking)return false;
        const int total=s.memberCount(matchmaking,lobby);
        if(guest && total==0 && s.memberCount(matchmaking,lobby)==0)*guest=GuestRoster::Empty;
        if(total<=0 || total>250)return false;
        if(guest && static_cast<unsigned>(total)>capacity)return false;
        bool hasSelf=false;
        for(int i=0;i<total && *count<capacity;++i) {
            const std::uint64_t id=s.memberAt(matchmaking,lobby,i);
            if(guest) {
                if(!id || (id==self && hasSelf))return false;
                if(id==self)hasSelf=true;
                for(unsigned j=0;j<*count;++j)if(ids[j]==id)return false;
            }
            if(!id || id==self)continue;
            ids[*count]=id;
            if(!s.memberData || !DecodeHallName(s.memberData(matchmaking,lobby,id,kHallNameKey),claims[*count]))claims[*count]={};
            ++*count;
        }
        if(guest) {
            if(s.memberCount(matchmaking,lobby)!=total)return false;
            const int limit=s.memberLimit?s.memberLimit(matchmaking,lobby):0;
            *guest=hasSelf?GuestRoster::Inside:(limit>0 && total>=limit)?GuestRoster::Full:GuestRoster::Outside;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {*count=0;return false;}
    return true;
}
bool CopyHallName(const std::uint8_t* source,HallName& out) noexcept {
    out={};
    wchar_t raw[16]{};
    __try {std::memcpy(raw,source,sizeof raw);}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
    unsigned n=0;
    for(;n<16 && raw[n];++n)if(raw[n]<32)return false;
    if(!n)return false;
    for(unsigned i=0;i<n;++i)out.text[i]=raw[i];
    out.length=n;
    return true;
}
// The other players' characters in my world, by name (PlayerGameData+0x9C), from two readings; a
// character counts once. 1) the remote PlayerGameData slots: counts only when the world finds the
// character by that PlayerGameData and it points back at the same one (ChrIns+0x5A0). 2) the world's
// player ChrSet, the reading the wardrobe and emote wheel use (ReadPlayerChrSet; the first alone
// missed two of four teammates in a 6-player hall, ). An unreadable name is kept as length 0, so
// it makes a missing claim unknown rather than missing.
unsigned ReadHallActors(HallName* names,unsigned capacity,unsigned* fromSlots,unsigned* fromSet,bool* readable=nullptr) {
    if(readable)*readable=false;
    *fromSlots=*fromSet=0;
    const auto* world=static_cast<const std::uint8_t*>(ReadGameGlobalPtr(kWorldChrManPtrRva));
    const std::uint64_t local=ReadU64(world?world+0x174e8:nullptr,0);
    std::uint64_t chrs[kHallActorRows]{};
    if(capacity>kHallActorRows)capacity=kHallActorRows;
    unsigned n=0;
    for(std::uint32_t i=0;i<kExpandedRemotePlayerGameDataSlots && n<capacity;++i) {
        const auto* pgd=static_cast<const std::uint8_t*>(GetRemotePlayerGameDataEntry(static_cast<int>(i)));
        const std::uint32_t entity=pgd?ReadU32(pgd+8,kInvalidEntityPart):kInvalidEntityPart;
        if(entity==kInvalidEntityPart)continue;
        const auto* chr=static_cast<const std::uint8_t*>(LookupChrByGameDataEntityId(entity));
        if(!chr || reinterpret_cast<std::uint64_t>(chr)==local ||
           ReadU64(chr+0x5a0,0)!=reinterpret_cast<std::uint64_t>(pgd))continue;
        ++*fromSlots;
        if(AddHallActor(chrs,n,capacity,reinterpret_cast<std::uint64_t>(chr)))(void)CopyHallName(pgd+0x9c,names[n-1]);
    }
    if(!world || !g_game_base)return n;
    const HallChrSetLayout layout{g_game_base+kChrSetVtableRva,g_game_base+kOpenFieldChrSetVtableRva,
                                  g_game_base+kPlayerInsVtableRva};
    bool fault=false;
    const auto read64=[&fault,readable](std::uint64_t address){
        if(!readable)return ReadU64(reinterpret_cast<const void*>(address),0);
        std::uint64_t value=0;
        if(!TryReadU64(reinterpret_cast<const void*>(address),&value)){fault=true;return std::uint64_t{0};}
        return value;
    };
    const auto read32=[readable](std::uint64_t address){return ReadU32(reinterpret_cast<const void*>(address),readable?0xffffffffu:0u);};
    std::uint64_t set[kHallActorRows]{};
    const unsigned found=ReadPlayerChrSet(reinterpret_cast<std::uint64_t>(world)+kWorldPlayerChrSetOffset,layout,local,
                                          read64,read32,set,kHallActorRows,readable);
    *fromSet=found;
    for(unsigned i=0;i<found;++i) {
        if(!AddHallActor(chrs,n,capacity,set[i]))continue;
        const auto* pgd=reinterpret_cast<const std::uint8_t*>(read64(set[i]+0x5a0));
        if(!pgd || !CopyHallName(pgd+0x9c,names[n-1]))names[n-1]={};
    }
    if(readable && (fault || !local))*readable=false;
    return n;
}
// Guest only. A claimed name must belong to this A's owner. Being listed
// without a visible host is a wait for the existing host-side ghost watch,
// never a reason for the guest to send another invitation.
GuestHall ReadGuestHall(const Status& state,const GuestEnter& enter) noexcept {
    __try {
        GuestRoster roster{};
        std::uint64_t ids[kHallGhostRows]{};
        HallName claims[kHallGhostRows]{},names[kHallActorRows]{};
        unsigned count=0,slots=0,set=0;
        ReadHallMembers(BindSteamFlat(),state.master,state.self,ids,claims,kHallGhostRows,&count,&roster);
        if(roster==GuestRoster::Unreadable)return GuestHall::Unknown;
        unsigned owner=0;
        while(owner<count && ids[owner]!=state.owner)++owner;
        if(owner==count && roster!=GuestRoster::Empty)return GuestHall::Unknown;
        bool readable=false;
        const auto actors=ReadHallActors(names,kHallActorRows,&slots,&set,&readable);
        if(!readable)return GuestHall::Unknown;
        const auto host=owner<count?SightByName(claims,count,owner,names,actors):HallSight::Unknown;
        if(roster==GuestRoster::Inside && host==HallSight::Unknown)return GuestHall::Unknown;
        return GuestEvidence(roster,enter,state,host==HallSight::Present,actors!=0);
    } __except(EXCEPTION_EXECUTE_HANDLER) {return GuestHall::Unknown;}
}
void HallNameUtf8(const HallName& name,char* out,int size) noexcept {
    wchar_t text[17]{};
    for(unsigned i=0;i<name.length && i<16;++i)text[i]=name.text[i]==L'"' || name.text[i]==L' '?L'_':name.text[i];
    if(!name.length || !WideCharToMultiByte(CP_UTF8,0,text,-1,out,size,nullptr,nullptr))std::snprintf(out,static_cast<std::size_t>(size),"-");
}
bool SendHallInvite(const SteamFlat& s,std::uint64_t lobby,std::uint64_t member) noexcept {
    if(!s.matchmaking || !s.invite)return false;
    __try {void* matchmaking=s.matchmaking();return matchmaking && s.invite(matchmaking,lobby,member);}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
// Their session record and their character in my world. In the hall there are no records (
// ); this only answers after a start has bound them, the name reading answers before.
bool InMyWorld(std::uint64_t id,std::uint32_t* evidence) {
    const auto* record=FindSessionRecordByKey(ReadGameGlobalPtr(kNetModeManagerPtrRva),id);
    const auto identity=BuildBhrcPlayerIdentitySnapshot(id,0,record,-1,-1,0);
    *evidence=identity.evidence_mask;
    constexpr auto need=kBhrcIdentityEvidenceNativeLiveRecord | kBhrcIdentityEvidenceWorldChr;
    return record && (identity.evidence_mask&need)==need;
}
// departing: a native start attempt holds a manager (lobby B owned, an operation pending, or entering
// or leaving B). Its members leave my hall for a moment; re-inviting them then breaks the start.
void WatchHallGhosts(const Status& state,bool hall,bool live,bool departing,std::uint64_t now) {
    static std::uint64_t last=0;
    static std::uint64_t lastView=~0ull;
    if(now-last<2000)return;
    last=now;
    const bool inHall=state.backend==Esl && state.backend==state.expectedBackend &&
        state.self && state.master && state.owner==state.self && hall && !live && !departing && !state.expedition &&
        !Pending(state.joinState) &&
        state.phase!=static_cast<unsigned>(BhrcExpeditionHostPhase::StartingOrLoading) &&
        state.phase!=static_cast<unsigned>(BhrcExpeditionHostPhase::RunningExpedition) &&
        !SnapshotNrscSteamControlState().expedition_lobby_id;
    const auto s=BindSteamFlat();
    std::uint64_t ids[kHallGhostRows]{};HallName claims[kHallGhostRows]{};unsigned count=0;
    HallMemberView members[kHallGhostRows]{};std::uint32_t evidence[kHallGhostRows]{};
    const bool listed=inHall && ReadHallMembers(s,state.master,state.self,ids,claims,kHallGhostRows,&count);
    HallName names[kHallActorRows]{};
    unsigned fromSlots=0,fromSet=0;
    const unsigned actors=listed?ReadHallActors(names,kHallActorRows,&fromSlots,&fromSet):0;
    unsigned present=0,missing=0,unknown=0,claimed=0;
    for(unsigned i=0;listed && i<count;++i) {
        if(claims[i].length)++claimed;
        const bool record=InMyWorld(ids[i],&evidence[i]);
        const auto sight=record?HallSight::Present:SightByName(claims,count,i,names,actors);
        members[i]={ids[i],sight==HallSight::Present,sight!=HallSight::Unknown};
        ++(sight==HallSight::Present?present:sight==HallSight::Missing?missing:unknown);
        const auto* row=members[i].present?hallGhosts.Find(ids[i]):nullptr;
        if(row && row->invites)
            Log("LAN_PARTY hall_ghost_recovered member=%016llx lobby=%016llx invites=%u",
                static_cast<unsigned long long>(ids[i]),static_cast<unsigned long long>(state.master),row->invites);
    }
    const std::uint64_t view=(inHall?1ull:0ull)|(departing?2ull:0ull)|(listed?4ull:0ull)|
        (static_cast<std::uint64_t>(count&0xff)<<8)|(static_cast<std::uint64_t>(claimed&0xff)<<16)|
        (static_cast<std::uint64_t>(actors&0xff)<<24)|(static_cast<std::uint64_t>(present&0xff)<<32)|
        (static_cast<std::uint64_t>(missing&0xff)<<40)|(static_cast<std::uint64_t>(unknown&0xf)<<48)|
        (static_cast<std::uint64_t>(fromSlots&0xf)<<52)|(static_cast<std::uint64_t>(fromSet&0xff)<<56);
    if(view!=lastView && ((state.master && state.owner==state.self) || lastView!=~0ull)) {
        lastView=view;
        Log("LAN_PARTY hall_ghost_view lobby=%016llx inHall=%d departing=%d listed=%d members=%u claims=%u actors=%u present=%u missing=%u unknown=%u slots=%u set=%u",
            static_cast<unsigned long long>(state.master),inHall?1:0,departing?1:0,listed?1:0,count,claimed,actors,present,missing,unknown,
            fromSlots,fromSet);
    }
    std::uint64_t invite[kHallGhostRows]{};
    const unsigned due=hallGhosts.Observe(listed?state.master:0,listed,members,listed?count:0,now,invite,kHallGhostRows);
    if(hallGhosts.Trusted() && !hallGhostTrustLogged) {
        hallGhostTrustLogged=true;
        Log("LAN_PARTY hall_ghost_watch trusted=1 lobby=%016llx members=%u actors=%u",static_cast<unsigned long long>(state.master),count,actors);
    }
    for(unsigned i=0;i<due;++i) {
        std::uint32_t mask=0;char name[80]="-";
        for(unsigned j=0;j<count;++j)if(ids[j]==invite[i]){mask=evidence[j];HallNameUtf8(claims[j],name,sizeof name);}
        const auto* row=hallGhosts.Find(invite[i]);
        const bool sent=SendHallInvite(s,state.master,invite[i]);
        Log("LAN_PARTY hall_ghost_reinvite member=%016llx lobby=%016llx name=%s actors=%u evidence=%08x missing_ms=%llu attempt=%u/%u sent=%d",
            static_cast<unsigned long long>(invite[i]),static_cast<unsigned long long>(state.master),name,actors,mask,
            static_cast<unsigned long long>(row && row->missingSince?now-row->missingSince:0),
            row?row->invites:0,kHallGhostMaxInvites,sent?1:0);
    }
}

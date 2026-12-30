// Included inside dm::net's anonymous namespace, after the narrow Steam ABI.
Transport transport;
LobbyIdentity lobby;
meter_peer::NativeReader identity;
meter_peer::SteamIdentity steam;
PeerTable peerTable;
std::array<Member,MaximumMembers> members{};
std::size_t memberCount = 0;
Member localMember;
U64 gameBase = 0, self = 0, nonce = 0, packetSequence = 0, nextBind = 0, nextRoster = 0, rosterSequence = 0;
U64 lastRosterAt = 0, lastSend = 0, nextAccept = 0, rejected = 0, duplicates = 0, nextError = 0;
int nativeCount = 1, unresolved = 0;
bool rosterReady = false, transportLogged = false;
const char* lastRosterReason = "startup";
wire::Frame lastFrame;
// 本机发出去（和自己记账用）的那份累计和所在场：变化最快每 100ms 定一次，各台电脑按同一串值分场
Counters published{}; std::uint32_t publishedLane = 0; U64 publishedAt = 0, publishRevision = 0, sentRevision = 0;
struct Departure { U64 id = 0, at = 0, nonce = 0; bool closed = false; };
std::array<Departure,MaximumMembers> departed{};
kudos::Room resultPeers; // 仅从本局收尾到回圆桌，保留频道，不改变伤害等旧包的授权
struct ReceivedLoadout { U64 at = 0; Loadout loadout; };
std::array<ReceivedLoadout,MaximumMembers> loadouts{};
U64 loadoutRevision = 0, loadoutsRx = 0, loadoutsTx = 0;
struct ReceivedTree { U64 id = 0, at = 0; std::string json; };
std::array<ReceivedTree,MaximumMembers> trees{};
U64 teamTx = 0, teamRx = 0, teamUnmatched = 0;
// 全队暂停／暂停缩圈（DmPause.h，按 pause::Kind 分两份）：状态、收发计数；暂停的人不在名单里从什么时候算起
pause::Sync pauseSync[pause::Kinds];
U64 pauseTx[pause::Kinds]{}, pauseRx[pause::Kinds]{}, pauseAuthorGoneSince[pause::Kinds]{};
bool pauseChanged[pause::Kinds]{};   // 收到队友的改动，工作线程取一次
constexpr const char* kPauseTag[pause::Kinds] = {"PAUSE", "SHRINK", "SPEED"};
int PauseKind(int kind) noexcept { return pause::Clamp(kind); }
// 缩圈的房间规则（DmPause.h RuleTracker）：本机要发的、房主身份（每秒查一次）；房主发来的那份（谁发的、什么时候收到的）
pause::RuleTracker ruleTracker;
bool ruleSend = false, ruleSendKnown = false; int ruleRole = -1; U64 ruleOwner = 0, nextRuleRole = 0;
int ruleHost = -1; U64 ruleHostFrom = 0, ruleHostAt = 0;
U64 nextRuleSend = 0, ruleBurstUntil = 0;
struct LinkSlot { U64 id = 0, at = 0; link::Reading reading; link::Echo echo; };
std::array<LinkSlot,MaximumMembers> links{};
U64 nextLinkSummary = 0, echoesRx = 0, echoesTx = 0;
bool lanEcho = false;   // 局域网：延迟用自己的回声量（模拟器的会话读数是假的），见 DmNetLink.h
link::LanData lanLoss;
wchar_t lanLossPath[32768]{}, lanBackendPath[32768]{};
U64 nextLanLoss = 0, backendStarted = 0, nextBackendCheck = 0;
bool backendDone = false, lossStateLogged = false;
link::LanState loggedLossState = link::LanState::Missing;
std::atomic<int> backendNotice{0};
void InitializeLan(U64 now) noexcept {
    backendStarted = now;
    DWORD n = GetEnvironmentVariableW(L"ELDENNR_LAN_RUN_ROOT",lanLossPath,32768);
    constexpr wchar_t suffix[] = L"\\lan-link.txt";
    if (n && n + std::size(suffix) <= std::size(lanLossPath)) wcscpy_s(lanLossPath + n,std::size(lanLossPath) - n,suffix);
    else lanLossPath[0] = 0;
    n = GetEnvironmentVariableW(L"ELDENNR_LAN_BACKEND_DLL",lanBackendPath,32768);
    if (!n || n >= 32768) { lanBackendPath[0] = 0; backendDone = true; }
}
void PollLanBackend(U64 now) noexcept {
    if (!lanEcho || backendDone || now < nextBackendCheck || now < backendStarted || now - backendStarted < 20000) return;
    nextBackendCheck = now + 2000;
    const auto module = GetModuleHandleW(L"steamclient64.dll");
    wchar_t loaded[1024]{};
    const DWORD n = module ? GetModuleFileNameW(module,loaded,1024) : 0;
    // 模块路径查询失败时等下一拍，不能把未知路径误判为不匹配。
    if (module && (!n || n >= 1024)) return;
    const auto verdict = link::CheckLanBackend(now - backendStarted,module != nullptr,module && link::SameLanFile(loaded,lanBackendPath));
    if (verdict == link::BackendVerdict::Wait) return;
    backendDone = true; // 整个进程只判定一次
    if (verdict == link::BackendVerdict::Normal) return;
    const bool exists = link::LanFileExists(lanBackendPath);
    char loadedUtf8[4096]{}, expectedUtf8[4096]{};
    (void)WideCharToMultiByte(CP_UTF8,0,module ? loaded : L"none",-1,loadedUtf8,sizeof(loadedUtf8),nullptr,nullptr);
    (void)WideCharToMultiByte(CP_UTF8,0,lanBackendPath,-1,expectedUtf8,sizeof(expectedUtf8),nullptr,nullptr);
    app::Log("LAN_BACKEND_MISMATCH loaded=%s expected=%s exists=%u",loadedUtf8,expectedUtf8,exists ? 1U : 0U);
    backendNotice.store(exists ? 2 : 1,std::memory_order_release);
}
void PollLanLoss(U64 now, U64 unixNow, std::size_t remoteCount) noexcept {
    if (now >= nextLanLoss) {
        nextLanLoss = now + 2000;
        lanLoss = link::ReadLanFile(lanLossPath,unixNow);
    }
    const auto state = lanLoss.state == link::LanState::Ok && !link::LanFresh(lanLoss.stamp,unixNow) ? link::LanState::Stale : lanLoss.state;
    if (!lossStateLogged || state != loggedLossState) {
        std::size_t matched = 0;
        for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local && lanLoss.LossFor(members[i].id,remoteCount,unixNow) >= 0) ++matched;
        app::Log("NET_LOSS_FILE state=%s peers=%zu",link::LanStateWord(state),matched);
        loggedLossState = state; lossStateLogged = true;
    }
}
bool LanMode() noexcept {
    wchar_t mode[16]{};
    const DWORD n = GetEnvironmentVariableW(L"ELDENNR_LAN_MODE",mode,16);
    return n > 0 && n < 16 && _wcsicmp(mode,L"esl") == 0;
}
U64 NowUs() noexcept {
    static LARGE_INTEGER frequency{};
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    LARGE_INTEGER t{}; QueryPerformanceCounter(&t);
    const U64 ticks = static_cast<U64>(t.QuadPart), hz = static_cast<U64>(frequency.QuadPart);
    return ticks / hz * 1000000 + ticks % hz * 1000000 / hz;
}
struct ProcessReader { template<class T> bool operator()(U64 address,T& out) const noexcept { return native::Read(address,out); } };

U64 RandomNonce() noexcept {
    U64 value = 0;
    if (BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&value),sizeof(value),BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        LARGE_INTEGER now{}; QueryPerformanceCounter(&now);
        value = static_cast<U64>(now.QuadPart) ^ (GetTickCount64() << 21) ^ (static_cast<U64>(GetCurrentProcessId()) << 32);
    }
    return value ? value : 1;
}
const Member* Find(U64 id) noexcept {
    for (std::size_t i = 0; i < memberCount; ++i) if (members[i].id == id) return &members[i];
    return nullptr;
}
void ReadName(U64 id,char* name,std::size_t size) noexcept {
    char raw[256]{};
    if (steam.Name(id,raw,sizeof(raw))) CopyName(name,size,raw,sizeof(raw));
    else name[0] = 0;
}
void Bind(U64 now) noexcept {
    if (now < nextBind) return;
    nextBind = now + 2000;
    if (const auto module = GetModuleHandleW(L"steam_api64.dll")) { steam.Bind(module); transport.Bind(module); lobby.Bind(module); }
    const U64 currentSelf = steam.Self();
    if (!self && wire::Individual(currentSelf)) {
        self = currentSelf; localMember.id = self; localMember.local = true;
        ReadName(self,localMember.name,sizeof(localMember.name));
        app::Log("LOCAL_IDENTITY steam=%llu name=%s",self,localMember.name);
    }
    if (!identity.ready && game::ImageAccepted()) (void)identity.Initialize(gameBase);
    if (transport.Ready() && !transportLogged) {
        transportLogged = true;
        app::Log("TRANSPORT_READY channel=%d messages=%u legacy=%u native_identity=%u send_change_ms=%llu heartbeat_ms=%llu",
            Channel,transport.Modern()?1U:0U,transport.Legacy()?1U:0U,identity.ready?1U:0U,ChangedSendMs,HeartbeatMs);
    }
}
void RememberDeparture(U64 id,U64 now) noexcept {
    for (auto& item : departed) if (item.id == id) { item.at = now; item.closed = false; const auto* peer = peerTable.Find(id); item.nonce = peer?peer->nonce:0; return; }
    auto* slot = &departed[0];
    for (auto& item : departed) { if (!item.id) { slot = &item; break; } if (item.at < slot->at) slot = &item; }
    const auto* peer = peerTable.Find(id);
    *slot = {id,now,peer?peer->nonce:0,false};
}
void SuspendRoster(const char* reason,U64 now) noexcept {
    rosterReady = false;
    if (std::strcmp(lastRosterReason,reason) != 0) { app::Log("ROSTER_WAIT reason=%s",reason); lastRosterReason = reason; }
    // A short loading gap suspends authorization without destroying cumulative counters.
    if (lastRosterAt && now >= lastRosterAt && now - lastRosterAt > 1500) {
        for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
            const U64 id = members[i].id;
            if (resultPeers.Has(id)) RememberDeparture(id,now);
            else transport.Close(id);
        }
        memberCount = 0; nativeCount = 1; unresolved = 0;
    }
}
void ReadRoster(U64 now) noexcept {
    if (now < nextRoster) return;
    nextRoster = now + 200;
    if (!game::ImageAccepted() || !self) { SuspendRoster("game_or_local_identity_unavailable",now); return; }
    NrarRosterSnapshotV1 snapshot{}; ProcessReader reader;
    if (!roster::Build(snapshot,gameBase,now,++rosterSequence,reader)) { SuspendRoster("native_party_unavailable",now); return; }
    const auto assessment = roster::Assess(snapshot,gameBase,now,reader);
    if (!assessment.Ready()) { SuspendRoster(roster::Name(assessment.reason),now); return; }
    std::array<Member,MaximumMembers> next{};
    std::size_t count = 0, pendingCount = 0, pendingIndex = 0;
    int nextUnresolved = 0;
    auto add = [&](U64 id,U64 actor,U64 handle,bool local) noexcept {
        if (!wire::Individual(id) || count == next.size()) return false;
        for (std::size_t i = 0; i < count; ++i) if (next[i].id == id) return false;
        auto& member = next[count++]; member.id = id; member.actor = actor; member.handle = handle; member.local = local;
        member.hero = actor ? game::Hero(actor) : -1; ReadName(id,member.name,sizeof(member.name));
        if (member.hero < 0) if (const auto* peer = peerTable.Find(id)) member.hero = peer->hero;
        return true;
    };
    for (std::size_t i = 0; i < snapshot.memberCount; ++i) {
        const auto& row = snapshot.members[i];
        if (!assessment.memberLive[i]) { if (!row.local) ++nextUnresolved; continue; }
        const U64 id = row.local ? self : identity.ready ? identity.ResolveCached(row.actor,row.handle) : 0;
        if (!wire::Individual(id) || (!row.local && id == self)) { ++nextUnresolved; ++pendingCount; pendingIndex = i; continue; }
        if (!add(id,row.actor,row.handle,row.local != 0)) { SuspendRoster("duplicate_native_identity",now); return; }
    }
    std::array<U64,MaximumMembers> lobbyIds{};
    const auto lobbyCount = pendingCount ? lobby.Members(self,lobbyIds) : 0;
    if (pendingCount == 1) {
        U64 candidate = 0; std::size_t candidates = 0;
        for (std::size_t i = 0; i < lobbyCount; ++i) {
            bool exists = false; for (std::size_t j = 0; j < count; ++j) if (next[j].id == lobbyIds[i]) exists = true;
            if (!exists) { candidate = lobbyIds[i]; ++candidates; }
        }
        if (candidates == 1 && add(candidate,snapshot.members[pendingIndex].actor,snapshot.members[pendingIndex].handle,false)) --nextUnresolved;
    } else if (pendingCount > 1 && lobbyCount + 1 == snapshot.memberCount && count + pendingCount == snapshot.memberCount) {
        // Counters are keyed by authenticated Steam sender, not actor position.
        // With an exact native/lobby cardinality match, authorize unresolved IDs
        // WITHOUT guessing which actor belongs to which ID (actor stays 0).
        bool agrees = true;
        for (std::size_t i = 0; i < count; ++i) if (!next[i].local) {
            bool found = false; for (std::size_t j = 0; j < lobbyCount; ++j) if (lobbyIds[j] == next[i].id) found = true;
            if (!found) agrees = false;
        }
        for (std::size_t i = 0; i < lobbyCount; ++i) for (std::size_t j = 0; j < i; ++j) if (lobbyIds[i] == lobbyIds[j]) agrees = false;
        if (agrees) for (std::size_t i = 0; i < lobbyCount; ++i) {
            bool exists = false; for (std::size_t j = 0; j < count; ++j) if (next[j].id == lobbyIds[i]) exists = true;
            if (!exists && add(lobbyIds[i],0,0,false)) --nextUnresolved;
        }
    }
    bool hasLocal = false;
    for (std::size_t i = 0; i < count; ++i) if (next[i].local && next[i].id == self) { hasLocal = true; localMember = next[i]; }
    if (!hasLocal) { SuspendRoster("local_binding_missing",now); return; }
    bool changed = memberCount != count || !rosterReady || nextUnresolved != unresolved;
    for (std::size_t i = 0; i < memberCount; ++i) {
        bool found = false; for (std::size_t j = 0; j < count; ++j) if (members[i].id == next[j].id) found = true;
        if (!found && !members[i].local) { RememberDeparture(members[i].id,now); app::Log("PEER_LEFT peer=%llu final_grace_ms=%llu",members[i].id,DepartureGraceMs); changed = true; }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto* previous = Find(next[i].id);
        if (!previous || previous->actor != next[i].actor || previous->handle != next[i].handle || std::strcmp(previous->name,next[i].name) != 0) {
            changed = true;
            app::Log("MEMBER_BOUND peer=%llu local=%u actor=0x%llX handle=0x%llX hero=%d name=%s",next[i].id,next[i].local?1U:0U,next[i].actor,next[i].handle,next[i].hero,next[i].name);
        }
        for (auto& item : departed) if (item.id == next[i].id) item = {};
    }
    members = next; memberCount = count; nativeCount = static_cast<int>(snapshot.memberCount); unresolved = nextUnresolved;
    rosterReady = true; lastRosterAt = now; lastRosterReason = "ready";
    // Existing 200 ms worker sample. A lobby-derived identity need not have an actor.
    static roster::LinkTrace linksTrace;
    roster::LinkSample view{snapshot.memberCount,static_cast<unsigned>(count),
        static_cast<unsigned>(nextUnresolved),static_cast<unsigned>(pendingCount)};
    for (std::size_t i=0;i<count;++i) if (!next[i].local) {
        const unsigned bit=1u<<i;
        view.remote|=bit;
        if (next[i].actor && next[i].handle) view.actor|=bit;
        if (const auto* peer=peerTable.Find(next[i].id); peer && peer->lastAt && now>=peer->lastAt) {
            view.seen|=bit;
            if (now-peer->lastAt<PeerTimeoutMs) view.fresh|=bit;
        }
    }
    linksTrace.Observe(now,view,app::Log);
    if (changed) { lastSend = 0; nextAccept = 0; if (ruleRole == 1) nextRuleSend = 0; app::Log("ROSTER_READY native=%d authenticated=%zu unresolved=%d world=0x%llX source=world_direct",nativeCount,memberCount,unresolved,snapshot.world); }
}
bool Authorized(U64 sender,U64 frameNonce,U64 now) noexcept {
    if (!rosterReady || sender == self || !wire::Individual(sender)) return false;
    if (Find(sender)) return true;
    for (const auto& old : departed) if (old.id == sender && old.nonce == frameNonce && old.at && now >= old.at && now - old.at <= DepartureGraceMs) return true;
    return false;
}
LinkSlot* SlotFor(U64 id) noexcept {
    for (auto& l : links) if (l.id == id) return &l;
    for (auto& l : links) if (!l.id || !Find(l.id)) { l = LinkSlot{}; l.id = id; return &l; }
    return nullptr;
}
// 回声：对方的 Ping 记作「听到了」，Steam 消息那条的 Ping 原路回一个 Pong；本机发出的 Ping 的 Pong 记一次往返
void ConsumeEcho(U64 sender,const void* data,std::size_t size,U64 now,Lane lane) noexcept {
    link::EchoPacket e;
    const std::uint8_t laneByte = lane == Lane::Messages ? link::EchoMessages : link::EchoLegacy;
    if (!lanEcho || !link::DecodeEcho(data,size,e) || sender != e.sender || e.target != self || e.lane != laneByte || !Authorized(sender,e.nonce,now)) {
        ++rejected;
        if (now >= nextError) { nextError = now + 5000; app::Log("ECHO_REJECTED sender=%llu bytes=%zu lane=%s",sender,size,lane==Lane::Messages?"messages":"legacy"); }
        return;
    }
    LinkSlot* slot = SlotFor(sender);
    if (!slot) return;
    ++echoesRx;
    if (e.kind == link::EchoPing) {
        slot->echo.Heard(now);
        if (lane != Lane::Messages) return;
        link::EchoPacket pong; pong.kind = link::EchoPong; pong.lane = link::EchoMessages; pong.seq = e.seq;
        pong.sender = self; pong.nonce = nonce; pong.target = sender; pong.stamp = e.stamp;
        std::uint8_t bytes[link::EchoBytes]; link::EncodeEcho(pong,bytes);
        if (transport.Send(sender,bytes,sizeof(bytes),Lane::Messages)) ++echoesTx;
    } else if (lane == Lane::Messages) (void)slot->echo.Pong(e.seq,e.stamp,NowUs(),now);
}
void Consume(U64 sender,const void* data,std::size_t size,U64 now,Lane lane) noexcept {
    wire::Frame frame;
    if (!wire::Decode(data,size,frame) || sender != frame.sender || !Authorized(sender,frame.nonce,now)) {
        ++rejected;
        if (now >= nextError) { nextError = now + 5000; app::Log("PACKET_REJECTED sender=%llu bytes=%zu lane=%s",sender,size,lane==Lane::Messages?"messages":"legacy"); }
        return;
    }
    const auto* old = peerTable.Find(sender);
    const bool wasLive = old && old->lastAt && now >= old->lastAt && now - old->lastAt < PeerTimeoutMs;
    const auto accepted = peerTable.Receive(self,sender,frame,Find(sender) != nullptr,now);
    if (accepted == Accept::Duplicate) { ++duplicates; return; }
    if (accepted != Accept::Ok) { ++rejected; return; }
    if (lane == Lane::Messages) ++transport.messagesRx; else ++transport.legacyRx;
    ++transport.received;
    if (!wasLive) app::Log("PEER_SYNC_UP peer=%llu lane=%s nonce=%llu sequence=%llu name=%s",sender,lane==Lane::Messages?"messages":"legacy",frame.nonce,frame.sequence,frame.name);
}
void ConsumeTeam(U64 sender,const void* data,std::size_t size,U64 now,Lane lane) noexcept {
    team_wire::Frame frame;
    if (!team_wire::Decode(data,size,frame) || sender != frame.sender || !Authorized(sender,frame.nonce,now)) {
        ++rejected;
        if (now >= nextError) { nextError = now + 5000; app::Log("TEAM_REJECTED sender=%llu bytes=%zu lane=%s",sender,size,lane==Lane::Messages?"messages":"legacy"); }
        return;
    }
    const auto accepted = peerTable.ReceiveTeam(self,sender,frame);
    if (accepted == Accept::Ok) ++teamRx;
    else if (accepted == Accept::Duplicate) ++duplicates;
    else if (accepted == Accept::NotMember) ++teamUnmatched;
    else ++rejected;
}
void ConsumeLoadout(U64 sender,const void* data,std::size_t size,U64 now,Lane lane) {
    loadout_wire::Message message;
    if (!loadout_wire::Decode(data,size,message) || sender != message.sender || !Authorized(sender,message.nonce,now)) {
        ++rejected;
        if (now >= nextError) { nextError = now + 5000; app::Log("LOADOUT_REJECTED sender=%llu bytes=%zu lane=%s",sender,size,lane==Lane::Messages?"messages":"legacy"); }
        return;
    }
    auto* slot = &loadouts[0];
    for (auto& item : loadouts) { if (item.loadout.id == sender) { slot = &item; break; } if (item.at < slot->at) slot = &item; }
    slot->at = now; slot->loadout = std::move(message.loadout);
    ++loadoutRevision; ++loadoutsRx;
    int weapons = 0; for (const auto& w : slot->loadout.weapons) weapons += w.Valid() ? 1 : 0;
    int relics = 0; for (const auto& r : slot->loadout.relics.slots) relics += r.Valid() ? 1 : 0;
    app::Log("LOADOUT_RECEIVED peer=%llu lane=%s level=%d weapons=%d vessel=%d relics=%d route_points=%zu",sender,lane==Lane::Messages?"messages":"legacy",slot->loadout.level,weapons,slot->loadout.relics.vessel,relics,slot->loadout.route.size());
}
void ConsumeTree(U64 sender,const void* data,std::size_t size,U64 now,Lane lane) {
    tree_wire::Message message;
    if (!tree_wire::Decode(data,size,message) || sender != message.sender || !Authorized(sender,message.nonce,now)) {
        ++rejected;
        if (now >= nextError) { nextError = now + 5000; app::Log("TREE_REJECTED sender=%llu bytes=%zu lane=%s",sender,size,lane==Lane::Messages?"messages":"legacy"); }
        return;
    }
    auto* slot = &trees[0];
    for (auto& item : trees) { if (item.id == sender) { slot = &item; break; } if (item.at < slot->at) slot = &item; }
    slot->id = sender; slot->at = now; slot->json = std::move(message.json);
    ++loadoutRevision;
    app::Log("TREE_RECEIVED peer=%llu lane=%s bytes=%zu",sender,lane==Lane::Messages?"messages":"legacy",slot->json.size());
}
// 天赋树按包头先判、只看长度范围，64 字节也在里面：这几种包的包头不能和它一样
static_assert(pause::Kinds == 3 && pause::MagicOf[pause::World] != tree_wire::Magic && pause::MagicOf[pause::Shrink] != tree_wire::Magic &&
              pause::MagicOf[pause::Speed] != tree_wire::Magic && pause::RuleMagic != tree_wire::Magic && pause::Bytes < loadout_wire::MinimumBytes);
// 缩圈的房间规则：只收房主发的（大厅快照里的 owner）
void ConsumeRule(U64 sender,const void* data,std::size_t size,U64 now,Lane lane) noexcept {
    pause::RulePacket p;
    LobbyIdentity::Snapshot snapshot{};
    const bool owner = lobby.Fetch(snapshot) && snapshot.owner && snapshot.owner == sender;
    if (!pause::DecodeRule(data,size,p) || sender != p.sender || !owner || !Authorized(sender,p.nonce,now)) {
        ++rejected;
        if (now >= nextError) { nextError = now + 5000; app::Log("SHRINK_RULE_REJECTED sender=%llu owner=%llu bytes=%zu lane=%s",sender,snapshot.owner,size,lane==Lane::Messages?"messages":"legacy"); }
        return;
    }
    const int value = p.allow ? 1 : 0;
    const bool fresh = ruleHostAt && now >= ruleHostAt && now - ruleHostAt <= pause::RuleStaleMs;
    if (value != ruleHost || sender != ruleHostFrom || !fresh) app::Log("SHRINK_RULE_REMOTE allow=%d host=%llu lane=%s",value,sender,lane==Lane::Messages?"messages":"legacy");
    ruleHost = value; ruleHostFrom = sender; ruleHostAt = now;
}
// 房主那台：每 2 秒发一次，改了之后 3 秒内每 500ms 一次
void RuleTick(U64 now) noexcept {
    if (ruleRole != 1 || !ruleSendKnown || now < nextRuleSend) return;
    nextRuleSend = now + (now < ruleBurstUntil ? pause::RuleBurstEveryMs : pause::RuleEveryMs);
    if (!rosterReady || memberCount < 2 || !transport.Ready() || !self) return;
    pause::RulePacket p; p.allow = ruleSend; p.sender = self; p.nonce = nonce;
    std::uint8_t bytes[pause::Bytes];
    pause::EncodeRule(p,bytes);
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        if (transport.Modern()) (void)transport.Send(members[i].id,bytes,sizeof(bytes),Lane::Messages);
        if (transport.Legacy()) (void)transport.Send(members[i].id,bytes,sizeof(bytes),Lane::Legacy);
    }
}
// 全队暂停／暂停缩圈／缩圈速度（DmPause.h）：64 字节的包按包头分（房间规则也是 64 字节）
void ConsumePause(U64 sender,const void* data,std::size_t size,U64 now,Lane lane) noexcept {
    if (pause::IsRule(data,size)) { ConsumeRule(sender,data,size,now,lane); return; }
    pause::Packet p;
    const int k = pause::KindOf(data,size);
    if (k < 0 || !pause::Decode(data,size,p,k) || sender != p.sender || !Authorized(sender,p.nonce,now)) {
        ++rejected;
        if (now >= nextError) { nextError = now + 5000; app::Log("PAUSE_REJECTED sender=%llu bytes=%zu kind=%d lane=%s",sender,size,k,lane==Lane::Messages?"messages":"legacy"); }
        return;
    }
    ++pauseRx[k];
    auto& sync = pauseSync[k];
    const U64 epoch = sync.Current().epoch;
    const U64 oldAuthor = sync.Current().author;
    const bool changed = sync.Receive(p,now);
    if (k != pause::World && oldAuthor != sync.Current().author) pauseAuthorGoneSince[k] = 0;
    if (changed) {
        pauseChanged[k] = true;
        app::Log("%s_REMOTE paused=%u value=%d epoch=%llu author=%llu sender=%llu reason=%s held_ms=%u lane=%s",kPauseTag[k],p.paused?1U:0U,p.value,p.epoch,p.author,sender,pause::ReasonName(p.reason),p.heldMs,lane==Lane::Messages?"messages":"legacy");
    } else if (p.epoch > epoch) app::Log("%s_EPOCH epoch=%llu author=%llu sender=%llu paused=%u",kPauseTag[k],p.epoch,p.author,sender,p.paused?1U:0U);
}
void SendPause(int k,U64 now) noexcept {
    if (!rosterReady || memberCount < 2 || !transport.Ready() || !self) return;
    std::uint8_t bytes[pause::Bytes];
    pause::Encode(pauseSync[k].Make(self,nonce,now),bytes,k);
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        bool ok = false;
        if (transport.Modern()) ok = transport.Send(members[i].id,bytes,sizeof(bytes),Lane::Messages) || ok;
        if (transport.Legacy()) ok = transport.Send(members[i].id,bytes,sizeof(bytes),Lane::Legacy) || ok;
        if (ok) ++pauseTx[k];
    }
}
// 每拍：暂停的人离队 3 秒就自动继续（剩下的人各自改，结果一样）；该发就发
void PauseTick(int k,U64 now) noexcept {
    auto& sync = pauseSync[k];
    const auto& s = sync.Current();
    if (sync.Away()) { pauseAuthorGoneSince[k] = 0; return; }
    if (s.paused && s.author != self && s.author != 1 && rosterReady && !Find(s.author)) {
        if (!pauseAuthorGoneSince[k]) pauseAuthorGoneSince[k] = now;
        else if (now - pauseAuthorGoneSince[k] >= pause::AuthorGoneMs) {
            const U64 author = s.author;
            if (k == pause::World) sync.Set(false,self,now,pause::AuthorLeft);
            else {
                LobbyIdentity::Snapshot room{};
                const bool liveOwner = lobby.Fetch(room) && room.nativeLive && room.expedition &&
                                       room.owner && room.owner == room.self;
                sync.RingAuthorGone(self,now,memberCount < 2,liveOwner);
            }
            pauseChanged[k] = true; pauseAuthorGoneSince[k] = 0;
            app::Log("%s_AUTO_RESUME reason=author_left author=%llu epoch=%llu",kPauseTag[k],author,sync.Current().epoch);
        }
    } else pauseAuthorGoneSince[k] = 0;
    if (sync.Due(now)) SendPause(k,now);
}

static_assert(lineup::Bytes != link::EchoBytes && lineup::Bytes != pause::Bytes && lineup::Bytes != team_wire::Bytes &&
              lineup::Bytes < loadout_wire::MinimumBytes && lineup::Bytes < wire::BytesV2 && lineup::Magic != tree_wire::Magic);
void ConsumeLineup(U64 sender, const void* data, U64 now) noexcept {
    lineup::Message msg;
    if (!lineup::Decode(data,lineup::Bytes,msg) || msg.sender != sender || !rosterReady || !Find(sender) || sender == self) {
        ++rejected; return;
    }
    const auto* peer = peerTable.Find(sender);
    if (peer && peer->nonce != msg.nonce) { ++rejected; return; }
    const auto room = ShotRoom();
    if (room.self != self || room.owner != sender || room.id != msg.room) { ++rejected; return; }
    if (app::ReceiveLineup(msg,room,now))
        app::Log("SETTLE_LINEUP_RX host=%llu serial=%u trigger=%d count=%u",sender,msg.serial,msg.trigger,msg.order.count);
}

static_assert(MaximumMembers == kKudosMembers && kudos::Bytes < link::EchoBytes && kudos::Bytes < pause::Bytes &&
              kudos::Bytes < lineup::Bytes && kudos::Bytes < tree_wire::MinimumBytes && kudos::Bytes < team_wire::Bytes &&
              kudos::Bytes < loadout_wire::MinimumBytes && kudos::Bytes < wire::BytesV2);
void ConsumeKudos(U64 sender, const void* data) noexcept {
    kudos::Message msg;
    if (!kudos::Decode(data,kudos::Bytes,msg)) { ++rejected; return; }
    const auto* peer = peerTable.Find(sender);
    // 结算时原生队伍可能已拆。用收尾前的实名名单和本局出征号校验两端。
    if (app::ReceiveKudos(sender,peer ? peer->nonce : 0,msg))
        app::Log("SETTLE_KUDOS_RX from=%llu to=%llu expedition=%llu",sender,msg.to,msg.expedition);
}

void Receive(U64 now) noexcept {
    if (transport.Modern()) {
        std::array<void*,32> batch{};
        const int count = transport.ReceiveMessages(batch.data(),static_cast<int>(batch.size()));
        if (count < 0 || count > static_cast<int>(batch.size())) ++rejected;
        else for (int i = 0; i < count; ++i) {
            void* raw = batch[static_cast<std::size_t>(i)]; MessagePrefix prefix{}; std::array<std::uint8_t,wire::Bytes> bytes{};
            const bool framed = raw && native::Read(reinterpret_cast<U64>(raw),prefix) && prefix.peer.type == 16 && prefix.peer.size == 8;
            // 统计帧和结算信息按开头的标记分（长度会撞：结算信息带 8 个路线点时正好 560 字节）
            const bool frame = framed && (prefix.bytes == static_cast<int>(wire::Bytes) || prefix.bytes == static_cast<int>(wire::BytesV2)) &&
                native::Copy(reinterpret_cast<U64>(prefix.data),bytes.data(),static_cast<std::size_t>(prefix.bytes)) && wire::Get(bytes.data(),4) == wire::Magic;
            std::uint32_t mark = 0;
            const bool tree = framed && !frame && prefix.bytes >= static_cast<int>(tree_wire::MinimumBytes) && prefix.bytes <= static_cast<int>(tree_wire::MaximumBytes) &&
                native::Copy(reinterpret_cast<U64>(prefix.data),&mark,sizeof mark) && mark == tree_wire::Magic;
            if (frame) Consume(prefix.peer.steam,bytes.data(),static_cast<std::size_t>(prefix.bytes),now,Lane::Messages);
            else if (tree) {
                try {
                    std::vector<std::uint8_t> large(static_cast<std::size_t>(prefix.bytes));
                    if (native::Copy(reinterpret_cast<U64>(prefix.data),large.data(),large.size())) ConsumeTree(prefix.peer.steam,large.data(),large.size(),now,Lane::Messages);
                    else ++rejected;
                } catch (...) { ++rejected; }
            }
            else if (framed && prefix.bytes == static_cast<int>(kudos::Bytes) && native::Copy(reinterpret_cast<U64>(prefix.data),bytes.data(),kudos::Bytes))
                ConsumeKudos(prefix.peer.steam,bytes.data());
            else if (framed && prefix.bytes == static_cast<int>(lineup::Bytes) && native::Copy(reinterpret_cast<U64>(prefix.data),bytes.data(),lineup::Bytes))
                ConsumeLineup(prefix.peer.steam,bytes.data(),now);
            else if (framed && prefix.bytes == static_cast<int>(link::EchoBytes) && native::Copy(reinterpret_cast<U64>(prefix.data),bytes.data(),link::EchoBytes))
                ConsumeEcho(prefix.peer.steam,bytes.data(),link::EchoBytes,now,Lane::Messages);
            else if (framed && prefix.bytes == static_cast<int>(team_wire::Bytes) && native::Copy(reinterpret_cast<U64>(prefix.data),bytes.data(),team_wire::Bytes))
                ConsumeTeam(prefix.peer.steam,bytes.data(),team_wire::Bytes,now,Lane::Messages);
            else if (framed && prefix.bytes == static_cast<int>(pause::Bytes) && native::Copy(reinterpret_cast<U64>(prefix.data),bytes.data(),pause::Bytes))
                ConsumePause(prefix.peer.steam,bytes.data(),pause::Bytes,now,Lane::Messages);
            else if (framed && prefix.bytes >= static_cast<int>(loadout_wire::MinimumBytes) && prefix.bytes <= static_cast<int>(loadout_wire::MaximumBytes)) {
                try {
                    std::vector<std::uint8_t> large(static_cast<std::size_t>(prefix.bytes));
                    if (native::Copy(reinterpret_cast<U64>(prefix.data),large.data(),large.size())) ConsumeLoadout(prefix.peer.steam,large.data(),large.size(),now,Lane::Messages);
                    else ++rejected;
                } catch (...) { ++rejected; }
            }
            else ++rejected;
            transport.Release(raw);
        }
    }
    if (transport.Legacy()) for (unsigned budget = 0; budget < 32; ++budget) {
        std::uint32_t advertised = 0, size = 0; U64 sender = 0;
        if (!transport.Available(advertised)) break;
        static std::array<std::uint8_t,1048576> buffer{}; // bounded worker-only malformed-packet drain
        if (!transport.Read(buffer.data(),static_cast<std::uint32_t>(buffer.size()),size,sender)) { ++rejected; break; }
        if (advertised != size) { ++rejected; continue; }
        if ((size == wire::Bytes || size == wire::BytesV2) && wire::Get(buffer.data(),4) == wire::Magic) Consume(sender,buffer.data(),size,now,Lane::Legacy);
        else if (tree_wire::Is(buffer.data(),size)) { try { ConsumeTree(sender,buffer.data(),size,now,Lane::Legacy); } catch (...) { ++rejected; } }
        else if (size == kudos::Bytes) ConsumeKudos(sender,buffer.data());
        else if (size == lineup::Bytes) ConsumeLineup(sender,buffer.data(),now);
        else if (size == link::EchoBytes) ConsumeEcho(sender,buffer.data(),size,now,Lane::Legacy);
        else if (size == team_wire::Bytes) ConsumeTeam(sender,buffer.data(),size,now,Lane::Legacy);
        else if (size == pause::Bytes) ConsumePause(sender,buffer.data(),size,now,Lane::Legacy);
        else if (size >= loadout_wire::MinimumBytes && size <= loadout_wire::MaximumBytes) { try { ConsumeLoadout(sender,buffer.data(),size,now,Lane::Legacy); } catch (...) { ++rejected; } }
        else ++rejected;
    }
}
void AcceptAndClose(U64 now) noexcept {
    for (auto& item : departed) if (item.id && !item.closed && now >= item.at && now - item.at > DepartureGraceMs && !resultPeers.Has(item.id)) {
        transport.Close(item.id); item.closed = true;
        app::Log("PRIVATE_CHANNEL_CLOSED peer=%llu channel=%d",item.id,Channel);
    }
    if ((!rosterReady && !resultPeers.count) || now < nextAccept) return;
    nextAccept = now + 1000;
    const auto accept = [](U64 id) {
        if (transport.Modern()) (void)transport.Accept(id,Lane::Messages);
        if (transport.Legacy()) (void)transport.Accept(id,Lane::Legacy);
    };
    if (rosterReady) for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) accept(members[i].id);
    resultPeers.AcceptMissing([](U64 id) { return rosterReady && Find(id); },accept);
}
Counters Clamp(const Counters& baseline,const Counters& total) noexcept { Counters r; for (int i = 0; i < StatCount; ++i) r[i] = std::min(baseline[i],total[i]); return r; }
// 定这一份：累计或所在场变了，离上次满 100ms 才定（单机也定：本机记账用的就是它）
void Publish(U64 now,const Counters& total,std::uint32_t lane) noexcept {
    if ((total == published && lane == publishedLane) || (publishedAt && now >= publishedAt && now - publishedAt < ChangedSendMs)) return;
    published = total; publishedLane = lane; publishedAt = now; ++publishRevision;
}
void Send(U64 now,const Counters& baseline,bool fighting,U64 age) noexcept {
    if (!rosterReady || memberCount < 2 || !transport.Ready() || !self) return;
    wire::Frame frame; frame.sender = self; frame.nonce = nonce;
    frame.total = published; frame.lane = publishedLane; frame.selfBaseline = fighting ? Clamp(baseline,published) : Counters{};
    frame.flags = fighting ? wire::FlagFight : 0;
    frame.hero = localMember.hero;
    frame.fightAgeMs = static_cast<std::uint32_t>(std::min<U64>(age,UINT32_MAX));
    CopyName(frame.name,sizeof(frame.name),localMember.name,sizeof(localMember.name));
    // 新定的一份立刻发（不能被节流跳过，否则队友会把两份的增量并成一份分场）
    const bool fresh = publishRevision != sentRevision;
    const bool changed = !(frame.selfBaseline == lastFrame.selfBaseline) || frame.flags != lastFrame.flags || frame.hero != lastFrame.hero ||
        std::strcmp(frame.name,lastFrame.name) != 0;
    if (!fresh && lastSend && now >= lastSend && now - lastSend < (changed ? ChangedSendMs : HeartbeatMs)) return;
    sentRevision = publishRevision;
    frame.sequence = ++packetSequence;
    const auto bytes = wire::Encode(frame);
    // 团队数据紧跟统计帧发（同一纪元、同一序号；可靠有序，队友先收到统计帧）
    team_wire::Frame team; team.sender = self; team.nonce = nonce; team.sequence = frame.sequence; team.flags = frame.flags;
    for (int i = 0; i < kTeamStats; ++i) { team.total[static_cast<std::size_t>(i)] = published[kWireStats + i]; team.baseline[static_cast<std::size_t>(i)] = frame.selfBaseline[kWireStats + i]; }
    const auto teamBytes = team_wire::Encode(team);
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        if (transport.Modern()) { (void)transport.Send(members[i].id,bytes.data(),bytes.size(),Lane::Messages); if (transport.Send(members[i].id,teamBytes.data(),teamBytes.size(),Lane::Messages)) ++teamTx; }
        if (transport.Legacy()) { (void)transport.Send(members[i].id,bytes.data(),bytes.size(),Lane::Legacy); (void)transport.Send(members[i].id,teamBytes.data(),teamBytes.size(),Lane::Legacy); }
    }
    lastSend = now; lastFrame = frame;
}
}

// 联机延迟：名单里的每个队友每秒读一次会话状态。状态变了记一条 NET_LINK，每分钟每人记一条 NET_LINK_SUMMARY
// （丢包 ×1000 记整数）。读不到（没绑上接口、调用出错）只是没有读数，不影响别的。
// 局域网下读数来自回声（src=echo）：每秒每人给两条路各发一个 Ping
void SendEchoes(U64 now) noexcept {
    if (!rosterReady || memberCount < 2 || !transport.Modern() || !self) return;
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        LinkSlot* slot = SlotFor(members[i].id);
        if (!slot || !slot->echo.Due(now)) continue;
        link::EchoPacket ping; ping.kind = link::EchoPing; ping.sender = self; ping.nonce = nonce; ping.target = members[i].id;
        ping.stamp = NowUs(); ping.seq = slot->echo.Ping(now,ping.stamp);
        std::uint8_t bytes[link::EchoBytes];
        ping.lane = link::EchoMessages; link::EncodeEcho(ping,bytes);
        if (transport.Send(members[i].id,bytes,sizeof(bytes),Lane::Messages)) ++echoesTx;
        if (transport.Legacy()) { ping.lane = link::EchoLegacy; link::EncodeEcho(ping,bytes); if (transport.Send(members[i].id,bytes,sizeof(bytes),Lane::Legacy)) ++echoesTx; }
    }
}
void PollLinks(U64 now) noexcept {
    U64 unixNow = 0;
    std::size_t remoteCount = 0;
    if (lanEcho) {
        unixNow = link::UnixMs();
        for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) ++remoteCount;
        PollLanLoss(now,unixNow,remoteCount);
        SendEchoes(now);
    }
    else if (!transport.messages || !transport.session) return;
    const bool summary = now >= nextLinkSummary;
    if (summary) nextLinkSummary = now + 60000;
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        const U64 id = members[i].id;
        LinkSlot* slot = SlotFor(id);
        if (!slot || (slot->at && now >= slot->at && now - slot->at < 1000)) continue;
        const link::Reading before = slot->reading;
        slot->reading = lanEcho ? slot->echo.Read(now) : link::Measure(transport.session,transport.messages,id); slot->at = now;
        if (lanEcho && slot->reading.Up()) {
            const int loss = lanLoss.LossFor(id,remoteCount,unixNow);
            if (loss >= 0) slot->reading.lossIn = slot->reading.lossOut = static_cast<float>(loss) / 1000.0f;
        }
        const auto& r = slot->reading;
        const char* source = lanEcho ? "echo" : "steam";
        const int in = r.lossIn < 0 ? -1 : int(r.lossIn * 1000.0f + 0.5f), out = r.lossOut < 0 ? -1 : int(r.lossOut * 1000.0f + 0.5f);
        if (r.state != before.state) app::Log("NET_LINK peer=%llu src=%s state=%d was=%d ping=%d loss_in=%d loss_out=%d",id,source,r.state,before.state,r.ping,in,out);
        else if (summary) app::Log("NET_LINK_SUMMARY peer=%llu src=%s state=%d ping=%d loss_in=%d loss_out=%d echoes_rx=%llu echoes_tx=%llu",id,source,r.state,r.ping,in,out,echoesRx,echoesTx);
    }
}
void Initialize(U64 imageBase) {
    gameBase = imageBase; nonce = RandomNonce(); lanEcho = LanMode();
    if (lanEcho) InitializeLan(GetTickCount64());
    app::Log("NET_LINK_SOURCE src=%s",lanEcho ? "echo" : "steam");
    Bind(GetTickCount64());
}
void Tick(U64 now,const Counters& total,std::uint32_t lane,const Counters& baseline,bool fighting,U64 fightAge) {
    PollLanBackend(now);
    Bind(now); ReadRoster(now); AcceptAndClose(now); Receive(now); PauseTick(pause::World,now); PauseTick(pause::Shrink,now); PauseTick(pause::Speed,now); RuleTick(now); Publish(now,total,lane); Send(now,baseline,fighting,fightAge); PollLinks(now);
}
bool PauseSet(bool paused,U64 now,int kind,std::uint8_t reason) noexcept {
    const int k = PauseKind(kind);
    if (!pauseSync[k].Set(paused,self,now,reason)) return false;
    pauseAuthorGoneSince[k] = 0;
    app::Log("%s_LOCAL paused=%u epoch=%llu self=%llu members=%zu roster=%u reason=%s",kPauseTag[k],paused?1U:0U,pauseSync[k].Current().epoch,self,memberCount,rosterReady?1U:0U,pause::ReasonName(reason));
    PauseTick(k,now);   // 立即发出去
    return true;
}
bool SpeedSet(int value,U64 now,std::uint8_t reason) noexcept {
    constexpr int k = pause::Speed;
    if (!speed::Valid(value) || !pauseSync[k].Set(value != 0,self,now,reason,value)) return false;
    pauseAuthorGoneSince[k] = 0;
    app::Log("SPEED_LOCAL value=%d epoch=%llu self=%llu members=%zu roster=%u reason=%s",value,pauseSync[k].Current().epoch,self,memberCount,rosterReady?1U:0U,pause::ReasonName(reason));
    PauseTick(k,now);
    return true;
}
bool RingField(bool field,bool table,U64 now) noexcept {
    static U64 trip = 0, checkAt = 0;
    static bool in = false;
    bool reset = table;
    if (table) trip = 0;
    if (field && (!in || now >= checkAt)) {
        checkAt = now + 1000;
        const U64 id = lobby.Expedition();
        if (trip && id && id != trip) {
            reset = true;
            ruleTracker = {}; ruleHostAt = 0; ruleSendKnown = false;
            app::Log("SHRINK_NEW_EXPEDITION");
        }
        if (id) trip = id;
    }
    if (field != in || (reset && field)) nextRuleRole = 0;
    in = field;
    for (const int k : {int(pause::Shrink),int(pause::Speed)}) {
        auto& sync = pauseSync[k];
        if (reset && sync.Current().epoch) {
            pauseChanged[k] = true; pauseAuthorGoneSince[k] = 0;
            app::Log("%s_LEFT epoch=%llu",kPauseTag[k],sync.Current().epoch);
        }
        sync.RingField(field,reset,trip);
    }
    return reset;
}
bool PauseLeave(U64 now,int kind) noexcept {
    const int k = PauseKind(kind);
    if (!pauseSync[k].Leave(now)) return false;
    app::Log("%s_LEFT epoch=%llu",kPauseTag[k],pauseSync[k].Current().epoch);
    return true;
}
pause::State PauseState(int kind) noexcept { return pauseSync[PauseKind(kind)].Current(); }
bool TakePauseChanged(int kind) noexcept { const int k = PauseKind(kind); const bool c = pauseChanged[k]; pauseChanged[k] = false; return c; }
void PauseAuthor(U64 author,char* name,std::size_t size) noexcept {
    if (!size) return;
    name[0] = 0;
    if (const auto* m = Find(author)) CopyName(name,size,m->name,sizeof(m->name));
    if (!name[0]) if (const auto* peer = peerTable.Find(author)) CopyName(name,size,peer->name,sizeof(peer->name));
}
// Rule authority, also used to invalidate clock evidence on migration.
int ShrinkRole() noexcept {
    LobbyIdentity::Snapshot snapshot{};
    if (lobby.Fetch(snapshot)) {
        if (snapshot.owner && snapshot.self) return snapshot.owner == snapshot.self ? 1 : 0;
        if (!snapshot.master && !snapshot.expedition) return 1;
        return -1;
    }
    return rosterReady && memberCount < 2 ? 1 : -1;
}
pause::Rule ShrinkRule(bool own,bool atRoundtable,bool inMission,U64 now) noexcept {
    if (now >= nextRuleRole) {
        nextRuleRole = now + 1000;
        LobbyIdentity::Snapshot snapshot{};
        const U64 owner = lobby.Fetch(snapshot) ? snapshot.owner : 0;
        const int role = ShrinkRole();
        if (role != ruleRole || owner != ruleOwner) {
            app::Log("SHRINK_RULE_ROLE role=%d owner=%llu self=%llu",role,owner,self);
            if (role == 1) { ruleBurstUntil = now + pause::RuleBurstMs; nextRuleSend = 0; }   // 刚当上房主：马上发
        }
        ruleRole = role; ruleOwner = owner;
    }
    const bool fresh = ruleHostAt && now >= ruleHostAt && now - ruleHostAt <= pause::RuleStaleMs && ruleOwner && ruleHostFrom == ruleOwner;
    const bool coop = ruleRole == 0 || (rosterReady && memberCount >= 2) || nativeCount >= 2;
    const pause::Rule rule = ruleTracker.Update(ruleRole,own,fresh ? ruleHost : -1,coop,atRoundtable,inMission);
    const bool outgoing = rule.locked ? rule.allow : own;
    if (!ruleSendKnown || outgoing != ruleSend) {
        if (ruleSendKnown) app::Log("SHRINK_RULE_LOCAL allow=%u role=%d locked=%u",outgoing?1U:0U,ruleRole,rule.locked?1U:0U);
        ruleSend = outgoing; ruleSendKnown = true;
        ruleBurstUntil = now + pause::RuleBurstMs; nextRuleSend = 0;
    }
    return rule;
}
PauseCounts PauseStats(int kind) noexcept { const int k = PauseKind(kind); return {pauseTx[k],pauseRx[k]}; }
int TakeLanBackendNotice() noexcept { return backendNotice.exchange(0,std::memory_order_acq_rel); }
bool Link(U64 id,link::Reading& out) noexcept {
    for (const auto& l : links) if (l.id == id && l.at && l.reading.Measured() && Find(id)) { out = l.reading; return true; }
    return false;
}
bool PeerByHandle(U64 handle,U64& id,char* name,std::size_t size) noexcept {
    for (std::size_t i = 0; i < memberCount; ++i) {
        const auto& member = members[i];
        if (member.local || !member.id || !native::SameHandle(member.handle,handle)) continue;
        id = member.id;
        CopyName(name,size,member.name,sizeof(member.name));
        if (!name[0]) if (const auto* peer = peerTable.Find(member.id)) CopyName(name,size,peer->name,sizeof(peer->name));
        return true;
    }
    return false;
}
std::uint32_t PublishedLane() noexcept { return publishedLane; }
U64 PublishRevision() noexcept { return publishRevision; }
U64 Expedition() noexcept { return lobby.Expedition(); }
lineup::Room ShotRoom() noexcept {
    LobbyIdentity::Snapshot s{};
    if (!LobbyIdentity{}.Fetch(s)) return {};
    return {s.nativeLive ? s.expedition : s.master,s.owner,s.self};
}
lineup::Roster ShotRoster(U64 now) noexcept {
    lineup::Roster r;
    r.at = now; r.self = self; r.nonce = nonce;
    r.ready = rosterReady && transport.Ready();
    if (!rosterReady) return r;
    for (std::size_t i = 0; i < memberCount; ++i) {
        const auto& member = members[i];
        auto& actor = r.actors[r.count++]; actor.id = member.id;
        U64 handle = 0;
        if (!native::Actor(gameBase,member.actor,handle) || handle != member.handle) continue;
        const auto hp = native::ActorHp(gameBase,member.actor);
        std::uint8_t down = 0;
        const bool player = native::Actor(gameBase,member.actor,handle,true) && handle == member.handle;
        const bool knocked = player && native::Read(member.actor + 0x710,down) && down == 1;
        if (!native::Read(member.actor + 8,handle) || handle != member.handle) continue;
        actor.handle = handle;
        actor.out = knocked || (player && hp.valid && !hp.enemy && hp.handle == handle && !hp.hp);
    }
    return r;
}
void SendLineup(const lineup::Message& msg) noexcept {
    const auto room = ShotRoom();
    if (!room.Valid() || room.id != msg.room || room.self != self || room.owner != self ||
        msg.sender != self || msg.nonce != nonce || !rosterReady) return;
    const auto packet = lineup::Encode(msg);
    unsigned sent = 0;
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        bool ok = false;
        if (transport.Modern()) ok = transport.Send(members[i].id,packet.data(),packet.size(),Lane::Messages);
        if (transport.Legacy()) ok = transport.Send(members[i].id,packet.data(),packet.size(),Lane::Legacy) || ok;
        if (ok) ++sent;
    }
    app::Log("SETTLE_LINEUP_TX serial=%u trigger=%d count=%u sent=%u",msg.serial,msg.trigger,msg.order.count,sent);
}
void HoldKudosPeers(const kudos::Room& room) noexcept {
    if (room.expedition != resultPeers.expedition) nextAccept = 0;
    resultPeers = room;
}
void SendKudos(const kudos::Room& room, U64 to) noexcept {
    const unsigned sent = room.Broadcast({self,nonce,room.expedition,to},[](U64 id, const kudos::Buffer& packet) noexcept {
        bool ok = false;
        if (transport.Modern()) ok = transport.Send(id,packet.data(),packet.size(),Lane::Messages);
        if (transport.Legacy()) ok = transport.Send(id,packet.data(),packet.size(),Lane::Legacy) || ok;
        return ok;
    });
    app::Log("SETTLE_KUDOS_TX from=%llu to=%llu expedition=%llu sent=%u",self,to,room.expedition,sent);
}
void SendLoadout(const Loadout& mine) {
    if (!rosterReady || memberCount < 2 || !transport.Ready() || !self) { app::Log("LOADOUT_NOT_SENT roster=%u members=%zu",rosterReady?1U:0U,memberCount); return; }
    const auto bytes = loadout_wire::Encode(self,nonce,mine);
    unsigned sent = 0;
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        bool ok = false;
        if (transport.Modern()) ok = transport.Send(members[i].id,bytes.data(),bytes.size(),Lane::Messages) || ok;
        if (transport.Legacy()) ok = transport.Send(members[i].id,bytes.data(),bytes.size(),Lane::Legacy) || ok;
        sent += ok ? 1U : 0U;
    }
    ++loadoutsTx;
    app::Log("LOADOUT_SENT peers=%u bytes=%zu route_points=%zu",sent,bytes.size(),(bytes.size() - loadout_wire::Header) / loadout_wire::PointBytes);
}
bool PeerLoadout(U64 id,U64 since,Loadout& out) {
    for (const auto& item : loadouts) if (item.loadout.id == id && item.at && item.at >= since) { out = item.loadout; return true; }
    return false;
}
void SendTree(const std::string& json) {
    if (!rosterReady || memberCount < 2 || !transport.Ready() || !self) return;
    const auto bytes = tree_wire::Encode(self,nonce,json);
    if (bytes.empty()) return;
    unsigned sent = 0;
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        bool ok = false;
        if (transport.Modern()) ok = transport.Send(members[i].id,bytes.data(),bytes.size(),Lane::Messages) || ok;
        if (transport.Legacy()) ok = transport.Send(members[i].id,bytes.data(),bytes.size(),Lane::Legacy) || ok;
        sent += ok ? 1U : 0U;
    }
    app::Log("TREE_SENT peers=%u bytes=%zu",sent,bytes.size());
}
bool PeerTree(U64 id,U64 since,std::string& out) {
    for (const auto& item : trees) if (item.id == id && item.at && item.at >= since && TreeOk(item.json)) { out = item.json; return true; }
    return false;
}
U64 LoadoutRevision() noexcept { return loadoutRevision; }
TeamCounts Team() noexcept { return {teamTx,teamRx,teamUnmatched}; }
U64 Self() noexcept { return self; }
U64 Nonce() noexcept { return nonce; }
const Member* Local() noexcept { return self ? &localMember : nullptr; }
bool PeerLive(U64 id,U64 now) noexcept {
    const auto* peer = peerTable.Find(id);
    return rosterReady && Find(id) && peer && peer->lastAt && now >= peer->lastAt && now - peer->lastAt < PeerTimeoutMs;
}
void Samples(std::vector<Sample>& out,bool includeDeparted,U64 now) {
    out.clear();
    if (!self) return;
    Sample mine; mine.id = self; mine.local = true; mine.inParty = true; mine.hasTeam = true; mine.total = published; mine.hero = localMember.hero;
    CopyName(mine.name,sizeof(mine.name),localMember.name,sizeof(localMember.name)); out.push_back(mine);
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        const auto& member = members[i]; Sample sample; sample.hasTotals = false; sample.id = member.id; sample.inParty = rosterReady; sample.hero = member.hero;
        CopyName(sample.name,sizeof(sample.name),member.name,sizeof(member.name));
        if (auto* peer = peerTable.Find(member.id)) {
            sample.hasTotals = true; sample.hasTeam = peer->team; sample.total = peer->Effective(); sample.hintFight = peer->fight && now >= peer->lastAt && now - peer->lastAt < PeerTimeoutMs;
            sample.hintBaseline = peer->EffectiveBaseline(); sample.hintAgeMs = peer->fightAgeMs;
            // 断线超时的不再算在他报告的那场（跟本机走，免得一条 Boss 场一直开着）
            sample.lane = now >= peer->lastAt && now - peer->lastAt < PeerTimeoutMs ? peer->lane : kLaneFollow;
            if (sample.hero < 0) sample.hero = peer->hero;
            if (!sample.name[0]) CopyName(sample.name,sizeof(sample.name),peer->name,sizeof(peer->name));
            PeerSamples(*peer,sample,out); continue;
        }
        out.push_back(sample);
    }
    for (auto& peer : peerTable.peers) {
        if (!peer.id || peer.id == self || Find(peer.id)) continue;
        if (!includeDeparted) { peer.trailCount = 0; continue; }   // 不交的离队队友：换场记号作废
        Sample sample; sample.id = peer.id; sample.hasTeam = peer.team; sample.total = peer.Effective(); sample.inParty = false; sample.hero = peer.hero;
        CopyName(sample.name,sizeof(sample.name),peer.name,sizeof(peer.name)); PeerSamples(peer,sample,out);
    }
}
void PartyRows(std::vector<Row>& out) {
    out.clear();
    if (!self) return;
    if (!memberCount) { Row row; row.id = self; row.local = row.inParty = true; row.hero = localMember.hero; CopyName(row.name,sizeof(row.name),localMember.name,sizeof(localMember.name)); out.push_back(row); return; }
    for (std::size_t i = 0; i < memberCount; ++i) {
        Row row; row.id = members[i].id; row.local = members[i].local; row.inParty = rosterReady; row.hero = members[i].hero;
        CopyName(row.name,sizeof(row.name),members[i].name,sizeof(members[i].name));
        if (const auto* peer = peerTable.Find(row.id)) { if (!row.name[0]) CopyName(row.name,sizeof(row.name),peer->name,sizeof(peer->name)); if (row.hero < 0) row.hero = peer->hero; }
        out.push_back(row);
    }
}
Statistics Stats(U64 now) noexcept {
    int synced = 0;
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) {
        const auto* peer = peerTable.Find(members[i].id);
        if (peer && peer->lastAt && now >= peer->lastAt && now - peer->lastAt < PeerTimeoutMs) ++synced;
    }
    return {transport.messagesTx,transport.legacyTx,transport.messagesRx,transport.legacyRx,rejected,duplicates,peerTable.accepted,nativeCount,unresolved,synced,rosterReady,transport.Modern(),transport.Legacy()};
}
ui::Status Status(U64 now) {
    ui::Status result; const auto stats = Stats(now);
    result.installed = game::Ready() && !game::Stats().collectionDisabled;
    result.party = std::max(1,stats.members); result.synced = stats.synced;
    if (!game::Ready()) result.problem = TK("没能装上伤害统计，详见 DamageMeter.log。");
    else if (game::Stats().collectionDisabled) result.problem = TK("采集已暂停，详见 DamageMeter.log。");
    else if (!self) result.problem = TK("正在读取本机 Steam 身份。");
    return result;
}
void Close() {
    for (std::size_t i = 0; i < memberCount; ++i) if (!members[i].local) transport.Close(members[i].id);
    for (const auto& item : departed) if (item.id && !item.closed) transport.Close(item.id);
}
}

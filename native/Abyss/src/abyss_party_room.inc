// 永夜 party room glue (abyss_party_net.h): this screen's state goes out every frame, the room comes
// back as the View the settings screen draws. Steam names and avatars are uploaded here in one batch
// that is never waited on. The room only shows; the run still takes the owner's armed packet.
#include "abyss_party_net.h"

static bool gPartyRoomEnabled=true;                 // [Party] room=0 turns the room off
static bool gPartyInviteEnabled=true;               // [Party] invite=0: no invitation card or corner badge for teammates
static bool gPartyHostOpen=false;                   // teammate: the owner's 永夜 screen is up right now (its draft says open)
static bool gPartyChosenOpen=false;                 // teammate: the owner already confirmed 永夜; the room still reads until the run
static abyss_party::View gPartyView;
// 修改器投票: the room's ids and names stay known outside the Roundtable for the vote card.
static std::array<std::pair<abyss_coop::Id,std::string>,abyss_party::kMaxMembers> gPartyNames{};static int gPartyNameCount=0;
struct PartyLook{ImTextureID avatar{},name{};float nameW{},nameH{},nameEm{};};
static std::unordered_map<abyss_coop::Id,PartyLook> gPartyLooks;
static std::vector<abyss_party_net::Picture> gPartyPictures;   // fetched, waiting for the upload
static abyss_party_net::Suggest gPartyOwn;                     // this player's own wish
static std::array<abyss_party_net::Answer,abyss_party::kMaxMembers> gPartyAnswers{};static int gPartyAnswerCount=0;  // owner's answers
static abyss_party::Verdict gPartyOwnVerdict{};
static std::uint32_t gPartySerial=0;static std::uint64_t gPartyRng=0;static abyss_coop::Id gPartyLobby=0;static bool gPartyActive=false;

static std::uint32_t PartyRand(){gPartyRng^=gPartyRng<<13;gPartyRng^=gPartyRng>>7;gPartyRng^=gPartyRng<<17;return std::uint32_t(gPartyRng>>32);}
// The 深渊 page in the room: the owner's last curse page stays in its draft after it closes, so a
// teammate still reads those tiers until the armed packet takes over.
static bool gPartyCursePage=false;static shenyuan::Tiers gPartyCurseTiers{};static int gPartyCurseBrave=0;   // 勇敢举动 level on the owner's 深渊 page, 0 = off
static shenyuan::Bans gPartyCurseBans=shenyuan::kNoBans;   // and its 禁用
static int gPartyCursePush=0;   // and its 手动强度

// A teammate's 深渊 wish, worded like 永夜's against the owner's tier now.
static const char* CurseSuggestLine(const abyss_party_net::Suggest& g,int current){
    using namespace abyss_party;
    if(abyss_party_net::IsPlanWish(g)){   // a whole set from the 方案 library
        static const char* const kPlan[]={"试试这套","这套我熟","就这个了","换这套打","我的拿手方案","听我的，用这套"};
        return kPlan[g.quip%std::size(kPlan)];
    }
    if(g.seconded)return Pick(kSecond,g.quip);
    const unsigned q=g.quip>>1;
    if(shenyuan::kOptions[g.option].tiers==1)return g.target?Pick(kSwitchOn,q):Pick(kSwitchOff,q);
    if(g.target==current)return Pick(kSecond,g.quip);
    if(g.target>current)return g.target>=shenyuan::kOptions[g.option].tiers?Pick(kHarderMax,q):Pick(kHarder,q);
    return g.target==0?Pick(kEasierMax,q):Pick(kEasier,q);
}
static ImU32 PartyColour(abyss_coop::Id id){
    static const ImU32 kPalette[]={IM_COL32(142,96,196,255),IM_COL32(70,132,196,255),IM_COL32(190,92,92,255),IM_COL32(84,160,112,255),IM_COL32(196,150,66,255),IM_COL32(150,150,160,255)};
    std::uint64_t h=id*0x9E3779B97F4A7C15ull;return kPalette[(h>>59)%6];
}
static void CurseSuggestPlan(const shenyuan::Tiers& tiers,const std::string& name){   // a set from the library, one wish
    auto& o=gPartyOwn;
    o.quip=std::uint8_t(PartyRand());
    if(++gPartySerial==0)++gPartySerial;
    o.curse=true;o.option=shenyuan::kOptionCount;o.target=0;o.seconded=0;o.serial=gPartySerial;o.plan=tiers;o.planName=name;gPartyOwnVerdict={};
}
static void CurseSuggest(int option,int target){
    auto& o=gPartyOwn;
    o.plan={};o.planName.clear();
    if(option<0){o.option=-1;o.target=0;o.serial=0;o.seconded=0;o.curse=true;gPartyOwnVerdict={};return;}
    if(!(o.curse&&o.option==option&&o.serial&&gPartyOwnVerdict==abyss_party::Verdict::None))o.quip=std::uint8_t(PartyRand());
    if(++gPartySerial==0)++gPartySerial;
    o.curse=true;o.option=option;o.target=target;o.seconded=0;o.serial=gPartySerial;gPartyOwnVerdict={};
}

// Renderer init: the settings screen's room callbacks. Serials start at a random point so an answer
// to an earlier session's suggestion never matches a new one.
static void PartyRoomBindUi(){
    if(!gPartyRoomEnabled)return;
    if(!gPartyRng)gPartyRng=(GetTickCount64()*0x9E3779B97F4A7C15ull)^(std::uint64_t(GetCurrentProcessId())<<32)|1;
    if(!gPartySerial)gPartySerial=PartyRand()|1;
    gCore.ui.onSuggest=[](int option,int target,uint64_t seconded){
        auto& o=gPartyOwn;
        if(option<0){o.option=-1;o.target=0;o.serial=0;o.seconded=0;o.curse=false;gPartyOwnVerdict={};return;}
        // Holding the same row keeps its line; a new row (or after an answer) draws a new one.
        if(!(!o.curse&&o.option==option&&o.serial&&gPartyOwnVerdict==abyss_party::Verdict::None))o.quip=std::uint8_t(PartyRand());
        if(++gPartySerial==0)++gPartySerial;
        o.curse=false;o.option=option;o.target=target;o.seconded=seconded;o.serial=gPartySerial;gPartyOwnVerdict={};
    };
    gCore.ui.onPoke=[]{++gPartyOwn.pokes;};
    gCore.sy.onSuggest=CurseSuggest;
    gCore.sy.onSuggestPlan=CurseSuggestPlan;
    gCore.sy.onPoke=[]{++gPartyOwn.pokes;};
    gCore.sy.onVerdict=[](uint64_t member,uint32_t serial,bool accept){gCore.ui.onVerdict(member,serial,accept);};
    gCore.ui.onVerdict=[](uint64_t member,uint32_t serial,bool accept){
        int i=0;while(i<gPartyAnswerCount&&gPartyAnswers[i].member!=member)++i;
        if(i==gPartyAnswerCount){
            if(gPartyAnswerCount==int(gPartyAnswers.size())){std::rotate(gPartyAnswers.begin(),gPartyAnswers.begin()+1,gPartyAnswers.end());i=gPartyAnswerCount-1;}
            else ++gPartyAnswerCount;
        }
        gPartyAnswers[i]={member,serial,accept?abyss_party::Verdict::Accepted:abyss_party::Verdict::Rejected};
        Log("ABYSS_PARTY_ROOM_ANSWER|steam=%llu|serial=%u|accept=%u",static_cast<unsigned long long>(member),serial,unsigned(accept));
    };
}

static void PartyRoomUpload(){
    for(auto& pic:abyss_party_net::net.TakePictures())gPartyPictures.push_back(std::move(pic));
    if(gPartyPictures.empty()||!gCore.ready)return;
    std::vector<SpriteBank::RgbaItem> items;
    auto key=[](const abyss_party_net::Picture& p){char k[64];sprintf_s(k,"PARTY_%s_%llu",p.avatar?"AVATAR":"NAME",static_cast<unsigned long long>(p.id));return std::string(k);};
    for(const auto& p:gPartyPictures)items.push_back({key(p),UINT(p.image.w),UINT(p.image.h),p.image.rgba.data()});
    LARGE_INTEGER t0{},t1{},f{};QueryPerformanceCounter(&t0);
    if(!gCore.sprites.AddRgbaAsync(items,gDevice,gQueue,gCore.heap)){
        if(gCore.sprites.error.empty())return;   // the previous batch is still copying: next frame
        Log("ABYSS_PARTY_ROOM_TEXTURES_FAILED|error=%s|count=%zu",gCore.sprites.error.c_str(),items.size());
        gPartyPictures.clear();return;
    }
    QueryPerformanceCounter(&t1);QueryPerformanceFrequency(&f);
    for(const auto& p:gPartyPictures){
        const Sprite& sp=gCore.sprites.Get(key(p).c_str());if(!sp)continue;
        auto& look=gPartyLooks[p.id];
        if(p.avatar)look.avatar=sp.tex;
        else{look.name=sp.tex;look.nameW=float(p.image.w);look.nameH=float(p.image.h);look.nameEm=float(p.image.em);}
    }
    Log("ABYSS_PARTY_ROOM_TEXTURES|count=%zu|record_ms=%.3f|cpu_wait=0|error=%s",items.size(),double(t1.QuadPart-t0.QuadPart)*1000.0/double(f.QuadPart),
        gCore.sprites.error.empty()?"none":gCore.sprites.error.c_str());   // a full heap keeps what fit
    gPartyPictures.clear();
}

// The 深渊 page: members (owner first), pending 深渊 wishes, and for a teammate the owner's tiers.
struct PartyAnswers{const abyss_party_net::Answer* a;int n;};
static PartyAnswers answerSource(const abyss_party_net::Draft& d,const abyss_party_net::Snapshot& s,bool sOwner){
    return sOwner?PartyAnswers{d.answers.data(),d.answerCount}:PartyAnswers{s.draft.answers.data(),s.draft.answerCount};
}
static void PartyRoomCursePage(const abyss_party_net::Snapshot& s,bool active,bool sOwner,PartyAnswers answers){
    auto& sy=gCore.sy;
    sy.party.clear();sy.suggestions.clear();
    if(!active)return;
    const int n=std::clamp(s.party.count,0,int(abyss_party::kMaxMembers));
    std::vector<int> order;
    for(int i=0;i<n;++i)if(s.party.members[i]==s.party.owner)order.push_back(i);
    for(int i=0;i<n;++i)if(s.party.members[i]!=s.party.owner)order.push_back(i);
    if(!sOwner){
        const auto c=abyss_coop::runtime.Read().packet;
        if(s.draft.curse){sy.hostBrave=s.draft.brave;sy.hostBans=s.draft.brave?s.draft.bans:shenyuan::kNoBans;if(!s.draft.brave){sy.tiers=s.draft.tiers;sy.push=s.draft.push;}}
        else if(c.curse.on&&c.stage!=abyss_coop::Stage::Off){sy.hostBrave=c.curse.brave?std::max(1,c.curse.Level()):0;sy.hostBans=shenyuan::kNoBans;if(!c.curse.brave){sy.tiers=c.curse.tiers;sy.push=c.curse.Push();}}
        else{sy.hostBrave=0;sy.hostBans=shenyuan::kNoBans;}
        const bool mine=gPartyOwn.curse&&gPartyOwn.option>=0&&gPartyOwn.serial&&gPartyOwnVerdict==abyss_party::Verdict::None;
        sy.ownOption=mine?gPartyOwn.option:-1;sy.ownTier=mine?gPartyOwn.target:0;
    }
    for(int k=0;k<int(order.size());++k){
        const int i=order[k];const auto id=s.party.members[i];const bool self=id==s.party.self;
        const auto& g=self?gPartyOwn:s.suggest[i];
        std::string status=id==s.party.owner?(self?"房主（你）":"房主"):(self?"你":"队友");
        if(id!=s.party.owner&&!self&&g.curse&&g.open&&g.focus>=0&&g.focus<shenyuan::kOptionCount)status=std::string("在看 ")+shenyuan::kOptions[g.focus].name;
        ShenyuanUI::Member m{s.names[i].empty()?std::string("队友"):s.names[i],status,PartyColour(id)};
        m.self=self;   // the owner's cursor shows on a teammate's page; its draft names the 深渊 page's focus
        m.focus=id==s.party.owner?(!self&&s.draft.curse&&s.draft.open?s.draft.focus:-1):(g.curse&&g.open?g.focus:-1);
        if(const auto it=gPartyLooks.find(id);it!=gPartyLooks.end()){   // Steam picture and the name strip (the page's fonts are subsets)
            m.avatar=it->second.avatar;m.nameTex=it->second.name;m.nameW=it->second.nameW;m.nameH=it->second.nameH;m.nameEm=it->second.nameEm;
        }
        sy.party.push_back(std::move(m));
        if(id==s.party.owner||!g.curse||g.option<0||g.option>shenyuan::kOptionCount||!g.serial)continue;
        bool answered=false;
        for(int a=0;a<answers.n;++a)if(answers.a[a].member==id&&answers.a[a].serial==g.serial)answered=answered||answers.a[a].verdict!=abyss_party::Verdict::None;
        if(answered)continue;
        const bool plan=abyss_party_net::IsPlanWish(g);
        sy.suggestions.push_back({k,g.option,g.target,CurseSuggestLine(g,plan?0:sy.tiers[g.option]),id,g.serial,g.plan,g.planName});
    }
}

// 修改器投票: face and name of any room member (silhouette until Steam's picture arrives).
static abyss_party::Member PartyMemberLook(abyss_coop::Id id,bool self){
    abyss_party::Member m{};m.id=id;m.self=self;
    for(int i=0;i<gPartyNameCount;++i)if(gPartyNames[i].first==id)m.name=gPartyNames[i].second;
    if(const auto it=gPartyLooks.find(id);it!=gPartyLooks.end()){
        m.avatar=it->second.avatar;m.nameTex=it->second.name;m.nameW=it->second.nameW;m.nameH=it->second.nameH;m.nameEm=it->second.nameEm;
    }
    return m;
}

// Every frame before the screen is built. `hub`: at the Roundtable, where the settings screen lives.
static void PartyRoomFrame(const abyss_coop::State& coop,bool hub){
    if(!gPartyRoomEnabled){gCore.ui.party=nullptr;gPartyHostOpen=false;gCore.sy.party.clear();gCore.sy.suggestions.clear();return;}
    const bool owner=coop.party.GetRole()==abyss_coop::Role::Host;
    const bool cursePage=gCore.sy.Visible();
    const bool screen=gCore.ui.Visible()||cursePage;
    const int focus=cursePage?gCore.sy.FocusOption():screen?gCore.ui.FocusIndex():-1;
    if(screen&&owner){gPartyCursePage=cursePage;if(cursePage){gPartyCurseTiers=gCore.sy.tiers;gPartyCurseBrave=gCore.sy.brave?gCore.sy.BraveLevelNow():0;gPartyCurseBans=gCore.sy.braveBans;gPartyCursePush=gCore.sy.Push();}}
    abyss_party_net::Draft d;d.open=owner&&screen;d.focus=d.open?focus:-1;d.layers=gCore.ui.layers;
    d.curse=gPartyCursePage;d.tiers=gPartyCurseTiers;d.brave=gPartyCursePage?gPartyCurseBrave:0;d.bans=d.brave?gPartyCurseBans:shenyuan::kNoBans;d.push=d.curse&&!d.brave?gPartyCursePush:0;
    const auto inRoom=[&](abyss_coop::Id id){return std::find(coop.party.members.begin(),coop.party.members.begin()+std::clamp(coop.party.count,0,6),id)!=coop.party.members.begin()+std::clamp(coop.party.count,0,6);};
    for(int i=0;i<gPartyAnswerCount;++i)if(inRoom(gPartyAnswers[i].member))d.answers[d.answerCount++]=gPartyAnswers[i];
    abyss_party_net::net.SetHosting(owner&&hub&&!gRun.active,d);
    gPartyOwn.open=screen;gPartyOwn.focus=focus;
    if(screen&&gPartyOwn.curse!=cursePage&&gPartyOwn.option<0)gPartyOwn.curse=cursePage;   // which table its focus names
    abyss_party_net::net.SetOwn(gPartyOwn);
    const auto s=abyss_party_net::net.Read();
    gPartyNameCount=std::clamp(s.party.count,0,int(abyss_party::kMaxMembers));
    for(int i=0;i<gPartyNameCount;++i)gPartyNames[i]={s.party.members[i],s.names[i]};
    if(s.party.lobby!=gPartyLobby){   // another room: earlier wishes and answers do not carry over
        gPartyLobby=s.party.lobby;gPartyOwn.option=-1;gPartyOwn.target=0;gPartyOwn.serial=0;gPartyOwn.seconded=0;gPartyOwnVerdict={};gPartyAnswerCount=0;
    }
    const bool sOwner=s.party.GetRole()==abyss_coop::Role::Host;
    if(!sOwner&&gPartyOwn.serial){
        const auto before=gPartyOwnVerdict;
        for(int k=0;k<s.draft.answerCount;++k)if(s.draft.answers[k].member==s.party.self&&s.draft.answers[k].serial==gPartyOwn.serial)gPartyOwnVerdict=s.draft.answers[k].verdict;
        // the 深渊 page tells its teammate how the host answered (永夜's page shows it on the row)
        if(before==abyss_party::Verdict::None&&gPartyOwnVerdict!=abyss_party::Verdict::None&&gPartyOwn.curse&&gCore.sy.Visible())
            gCore.sy.Notice(gPartyOwnVerdict==abyss_party::Verdict::Accepted?"房主采纳了你的建议":"房主驳回了你的建议",gPartyOwnVerdict!=abyss_party::Verdict::Accepted);
    }
    // The screen's own host/teammate mode (the native session role) must agree with the Steam room.
    // After the owner confirms, teammates can still open the room to look and point until the run starts.
    const bool active=s.ready&&hub&&!gRun.active&&sOwner==!gCore.ui.client&&(sOwner||s.draftFresh);
    const bool hostOpen=active&&!sOwner&&s.draft.open&&!gCore.ui.partyChosen;
    const bool chosenOpen=active&&!sOwner&&gCore.ui.partyChosen;
    if(chosenOpen!=gPartyChosenOpen){
        gPartyChosenOpen=chosenOpen;
        Log("ABYSS_PARTY_CHOSEN_ROOM|open=%u|members=%d|own_screen=%u",unsigned(chosenOpen),s.party.count,unsigned(screen));
    }
    if(hostOpen!=gPartyHostOpen){
        gPartyHostOpen=hostOpen;
        Log("ABYSS_PARTY_HOST_SCREEN|open=%u|members=%d|own_screen=%u",unsigned(hostOpen),s.party.count,unsigned(screen));
    }
    auto& v=gPartyView;
    if(active){
        v.active=true;v.count=s.party.count;
        const auto* answers=sOwner?d.answers.data():s.draft.answers.data();const int answerCount=sOwner?d.answerCount:s.draft.answerCount;
        for(int i=0;i<v.count;++i){
            auto& m=v.members[i];m={};
            const auto id=s.party.members[i];
            m.id=id;m.host=id==s.party.owner;m.self=id==s.party.self;m.name=s.names[i];
            if(const auto it=gPartyLooks.find(id);it!=gPartyLooks.end()){
                m.avatar=it->second.avatar;m.nameTex=it->second.name;m.nameW=it->second.nameW;m.nameH=it->second.nameH;m.nameEm=it->second.nameEm;
            }
            const auto& g=m.self?gPartyOwn:s.suggest[i];
            m.focus=g.curse?-1:g.focus;m.pokes=g.pokes;   // 深渊 wishes go to the 深渊 page below
            if(g.option>=0&&g.serial&&!g.curse){m.option=g.option;m.target=g.target;m.serial=g.serial;m.quip=g.quip;m.seconded=g.seconded;}
            if(m.host)m.focus=m.self?focus:s.draft.open?s.draft.focus:-1;
            for(int k=0;k<answerCount;++k)if(answers[k].member==id&&answers[k].serial==m.serial&&m.serial)m.verdict=answers[k].verdict;
        }
        if(!sOwner)gCore.ui.layers=s.draft.layers;   // the owner's live screen, shown only
    }else v={};
    PartyRoomCursePage(s,active,sOwner,answerSource(d,s,sOwner));
    gCore.ui.party=active?&v:nullptr;
    if(active!=gPartyActive){
        gPartyActive=active;
        Log("ABYSS_PARTY_ROOM_SCREEN|active=%u|role=%s|members=%d|draft_seen=%u|draft_fresh=%u|draft_open=%u",unsigned(active),
            abyss_coop::RoleName(s.party.GetRole()),s.party.count,unsigned(s.draftSeen),unsigned(s.draftFresh),unsigned(s.draft.open));
    }
    static std::uint32_t loggedSerial=0,loggedPokes=0;static ULONGLONG loggedAt=0;
    if((gPartyOwn.serial!=loggedSerial||gPartyOwn.pokes!=loggedPokes)&&GetTickCount64()-loggedAt>=1000){
        loggedSerial=gPartyOwn.serial;loggedPokes=gPartyOwn.pokes;loggedAt=GetTickCount64();
        Log("ABYSS_PARTY_ROOM_OWN|option=%d|target=%d|serial=%u|seconded=%llu|pokes=%u",gPartyOwn.option,gPartyOwn.target,gPartyOwn.serial,
            static_cast<unsigned long long>(gPartyOwn.seconded),gPartyOwn.pokes);
    }
    PartyRoomUpload();
}

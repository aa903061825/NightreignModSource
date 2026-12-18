// LAN invitations glue (abyss_lan_net.h, abyss_lan_ui.inc): the worker's snapshot becomes the View
// the 邀请队友 list and the invitation card draw, and their 邀请 / 接受 go back to the worker. Names
// and avatars ride the party room's upload. Only a game started in LAN compatibility mode runs it.
#include "abyss_lan_net.h"

static abyss_lan::View gLanView;   // switches and keys: next to the invitation key in dll_main.cpp

static void LanStart(){   // gLanRunning is settled in LoadConfig, before any hook reads it
    Log("ABYSS_LAN_CONFIG|enabled=%u|lan_launch=%u|running=%u|panel_key=%s|accept_key=%s|pad=L3+R3|native_invite=%u",unsigned(gLanEnabled),
        unsigned(abyss_lan_net::Net::LanLaunch()),unsigned(gLanRunning),gLanPanelKey,gInviteKey,unsigned(abyss_lan_native::state.wanted.load()));
    if(gLanRunning)abyss_lan_net::net.Start(Log);
}

// Every frame before the screen is built. `hub`: at the Roundtable.
static void LanFrame(bool hub){
    if(!gLanRunning)return;
    const auto s=abyss_lan_net::net.Read();
    for(auto& pic:abyss_lan_net::net.TakePictures())gPartyPictures.push_back(std::move(pic));
    PartyRoomUpload();   // returns at once while the previous batch is still copying
    auto look=[](abyss_party::Member& m,abyss_lan::Id id,const std::string& name){
        m={};m.id=id;m.name=name;
        if(const auto it=gPartyLooks.find(id);it!=gPartyLooks.end()){
            m.avatar=it->second.avatar;m.nameTex=it->second.name;m.nameW=it->second.nameW;m.nameH=it->second.nameH;m.nameEm=it->second.nameEm;
        }
    };
    auto& v=gLanView;
    v.panel={};
    v.panel.lan=s.lan;v.panel.ready=s.ready&&hub&&!gRun.active;v.panel.roomCount=s.roomCount;v.panel.count=s.count;
    for(int i=0;i<s.count;++i){
        auto& p=v.panel.peers[i];const auto& r=s.rows[i];
        look(p.who,r.id,r.name);p.state=r.state;p.left=r.left;p.error=r.error;
    }
    // The card waits while one of our own screens or a departure is up; a join in progress still shows.
    const bool quiet=gCore.ui.Visible()||gCore.ui.HandoffActive()||gCore.ui.LeaveActive()||gCore.ui.DepartActive()||
        gCore.ui.ResultActive()||gCore.ui.RankPageActive()||gRun.active;
    v.card={};
    if(s.stage!=abyss_lan::CardStage::None&&!(quiet&&s.stage==abyss_lan::CardStage::Invited)){
        v.card.stage=s.stage;look(v.card.from,s.from,s.fromName);v.card.serial=s.serial;v.card.left=s.left;v.card.error=s.error;
    }
    v.pad=gInvitePadHints;v.key=gInviteKey;
    static bool loggedLan=false,loggedReady=false;
    if(s.lan!=loggedLan||v.panel.ready!=loggedReady){
        loggedLan=s.lan;loggedReady=v.panel.ready;
        Log("ABYSS_LAN_STATE|lan=%u|ready=%u|hub=%u|room=%llu|room_count=%d|peers=%d",unsigned(s.lan),unsigned(v.panel.ready),unsigned(hub),
            static_cast<unsigned long long>(s.room),s.roomCount,s.count);
    }
}

// After the frame: the list's 邀请 and the card's 接受.
static void LanAfterFrame(){
    if(!gLanRunning)return;
    if(std::uint64_t id=0;gCore.ui.TakeLanInvite(id)){abyss_lan_net::net.Invite(id);Log("ABYSS_LAN_UI_INVITE|target=%llu",static_cast<unsigned long long>(id));}
    if(gCore.ui.TakeLanAccept()){abyss_lan_net::net.Accept();Log("ABYSS_LAN_UI_ACCEPT|from=%llu|pad=%u",static_cast<unsigned long long>(gLanView.card.from.id),unsigned(gInvitePadHints));}
    static bool open=false;
    if(gCore.ui.LanPanelOpen()!=open){
        open=gCore.ui.LanPanelOpen();
        Log("ABYSS_LAN_PANEL|open=%u|ready=%u|peers=%d|room_count=%d",unsigned(open),unsigned(gLanView.panel.ready),gLanView.panel.count,gLanView.panel.roomCount);
        if(open){gWindowInput.DiscardPresses();if(oClipCursor)oClipCursor(nullptr);}
    }
    gLanOwnsInput=open;
    // L3+R3 is read from a Steam-managed pad only while something answers it.
    gLanListening=open||gCore.ui.LanCardShown()||gLanView.panel.ready;
}

// Offline production UI: actual Frame input routing and draw-list generation.
// No game, input hooks, window, save path, or GPU device is created.
#include <cstring>
#include <fstream>
#include <vector>
#include <windows.h>
#include <iostream>
#include <stdexcept>
#include <cmath>
#include <algorithm>
#include "../src/forge_ui.h"
#include "gfx_dx12.h"
#include "abyss_ui.h"
#include "abyss_rank.h"
struct AbyssUiFixtureAccess {
    static unsigned Reasons(const AbyssUI& u){return u.voteReasons_;}
    static const auto& Presets(const AbyssUI& u){return u.presets_;}
    static float Shown(const AbyssUI& u,int i){return u.shown_[i];}
    static const auto& Notice(const AbyssUI& u,int i){return u.presetNotice_[i];}
    static bool Pad(const AbyssUI& u){return u.padHints_;}
    static int Tab(const AbyssUI& u){return u.tab_;}
    static int Focus(const AbyssUI& u){return u.focus_;}
    static bool Dialog(const AbyssUI& u){return u.dialog_;}
    static const std::string& Failure(const AbyssUI& u){return u.commitFailure_;}
    static const auto& Items(AbyssUI& u){u.BuildTabs();return u.tabItems_;}
    static float DepartureLife(const AbyssUI& u){return u.departLife_;}
    static float ResultLife(const AbyssUI& u){return u.resultLife_;}
    static void Save(AbyssUI& u){u.Save();}
};
static int checks=0;
static void Check(bool p,const char* text){++checks;if(!p)throw std::runtime_error(text);}
// The forge menu's switch and 命运武器's pick panel (forge_ui.h)
static void TestForgeUi() {
    const ImVec2 screen{1920, 1080}; UiInput none{};
    {
        forgeui::Switch s; forge_switch_abi::View v{}; v.serial = 5; std::uint32_t on = 9;
        const auto run = [&](const UiInput& in, bool fresh = true, bool blocked = false) { Sleep(20); return s.Update(v, fresh, blocked, in, screen); };
        for (int i = 0; i < 12; ++i) run(none);
        Check(s.Up() && !s.TakeFlip(on), "forge switch quiet");
        UiInput key{}; key.forgeKey = true; run(key); Check(s.TakeFlip(on) == 5 && on == 1 && !s.TakeFlip(on), "forge switch key on");
        v.on = 1; run(none); UiInput pad{}; pad.forgePad = pad.padUsed = true; run(pad); Check(s.TakeFlip(on) == 5 && on == 0, "forge switch pad off");
        UiInput click{}; click.click = true; click.mouse = {220, 800}; run(click); Check(s.TakeFlip(on) == 5, "forge switch click");
        click.mouse = {220, 700}; run(click); Check(!s.TakeFlip(on), "forge switch click on the grid");
        for (int i = 0; i < 12; ++i) run(key, true, true); Check(!s.Up() && !s.TakeFlip(on), "forge switch under a screen");
        for (int i = 0; i < 3; ++i) run(key, false); Check(!s.Up() && !s.TakeFlip(on), "forge switch menu gone");
    }
    {
        forgeui::Pick p; fate_reroll_abi::View v{}; v.serial = 3; v.version = 1; v.shown = 1; v.left = 2; std::uint32_t slot = 9;
        for (int i = 0; i < 3; ++i) { v.affix[i] = 8100102u + 100u * unsigned(i); strcpy_s(v.name[i], "x"); }
        const auto run = [&](const UiInput& in, bool fresh = true, bool blocked = false) { Sleep(20); return p.Update(v, fresh, blocked, in, screen); };
        UiInput ok{}, down{}, up{}, back{}; ok.confirm = down.down = up.up = back.back = true;
        run(ok); Check(p.Owns() && !p.TakePick(slot), "pick: a held press does not roll");
        for (int i = 0; i < 20; ++i) run(none);
        run(down); run(down); Check(p.Selected() == 2, "pick down"); run(down); Check(p.Selected() == forgeui::Pick::kGiveUp, "pick down to give up"); run(down); Check(p.Selected() == 0, "pick wraps"); run(up); run(up); Check(p.Selected() == 2, "pick up");
        UiInput f{}; f.commit = true; run(f); Check(p.TakePick(slot) == 3 && slot == 2 && !p.TakePick(slot), "pick sent once by F"); run(ok); Check(!p.TakePick(slot), "pick waits for the answer");
        v.version = 2; v.rolls = 1; v.rolled = 3; v.left = 1; run(none); Check(!p.Done() && p.Selected() == 2, "pick one more");
        UiInput mouse{}; mouse.click = mouse.mouseMoved = true; mouse.mouse = {960, forgeui::Pick::kTop + forgeui::Pick::kStep + 30}; run(mouse); Check(p.TakePick(slot) == 3 && slot == 1, "pick click");
        v.version = 3; v.rolls = 2; v.rolled = 2; v.left = 0; run(none); Check(p.Done(), "pick last"); run(ok); Check(p.TakePick(slot) == 3 && slot == fate_reroll_abi::Back, "result closed");
        run(none, false); Check(!p.Owns(), "pick gone");
        v = fate_reroll_abi::View{}; v.serial = 4; v.version = 9; v.shown = v.left = 1; v.locked = 1; for (int i = 0; i < 20; ++i) run(none); Check(p.Selected() == 1, "locked slot skipped");
        run(up); Check(p.Selected() == forgeui::Pick::kGiveUp, "up from the first open slot"); run(down); Check(p.Selected() == 1, "locked slot stepped over"); mouse.mouse = {960, forgeui::Pick::kTop + 30}; run(mouse); Check(!p.TakePick(slot), "locked slot click");
        run(none, true, true); Check(!p.Owns(), "pick under a screen"); run(back, true, true); Check(!p.TakePick(slot), "covered pick takes nothing");
        for (int i = 0; i < 24; ++i) run(none); run(back); Check(p.TakePick(slot) == 4 && slot == fate_reroll_abi::Back, "pick back");
        const auto reopen = [&](std::uint32_t serial, std::uint32_t locked) { v.serial = serial; ++v.version; v.locked = locked; for (int i = 0; i < 24; ++i) run(none); };
        v.left = 2; reopen(5, 0); run(up); run(ok); Check(p.TakePick(slot) == 5 && slot == fate_reroll_abi::Skip, "give up by key");
        reopen(6, 0); mouse.mouse = {960, forgeui::Pick::kBtnY + 20}; run(mouse); Check(p.TakePick(slot) == 6 && slot == fate_reroll_abi::Skip, "give up by click");
        ++v.version; v.left = 1; run(none); Check(!p.Done() && p.Owns(), "one given up, one to go"); run(ok); Check(p.TakePick(slot) == 6 && slot == fate_reroll_abi::Skip, "the answer frees the next press");
        reopen(9, 0); mouse.mouse = {forgeui::Pick::kL + 20, forgeui::Pick::kBtnY + 20}; run(mouse); Check(!p.TakePick(slot), "beside the button");
        reopen(7, 7); Check(p.Selected() == forgeui::Pick::kGiveUp, "all locked: give up"); run(back); Check(p.TakePick(slot) == 7 && slot == fate_reroll_abi::Back, "all locked closes");
        reopen(8, 0); mouse.mouse = {960, forgeui::Pick::kKeysCy}; run(mouse); Check(!p.TakePick(slot), "key guide not drawn yet");
    }
    {   // the weapon pictures: a pack of two, then the same one damaged
        const auto write = [](const std::vector<unsigned char>& d) { std::ofstream f(L"weapons-test.pak", std::ios::binary); f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size())); };
        std::vector<unsigned char> body(1024, 0); const unsigned char red[4] = {200, 10, 20, 255}; memcpy(&body[7 * 4], red, 4);
        for (unsigned y = 0; y < weapon_art::kSize; ++y) { body.push_back(y == 5 ? 30 : 0); body.push_back(y == 5 ? 3 : 0); if (y == 5) body.insert(body.end(), 3, 7); }
        const auto pack = [&](std::uint32_t first, std::uint32_t second, std::uint32_t size) {
            std::vector<unsigned char> d{'A', 'W', 'P', 'I'}; const auto u = [&](std::uint32_t v) { for (int k = 0; k < 4; ++k) d.push_back((unsigned char)(v >> (8 * k))); };
            u(1); u(2); u(weapon_art::kSize); u(first); u(40); u(size); u(second); u(40 + std::uint32_t(body.size())); u(size); d.insert(d.end(), body.begin(), body.end()); d.insert(d.end(), body.begin(), body.end()); return d; };
        const auto size = std::uint32_t(body.size()); weapon_art::Pack w; std::vector<unsigned char> px;
        write(pack(10, 20, size)); Check(w.Open(L"weapons-test.pak") && w.Count() == 2 && w.Has(20) && !w.Has(15), "weapon pictures open");
        const size_t at = (5 * weapon_art::kSize + 30) * 4;
        Check(w.Read(20, px) && px.size() == weapon_art::kSize * weapon_art::kSize * 4 && !memcmp(&px[at], red, 4) && !memcmp(&px[at + 8], red, 4) && !px[at + 12 + 3] && !px[3], "weapon picture pixels");
        Check(!w.Read(15, px), "weapon picture unknown");
        write(pack(20, 10, size)); Check(!w.Open(L"weapons-test.pak") && !w.Count(), "weapon pictures out of order");
        write(pack(10, 20, size + 1)); Check(!w.Open(L"weapons-test.pak"), "weapon pictures past the end");
        auto cut = pack(10, 20, size); cut[40 + 1024 + 10] = 159; write(cut); Check(w.Open(L"weapons-test.pak") && !w.Read(10, px) && w.Read(20, px), "weapon picture row past the edge");
        DeleteFileW(L"weapons-test.pak"); Check(!w.Open(L"weapons-test.pak"), "weapon pictures absent");
    }
    for (size_t i = 1; i < std::size(forgeui::kAffixNames); ++i) Check(forgeui::kAffixNames[i - 1].id < forgeui::kAffixNames[i].id, "affix names sorted");
}
int main(int argc,char** argv){
 try {
    ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.LogFilename=nullptr;
    io.DisplaySize={1920,1080};io.DeltaTime=1.f/60;ImFont* f=io.Fonts->AddFontDefault();
    unsigned char* pixels=nullptr;int width=0,height=0;io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);io.Fonts->SetTexID(1);
    SpriteBank empty;AbyssUI u;int commits=0;abyss::Layers submitted{};
    TestForgeUi();
    HudState card{};
    card.vote.stage=1;card.vote.reasons=eldennr::coop_guard_abi::Reserved6;
    UiInput noInput{};
    u.PresentVote(card.vote,noInput,.1f,nullptr,io.DisplaySize);
    Check(AbyssUiFixtureAccess::Reasons(u)==card.vote.reasons,"peer reason on displayed card");
    u.PresentVote({},noInput,.016f,nullptr,io.DisplaySize);
    Check(AbyssUiFixtureAccess::Reasons(u)==card.vote.reasons,"peer reason through fade");
    card.vote.reasons=eldennr::coop_guard_abi::Reserved1;
    u.PresentVote(card.vote,noInput,.1f,nullptr,io.DisplaySize);
    Check(AbyssUiFixtureAccess::Reasons(u)==card.vote.reasons,"second subject has own reason");
    u=AbyssUI{};
    SortieState native{};native.visible=true;native.nighterReady=true;native.deepNightConfirmed=true;
    native.nativeEntry=true;native.nativeCount=10;native.nativeSel=9;native.nativeSelectedId=3000;
    UiInput nativeConfirm{};nativeConfirm.confirm=true;
    u.FrameSortie(native,nativeConfirm,1.f/60,nullptr,io.DisplaySize);
    Check(!u.Visible()&&!u.SortieFocused(),"native row confirmation echoed into overlay fallback");
    auto reset=[&](){u=AbyssUI{};u.Init(&empty,f,f,L"");u.Open();u.DebugSkipIntro();u.onCommit=[&](const auto& l){++commits;submitted=l;return true;};};
    auto frame=[&](const UiInput& in){ImGui::NewFrame();u.Frame(in,1.f/60,ImGui::GetForegroundDrawList(),io.DisplaySize);ImGui::Render();};
    reset();UiInput pad{};pad.padActive=true;frame(pad);Check(AbyssUiFixtureAccess::Pad(u),"controller hints missing without edit event");
    reset();const auto& groups=AbyssUiFixtureAccess::Items(u);std::array<int,abyss::kOptionCount> occurrences{};
    Check(groups.size()==3&&groups[2].size()==4,"preset category missing");
    for(std::size_t g=0;g<2;++g)for(int i:groups[g]){Check(int(abyss::kOptions[i].category)==int(g),"category order mismatch");++occurrences[i];}
    for(int n:occurrences)Check(n==1,"option missing/duplicated in UI");
    {
        wchar_t dir[MAX_PATH]{},path[MAX_PATH]{};
        Check(GetCurrentDirectoryW(MAX_PATH,dir)>0 && GetTempFileNameW(dir,L"yyb",0,path)!=0,"preference fixture path");
        reset();u.SetStoragePath(path);
        u.layers[0]=63;u.layers[1]=64;u.layers[2]=99;u.layers[3]=100;u.layers[8]=-10;u.layers[18]=1;
        const auto expected=u.layers;AbyssUiFixtureAccess::Save(u);
        u.layers={};u.SetStoragePath(path);
        Check(u.layers==expected,"100-layer preferences did not survive save/load");
        u.SetStoragePath(L"");Check(DeleteFileW(path)!=0,"preference fixture cleanup");
    }
    for(std::size_t i=0;i<abyss::kOptionCount;++i){
        reset();u.DebugSetFocus(int(i));UiInput right{};right.right=true;frame(right);
        Check(u.layers[i]==1,"right input changed incorrect layer");
        for(std::size_t j=0;j<u.layers.size();++j)if(j!=i)Check(u.layers[j]==0,"editing touched different protocol index");
        UiInput clear{};clear.reset=true;frame(clear);Check(u.layers[i]==0,"reset failed");
        if(abyss::kOptions[i].cap>1||abyss::kOptions[i].boostCap>0){
            for(int n=0;n<abyss::MaxLayer(i)+5;++n)frame(right);
            Check(u.layers[i]==abyss::MaxLayer(i),"upper cap mismatch");
            UiInput left{};left.left=true;for(int n=0;n<abyss::MaxLayer(i)-abyss::MinLayer(i)+5;++n)frame(left);Check(u.layers[i]==abyss::MinLayer(i),"lower bound mismatch (boost side / no negative one-way layer)");
            UiInput five{};five.coarseRight=true;frame(five);Check(u.layers[i]==std::min(abyss::MinLayer(i)+5,abyss::MaxLayer(i)),"coarse adjustment not clamped");
        }else{
            UiInput confirm{};confirm.confirm=true;frame(confirm);Check(u.layers[i]==1,"switch confirm did not enable");frame(confirm);Check(u.layers[i]==0,"switch confirm did not disable");
        }
        Check(abyss::ValidLayers(u.layers),"UI produced invalid synchronized layers");
    }
    reset();u.DebugSetFocus(0);UiInput tab{};tab.catNext=true;frame(tab);Check(AbyssUiFixtureAccess::Tab(u)==1&&AbyssUiFixtureAccess::Focus(u)==8,"player tab keyboard routing");frame(tab);Check(AbyssUiFixtureAccess::Tab(u)==2&&AbyssUiFixtureAccess::Focus(u)==AbyssUI::kOptionCount+1,"preset tab keyboard routing");
    frame(tab);Check(AbyssUiFixtureAccess::Tab(u)==0,"three-tab wrap failed");
    UiInput mouse{};mouse.click=true;mouse.mouse={420,200};frame(mouse);Check(AbyssUiFixtureAccess::Tab(u)==1,"mouse category selection failed");
    {   // Held input repeats: the mouse on + like a held arrow (first step on the click), LB / RB by 5.
        reset();const auto list=AbyssUiFixtureAccess::Items(u)[0];int pos=-1;
        for(int k=0;k<int(list.size());++k){const auto& o=abyss::kOptions[list[k]];if(o.cap>1||o.boostCap>0){pos=k;break;}}
        Check(pos>=0,"no slider in the enemy tab");const int idx=list[pos];
        const float pitch=std::clamp(std::floor(598.f/float(list.size())),60.f,108.f);
        u.DebugSetFocus(idx);
        UiInput press{};press.click=press.mouseHeld=true;press.mouse={976,242+pos*pitch+10};frame(press);
        Check(u.layers[idx]==1,"mouse click on + did not add one");
        UiInput hold{};hold.mouseHeld=true;hold.mouse=press.mouse;for(int n=0;n<60;++n)frame(hold);
        Check(u.layers[idx]>=std::min(abyss::MaxLayer(idx),4),"holding the mouse on + did not repeat");
        const int held=u.layers[idx];UiInput release{};release.mouse=press.mouse;for(int n=0;n<30;++n)frame(release);
        Check(u.layers[idx]==held,"released mouse kept adjusting");
        UiInput minus{};minus.click=minus.mouseHeld=true;minus.mouse={862,press.mouse.y};frame(minus);
        Check(u.layers[idx]==held-1,"mouse click on - did not remove one");
        reset();u.DebugSetFocus(idx);UiInput rb{};rb.coarseRight=rb.coarseRightHeld=true;frame(rb);
        UiInput rbHeld{};rbHeld.coarseRightHeld=true;for(int n=0;n<27;++n)frame(rbHeld);
        Check(u.layers[idx]==std::min(abyss::MaxLayer(idx),10),"holding RB did not repeat by 5");
        u.client=true;const auto before=u.layers;UiInput guest{};guest.mouseHeld=guest.coarseLeftHeld=true;guest.mouse=press.mouse;
        for(int n=0;n<60;++n)frame(guest);Check(u.layers==before,"held input edited a guest's settings");
    }
    reset();u.DebugSetFocus(8);u.client=true;u.layers[8]=2;auto before=u.layers;
    UiInput all{};all.left=all.right=all.coarseLeft=all.coarseRight=all.reset=all.commit=all.confirm=all.click=true;all.wheel=3;all.mouse={530,950};frame(all);
    Check(u.layers==before&&commits==0&&!AbyssUiFixtureAccess::Dialog(u),"client could edit or depart");
    frame(tab);Check(AbyssUiFixtureAccess::Tab(u)==2,"client cannot browse preset category");
    reset();u.DebugOpenDialog();u.client=true;UiInput click{};click.click=true;click.mouse={750,630};frame(click);Check(commits==0,"role-change popup allowed client commit");
    reset();u.client=true;u.DebugSetFocus(int(abyss::kOptionCount));UiInput leave{};leave.confirm=true;frame(leave);
    Check(u.Visible(),"guest button left before the host chose");
    Check(!AbyssUiFixtureAccess::Failure(u).empty(),"guest button gave no reason before the host chose");
    reset();u.client=true;UiInput guestClick{};guestClick.click=true;guestClick.mouse={560,947};frame(guestClick);
    Check(u.Visible()&&commits==0&&!AbyssUiFixtureAccess::Dialog(u)&&!AbyssUiFixtureAccess::Failure(u).empty(),"guest click on the button did not explain the wait");
    reset();u.client=true;u.DebugSetFocus(int(abyss::kOptionCount));frame(leave);
    u.partyChosen=true;frame(leave);for(int tick=0;tick<24;++tick)frame({});
    Check(!u.Visible()&&commits==0,"guest button did not leave once the host chose");
    reset();u.DebugSetFocus(int(abyss::kOptionCount));UiInput start{};start.commit=true;frame(start);Check(AbyssUiFixtureAccess::Dialog(u),"departure dialog not opened");UiInput ok{};ok.confirm=true;frame(ok);Check(commits==1&&abyss::ValidLayers(submitted),"valid departure was not committed once");
    for(std::size_t i=0;i<abyss::kOptionCount;++i)if(abyss::kOptions[i].boostCap)Check(abyss::OptionReward(i,-1)==-abyss::kOptions[i].boostCost&&abyss::OptionReward(i,1)>0,"two-way reward sign incorrect");
    reset();u.onCommit=[](const auto&){return false;};u.DebugOpenDialog();frame(ok);
    Check(u.Visible()&&AbyssUiFixtureAccess::Dialog(u)&&!u.DepartActive(),"rejected preparation closed settings or pretended to depart");
    {   // Presets: actual production Frame inputs and the same ini APIs as the DLL.
        reset();wchar_t dir[MAX_PATH]{},path[MAX_PATH]{};
        Check(GetCurrentDirectoryW(MAX_PATH,dir)>0&&GetTempFileNameW(dir,L"pre",0,path),"preset fixture path");
        u.SetStoragePath(path);u.DebugPresetTab();
        int confirmCues=0,limitCues=0;
        u.onCue=[&](AbyssUiCue c){if(c==AbyssUiCue::Confirm)++confirmCues;if(c==AbyssUiCue::LayerLimit)++limitCues;};
        UiInput read{};read.confirm=true;UiInput save{};save.second=true;
        const auto zero=u.layers;frame(read);
        Check(u.layers==zero&&limitCues==1&&!AbyssUiFixtureAccess::Dialog(u),"empty preset read changed state");
        std::array<abyss::Layers,4> expected{};
        for(int slot=0;slot<4;++slot){
            for(int i=0;i<AbyssUI::kOptionCount;++i)
                expected[slot][i]=int8_t(slot==0?0:slot==1?abyss::MaxLayer(i):slot==2?abyss::MinLayer(i):std::min(2,abyss::MaxLayer(i)));
            u.layers=expected[slot];u.DebugPresetTab(slot);frame(save);
            Check(AbyssUiFixtureAccess::Presets(u)[slot].Present(),"save did not occupy slot (including all-zero preset)");
            Check(AbyssUiFixtureAccess::Notice(u,slot)=="已保存","save feedback missing");
            wchar_t section[40],stamp[32];swprintf_s(section,L"EldenNRAbyssPreset%d",slot+1);
            GetPrivateProfileStringW(section,L"Saved",L"",stamp,32,path);
            Check(wcslen(stamp)==16&&stamp[4]=='-'&&stamp[13]==':',"saved timestamp format");
        }
        Check(confirmCues==4,"preset save cue count");
        // A new UI instance reloads every slot; reading must leave the slider's displayed value chasing its target.
        reset();u.SetStoragePath(path);u.DebugSkipIntro();
        for(int slot=0;slot<4;++slot){
            u.DebugPresetTab(slot);Check(AbyssUiFixtureAccess::Presets(u)[slot].layers==expected[slot],"preset disk roundtrip mismatch");
            u.layers={};frame({});frame(read);
            Check(u.layers==expected[slot]&&!AbyssUiFixtureAccess::Dialog(u),"keyboard read did not apply the exact slot");
            Check(AbyssUiFixtureAccess::Notice(u,slot)=="已读取","read feedback missing");
            if(slot==1)Check(AbyssUiFixtureAccess::Shown(u,0)>0&&AbyssUiFixtureAccess::Shown(u,0)<u.layers[0],"preset read skipped slider animation");
        }
        u.DebugPresetTab(3);UiInput down{};down.down=true;frame(down);
        Check(AbyssUiFixtureAccess::Focus(u)==AbyssUI::kOptionCount,"preset down did not reach departure");
        UiInput up{};up.up=true;frame(up);Check(AbyssUiFixtureAccess::Focus(u)==AbyssUI::kOptionCount+4,"departure up lost preset focus");
        UiInput prev{};prev.catPrev=true;frame(prev);Check(AbyssUiFixtureAccess::Tab(u)==1,"preset previous category");
        UiInput next{};next.catNext=true;frame(next);Check(AbyssUiFixtureAccess::Focus(u)==AbyssUI::kOptionCount+4,"preset remembered focus lost");
        Check(u.FocusIndex()==-1,"preset index leaked into party option protocol");
        // Mouse tab and the two independent row buttons, plus direct overwrite.
        u.DebugSetFocus(0);UiInput clickTab{};clickTab.click=true;clickTab.mouse={570,200};frame(clickTab);
        Check(AbyssUiFixtureAccess::Tab(u)==2,"mouse could not reach preset tab");
        UiInput clickSave{};clickSave.click=true;clickSave.mouse={950,290};
        u.layers=expected[1];frame(clickSave);expected[0]=expected[1];
        u.layers={};UiInput clickRead{};clickRead.click=true;clickRead.mouse={850,290};frame(clickRead);
        Check(u.layers==expected[0],"mouse save/read or overwrite failed");
        // X saves on the preset page without adopting or seconding a room suggestion.
        abyss_party::View room{};room.active=true;room.count=2;
        room.members[0].id=1;room.members[0].self=room.members[0].host=true;
        room.members[1].id=2;room.members[1].option=0;room.members[1].target=3;room.members[1].serial=1;
        int verdicts=0,suggestions=0;u.party=&room;
        u.onVerdict=[&](uint64_t,uint32_t,bool){++verdicts;};u.onSuggest=[&](int,int,uint64_t){++suggestions;};
        u.DebugPresetTab();u.layers=expected[2];save.padActive=true;frame(save);
        Check(verdicts==0&&suggestions==0&&u.layers==expected[2]&&AbyssUiFixtureAccess::Presets(u)[0].layers==expected[2],"preset X triggered party adoption");
        const auto stored=AbyssUiFixtureAccess::Presets(u)[0].layers;
        u.client=true;u.layers=expected[3];const auto remote=u.layers;
        frame(save);frame(read);frame(clickSave);frame(clickRead);
        Check(u.layers==remote&&AbyssUiFixtureAccess::Presets(u)[0].layers==stored&&verdicts==0&&suggestions==0,"client preset action edited host or local slot");
        Check(AbyssUiFixtureAccess::Notice(u,0)=="由房主设置","client preset denial missing");
        // Client loading reads local presets, while preserving the host's current parameters and never writing.
        u.SetStoragePath(path);Check(u.layers==remote&&AbyssUiFixtureAccess::Presets(u)[0].layers==stored,"client load replaced host parameters or wrote a preset");
        // File values are clamped before an int8 conversion, on both sides and for switches.
        u.party=nullptr;u.client=false;
        WritePrivateProfileStringW(L"EldenNRAbyssPreset1",L"Layer0",L"999",path);
        WritePrivateProfileStringW(L"EldenNRAbyssPreset1",L"Layer1",L"-999",path);
        WritePrivateProfileStringW(L"EldenNRAbyssPreset1",L"Layer8",L"-999",path);
        WritePrivateProfileStringW(L"EldenNRAbyssPreset1",L"Layer9",L"999",path);
        WritePrivateProfileStringW(L"EldenNRAbyssPreset1",L"Layer18",L"999",path);
        u.SetStoragePath(path);u.DebugPresetTab();frame(read);
        Check(u.layers[0]==abyss::MaxLayer(0)&&u.layers[1]==0&&u.layers[8]==abyss::MinLayer(8)&&u.layers[9]==abyss::MaxLayer(9)&&u.layers[18]==1&&abyss::ValidLayers(u.layers),"preset file clamp failed");
        // Both departure shortcuts keep working below the preset list.
        u.DebugPresetTab(4);frame(read);Check(AbyssUiFixtureAccess::Dialog(u),"preset departure button did not open confirmation");
        UiInput back{};back.back=true;frame(back);u.DebugPresetTab(2);frame(start);
        Check(AbyssUiFixtureAccess::Dialog(u),"preset F/Start departure shortcut failed");
        u.SetStoragePath(L"");Check(DeleteFileW(path)!=0,"preset fixture cleanup");
    }
    if(argc==2 && std::string(argv[1])=="--settings") {
        std::cout<<"UI_SETTINGS_PASS checks="<<checks<<" (settings only; native handoff/result cases not run)\n";
        ImGui::DestroyContext();return 0;
    }
    u=AbyssUI{};u.Init(&empty,f,f,L"");native.nativeAbyssSelected=true;
    native.nativeDetailSuppressed=true;native.nativeSel=3;native.nativeCount=19;
    auto preview=[&](){ImGui::NewFrame();u.FrameSortie(native,nativeConfirm,1.f/60,ImGui::GetForegroundDrawList(),io.DisplaySize);ImGui::Render();return ImGui::GetDrawData()->TotalVtxCount;};
    native.nighterReady=false;native.deepNightConfirmed=false; // first opening need not select Deep Night
    Check(preview()>0&&u.SortieDrawn()&&!u.SortieFocused()&&!u.Visible(),
        "first native row 3000 selection did not reach production SortieState path");
    UiInput nativeMouse{};nativeMouse.click=true;nativeMouse.mouse={100,520};
    ImGui::NewFrame();u.FrameSortie(native,nativeMouse,1.f/60,ImGui::GetForegroundDrawList(),io.DisplaySize);ImGui::Render();
    Check(!u.Visible()&&!u.SortieFocused(),"mouse click bypassed native row ownership");
    UiInput nativePad{};nativePad.confirm=true;nativePad.padActive=true;
    ImGui::NewFrame();u.FrameSortie(native,nativePad,1.f/60,ImGui::GetForegroundDrawList(),io.DisplaySize);ImGui::Render();
    Check(!u.Visible()&&!u.SortieFocused(),"pad confirm bypassed native row ownership");
    Check(preview()>0&&u.SortieDrawn()&&!u.SortieFocused()&&!u.Visible(),"native preview missing or stole native input focus");
    native.nativeSelectedId=100;Check(preview()==0&&!u.SortieDrawn(),"ordinary mode displayed Abyss entry");
    native.nativeSelectedId=3000;
    native.nativeAbyssSelected=false;Check(preview()==0&&!u.SortieDrawn(),"native preview remained on another target");
    native.nativeAbyssSelected=true;u.client=true;Check(preview()>0&&!u.Visible(),"client waiting view missing");
    u.client=false;
    native.nativeAbyssSelected=true;native.blockedByModal=true;native.visible=false;Check(preview()==0,"preview visible through modal");
    native.visible=true;native.blockedByModal=false;u.Open();Check(preview()==0,"native preview overlapped full settings");
    UiInput backFromSettings{};backFromSettings.back=true;frame(backFromSettings);
    for(int tick=0;tick<24;++tick)frame({});
    native.nativeSelectedId=100;
    Check(!u.Visible()&&preview()==0,"settings close selected original Deep Night");
    native.nativeSelectedId=3000;
    u=AbyssUI{};u.Init(&empty,f,f,L"");u.deferCommitVeil=true;u.commitVeil=false; // party: no veil at confirmation
    u.onCommit=[&](const auto&){u.SetHandoffGeneration(76);return true;};
    u.Open();u.DebugOpenDialog();frame(ok);for(int tick=0;tick<24;++tick)frame({});
    const int partyWait=preview();
    Check(u.HandoffActive()&&!u.Visible()&&partyWait>400,"party confirmation did not keep the waiting screen");
    Check(u.ReleaseNativeHandoff(76)&&u.LeaveActive()&&!u.Visible()&&preview()>400,"party release vanished instead of fading");
    native.visible=false;for(int tick=0;tick<60;++tick)preview(); // the native ready check replaced the list
    Check(!u.LeaveActive()&&preview()==0,"party waiting screen never finished fading");native.visible=true;
    u=AbyssUI{};u.Init(&empty,f,f,L"");u.deferCommitVeil=true;
    u.onCommit=[&](const auto&){u.SetHandoffGeneration(77);return true;};
    u.Open();u.DebugOpenDialog();frame(ok);
    Check(u.HandoffActive(),"confirmed settings did not retain owned handoff");
    for(int tick=0;tick<24;++tick)frame({});
    // the veil must cover the old selector and the input lease must still be held.
    auto waitingFrame=[&](){
        ImGui::NewFrame();
        auto* dl=ImGui::GetForegroundDrawList();
        u.FrameSortie(native,nativeConfirm,1.f/60,dl,io.DisplaySize);
        Check(!u.SortieDrawn()&&u.DepartActive(),"old selector exposed beneath departure");
        const bool drawn=u.FrameDepart(native,1.f/60,dl,io.DisplaySize);
        ImGui::Render();
        return drawn&&ImGui::GetDrawData()->TotalVtxCount>0;
    };
    native.visible=false;native.nativeAbyssSelected=false;
    // As in overlay_core, FrameDepart covers the selector on solo commit.
    // FrameSortie itself must stay blank. Check input ownership and rendered pixels.
    auto waiting=[&](){
        ImGui::NewFrame();
        auto* dl=ImGui::GetForegroundDrawList();
        u.FrameSortie(native,nativeConfirm,1.f/60,dl,io.DisplaySize);
        const bool hidden=dl->VtxBuffer.empty()&&!u.SortieDrawn()&&!u.SortieFocused();
        const bool drawn=u.FrameDepart(native,1.f/60,dl,io.DisplaySize);
        ImGui::Render();
        return hidden&&drawn&&ImGui::GetDrawData()->TotalVtxCount>0;
    };
    Check(waiting()&&u.HandoffActive(),"native list loss exposed old selector during handoff");
    native.blockedByModal=true; // generic/stale modal is insufficient
    Check(waiting()&&u.HandoffActive(),"generic modal released native controls");
    native.nativeBackendOwnsControls=true;native.nativeBackendGeneration=76;
    Check(waiting()&&u.HandoffActive(),"past-run modal released native controls");
    native.nativeBackendGeneration=77; // verified current-run native confirmation
    Check(preview()==0&&!u.HandoffActive()&&!u.Visible(),"native confirmation did not release pixels and input");
    for(int tick=0;tick<25;++tick)u.FrameDepart(native,.1f,nullptr,io.DisplaySize);
    Check(!u.DepartActive(),"solo veil did not finish after native release");
    Check(u.StartNativeDeparture(900)&&!u.StartNativeDeparture(900)&&u.DepartActive(),
        "late native departure did not play once after control release");
    u=AbyssUI{};u.Init(&empty,f,f,L"");u.deferCommitVeil=true;
    u.onCommit=[&](const auto&){u.SetHandoffGeneration(88);return true;};
    native.nativeBackendOwnsControls=false;native.nativeBackendGeneration=0;
    u.Open();u.DebugOpenDialog();frame(ok);for(int tick=0;tick<24;++tick)frame({});
    Check(waiting()&&u.HandoffActive(),"second queued handoff did not wait");
    Check(u.StartNativeDeparture(898)&&u.HandoffActive(),
        "late presentation event released controls without verified backend identity");
    u.DepartureFailed("retry");Check(!u.HandoffActive()&&u.Visible(),"explicit failure did not reopen owned settings");
    u=AbyssUI{};u.Init(&empty,f,f,L"");u.deferCommitVeil=true;
    u.onCommit=[&](const auto&){u.SetHandoffGeneration(99);return true;};
    u.Open();u.DebugOpenDialog();frame(ok); // transition may arrive during close animation
    native.nativeBackendOwnsControls=true;native.nativeBackendGeneration=99; // current-run HeroSelect
    Check(preview()==0&&!u.HandoffActive()&&!u.Visible(),"current-run HeroSelect did not release native controls");
    native.visible=true;native.nativeSelectedId=100;native.nativeAbyssSelected=false;
    Check(preview()==0&&!u.Visible(),"backend handoff selected original Deep Night");
    u=AbyssUI{};u.Init(&empty,f,f,L"");
    int departCues=0,pointsCues=0,rankCues=0;
    u.onCue=[&](AbyssUiCue cue){
        if(cue==AbyssUiCue::Departure)++departCues;
        if(cue==AbyssUiCue::Points)++pointsCues;
        if(cue==AbyssUiCue::RankUp)++rankCues;
    };
    Check(u.GetMurkState()==MurkUiState::Pending&&!u.murkConnected,"Murk default falsely applied");
    u.SetMurkState(MurkUiState::Unavailable);
    Check(!u.murkConnected,"unavailable Murk falsely applied");
    u.SetMurkState(MurkUiState::Applied);
    Check(u.murkConnected,"applied Murk status not reflected");
    Check(u.StartNativeDeparture(101)&&!u.StartNativeDeparture(101)&&departCues==1,
        "departure event replayed");
    SortieState departed{};
    for(int tick=0;tick<12;++tick)u.FrameDepart(departed,.1f,nullptr,io.DisplaySize);
    Check(AbyssUiFixtureAccess::DepartureLife(u)>1.1f&&u.DepartActive(),"departure clock stopped with menu closed");
    Check(u.StartNativeDeparture(102)&&AbyssUiFixtureAccess::DepartureLife(u)==0&&departCues==2,
        "new departure did not reset monotonic animation");
    for(int tick=0;tick<30;++tick)u.FrameDepart(departed,.1f,nullptr,io.DisplaySize);
    Check(!u.DepartActive()&&std::abs(AbyssUiFixtureAccess::DepartureLife(u)-2.4f)<.001f,
        "short departure did not complete its 2.4 second exit");
    Check(u.StartNativeDeparture(103),"new short departure was not accepted");
    auto drawDeparture=[&](float dt){
        ImGui::NewFrame();
        bool drawn=u.FrameDepart(departed,dt,ImGui::GetForegroundDrawList(),io.DisplaySize);
        ImGui::Render();
        return drawn&&ImGui::GetDrawData()->TotalVtxCount>0;
    };
    for(int tick=0;tick<13;++tick)u.FrameDepart(departed,.1f,nullptr,io.DisplaySize);
    Check(drawDeparture(.1f)&&u.DepartActive()&&AbyssUiFixtureAccess::DepartureLife(u)>1.39f,
        "short entry did not render through 1.4 seconds");
    for(int tick=0;tick<4;++tick)u.FrameDepart(departed,.1f,nullptr,io.DisplaySize);
    Check(drawDeparture(.1f)&&u.DepartActive()&&AbyssUiFixtureAccess::DepartureLife(u)>1.89f,
        "short authored exit did not render at 1.9 seconds");
    for(int tick=0;tick<4;++tick)Check(drawDeparture(.1f)&&u.DepartActive(),"veil missing before 2.4 s exit");
    Check(!drawDeparture(.1f)&&!u.DepartActive()&&std::abs(AbyssUiFixtureAccess::DepartureLife(u)-2.4f)<.001f,
        "short envelope did not end at 2.4 seconds");
    u.SetFullDeparturePreview(true);
    Check(u.StartNativeDeparture(104),"full departure was not accepted");
    for(int tick=0;tick<59;++tick)u.FrameDepart(departed,.1f,nullptr,io.DisplaySize);
    Check(drawDeparture(.1f)&&u.DepartActive(),"full entry did not render at 6.0 seconds");
    for(int tick=0;tick<139;++tick)u.FrameDepart(departed,.1f,nullptr,io.DisplaySize);
    Check(drawDeparture(.1f)&&u.DepartActive()&&AbyssUiFixtureAccess::DepartureLife(u)>19.99f,
        "full authored exit did not render at 20.0 seconds");
    for(int tick=0;tick<4;++tick)u.FrameDepart(departed,.1f,nullptr,io.DisplaySize);
    Check(!drawDeparture(.1f)&&!u.DepartActive()&&std::abs(AbyssUiFixtureAccess::DepartureLife(u)-20.5f)<.001f,
        "full envelope did not end at 20.5 seconds");
    RankResult result{};result.victory=true;result.earned=1200;
    result.after=abyss_rank::kPointsPerLevel;result.before=result.after-result.earned; // cross a real rank boundary
    Check(u.ShowResultOnce(301,result)&&!u.ShowResultOnce(301,result)&&pointsCues==1&&rankCues==1,
        "result event replayed reward animation/cues");
    for(int tick=0;tick<95;++tick){u.FrameRankPage(false,.1f,nullptr,io.DisplaySize);u.FrameResult(.1f,nullptr,io.DisplaySize);}
    Check(!u.ResultActive()&&AbyssUiFixtureAccess::ResultLife(u)>8.5f,
        "result animation was prolonged or did not expire");
    Check(u.ShowResultOnce(302,result)&&AbyssUiFixtureAccess::ResultLife(u)==0&&pointsCues==2&&rankCues==2,
        "next result did not begin once from zero");
    for(const auto size:{ImVec2{1920,1080},ImVec2{1600,900},ImVec2{2560,1440},ImVec2{2560,1080}}){
        io.DisplaySize=size;u=AbyssUI{};u.Init(&empty,f,f,L"");u.Open();
        auto backdrop=[&](){ImGui::NewFrame();u.Frame({},1.f/60,ImGui::GetForegroundDrawList(),size);ImGui::Render();};
        backdrop();auto* dl=ImGui::GetDrawData()->CmdLists[0];
        Check(dl->VtxBuffer.Size>=4&&dl->VtxBuffer[0].pos.x==0&&dl->VtxBuffer[0].pos.y==0&&
            dl->VtxBuffer[2].pos.x==size.x&&dl->VtxBuffer[2].pos.y==size.y&&(dl->VtxBuffer[0].col>>24)>=230,
            "opening backdrop missing or did not cover letterbox margins");
        for(int n=0;n<25;++n)backdrop();dl=ImGui::GetDrawData()->CmdLists[0];
        Check((dl->VtxBuffer[0].col>>24)>=230,"expanded modal backdrop became transparent");
        u.Close();for(int n=0;n<18;++n)backdrop();
        Check(!u.Visible()&&ImGui::GetDrawData()->TotalVtxCount==0,"closing retained modal backdrop");
    }
    std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"options\":"<<abyss::kOptionCount<<",\"categories\":2,\"realUiFrame\":true,\"clientReadOnly\":true,\"fullScreenModalFirstFrame\":true,\"modalViewportCases\":4,\"closingRemovesBackdrop\":true,\"gameLaunched\":false,\"osInputSent\":false}"<<std::endl;
    ImGui::DestroyContext();return 0;
 }catch(const std::exception& e){std::cerr<<"UI_TEST_FAILED: "<<e.what()<<std::endl;return 1;}
}

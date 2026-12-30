// Offline: load only the inert selftest objects. No installed DLL or game's DllMain.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cmath>
#include "pack_quests.h"
#include "pack_fonts.h"
#include "training_ui.h"
static int __cdecl Row(void*,uint32_t id,ENR_Quest* q) {
    if(id!=8954012||q->tier[0].size!=sizeof(ENR_Tier))return -1;
    strcpy_s(q->name,"Quest");strcpy_s(q->rule,"Test");
    q->count=4;q->tiers=1;q->tier[0].goal=6;q->tier[0].look=4;strcpy_s(q->tier[0].reward,"Boost");return 1;
}
static int __cdecl Boss(void*,const ENR_Enemy* e,double* factor) {
    if(!e->abyss)return 0;
    const bool upper=e->total>=5100;
    if(e->group==7760)*factor=upper?1.25:1.15;
    if(e->group==7750&&e->laterDay)*factor=upper?1.15:1.10;
    return 1;
}
#define REQUIRE(c) do{if(!(c)){printf("PACK_ABYSS_FAIL|%d|%s\n",__LINE__,#c);return 1;}}while(0)
int wmain(int argc,wchar_t** argv){
    REQUIRE(argc==2);
    REQUIRE(!pack_bridge::Host());
    auto core=LoadLibraryW(argv[1]);REQUIRE(core);
    auto open=reinterpret_cast<ENR_Open>(GetProcAddress(core,ENR_ENTRY));REQUIRE(open);
    const auto* api=open(sizeof(ENR_Api),1);REQUIRE(api);
    REQUIRE(pack_bridge::Host()&&!pack_bridge::Active());
    QuestView base{};base.id=1;base.name="base";
    QuestBoard b{};b.count=1;b.quests=&base;
    REQUIRE(pack_bridge::Append(b)==&b);
    const auto original=training::AbilityEffect(8972000);
    REQUIRE(original==8972000&&!training::AbilityEffect(8954012));
    ENR_Affix rows[2]={{sizeof(ENR_Affix),8954012,8954012,19540001,0,0,11,2,"Test","额外说明","Group","I",1,1},
                       {sizeof(ENR_Affix),8954013,8954014,19540002,0,0,11,3,"Tier","第二级","Group","II",1,1}};
    ENR_Font fonts[]={{sizeof(ENR_Font),0,0,0,"fonts\\NotoSerifSC-Regular-relic.ttf"},
                      {sizeof(ENR_Font),1,1,0,"fonts\\NotoSerifSC-SemiBold-i18n.ttf"}};
    uint32_t ids[]={8954012};
    ENR_Pack d{};d.size=sizeof d;d.revision=1;d.key="fixture.abyss";d.content=1;d.module=GetModuleHandleW(nullptr);
    d.cards=rows;d.cardCount=2;d.cardStride=sizeof *rows;
    d.questIds=ids;d.questCount=1;d.quest=Row;d.hp=Boss;
    d.fonts=fonts;d.fontCount=2;d.fontStride=sizeof *fonts;
    REQUIRE(api->registerPack(&d));
    auto* h=pack_bridge::Active();REQUIRE(h);
    training::SyncPacks();
    REQUIRE(training::AbilityEffect(8972000)==original);
    REQUIRE(training::AbilityEffect(8954013)==8954014&&training::AbilityGoods(8954014)==8954013);
    REQUIRE(training::AbilityLine(8954012)>=0&&training::AbilityLine(8954012)==training::AbilityLine(8954013));
    REQUIRE(!strcmp(training::AbilityName(8954013),"Tier")&&!strcmp(training::AbilityInfo(8954012,nullptr),"额外说明"));
    const auto* board=pack_bridge::Append(b);
    REQUIRE(board->count==2&&board->extended&&board->quests[0].id==1);
    const auto& q=board->quests[1];REQUIRE(q.id==8954012&&q.count==4&&q.tiers==1&&q.tier[0].goal==6);
    REQUIRE(q.tier[0].look==QuestLook::Boost&&!strcmp(q.tier[0].reward,"Boost"));
    REQUIRE(pack_bridge::Enemy(h,7760,false,true,5100,1,2,2)==2.5f);
    REQUIRE(pack_bridge::Enemy(h,7750,false,true,5100,1,2,2)==2.f);
    REQUIRE(pack_bridge::Enemy(h,7750,true,true,5099,1,2,2)==2.2f);
    REQUIRE(pack_bridge::Enemy(h,7760,true,false,5100,1,2,2)==2.f);
    {
        auto* ctx=ImGui::CreateContext();
        auto* atlas=ImGui::GetIO().Fonts;ImFontConfig cfg;
        static const ImWchar ranges[]={32,0xfffd,0};
        REQUIRE(atlas->AddFontFromFileTTF("fonts\\NotoSerifSC-Regular.ttf",24,&cfg,ranges));
        const pack_bridge::Fonts extra;REQUIRE(extra.n==2);
        REQUIRE(extra.Merge(atlas,24,cfg,ranges,false,false)==1);
        REQUIRE(extra.Merge(atlas,24,cfg,ranges,true,false)==0);
        REQUIRE(extra.Merge(atlas,24,cfg,ranges,true,true)==1);
        REQUIRE(atlas->Fonts[0]->Sources.Size==3);
        ImGui::DestroyContext(ctx);
    }
    puts("PACK_ABYSS_PASS|real_core_api|empty|training_group_goods_effect|quest_tier|hp|font_merge");
    return 0;
}

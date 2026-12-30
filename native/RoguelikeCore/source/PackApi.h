#pragma once
#include "PackStock.generated.h"
// Included at the end of the gameplay provider. All storage is owned by Core and
// published once. No reader holds the registration lock or frees a borrowed row.
namespace pack_v1 {
template<size_t N>
bool Copy(char (&dst)[N],const char* src,bool required=false) noexcept {
    if(!src)src="";
    const auto n=strnlen_s(src,N);
    if(n>=N||(!n&&required))return false;
    if(n&&!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,src,int(n),nullptr,0))return false;
    memcpy(dst,src,n+1);return true;
}
template<class T>
bool Owned(T fn,HMODULE module) noexcept {
    if(!fn)return true;
    MEMORY_BASIC_INFORMATION m{};
    const auto* p=reinterpret_cast<const void*>(fn);
    return VirtualQuery(p,&m,sizeof m)==sizeof m && m.AllocationBase==module && m.Type==MEM_IMAGE &&
        m.State==MEM_COMMIT && !(m.Protect&PAGE_GUARD) &&
        (m.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));
}
bool Remote(UP actor,U32 owner) noexcept {
    namespace net=relic_sys::peers;
    if(!actor || owner>=MaxPacks || !sinner_native::RosterAbi())return false;
    return net::packs::Match(sinner_native::SteamOf(actor),slots[owner].fingerprint,GetTickCount64());
}
bool KnownOption(U32 item) noexcept {
    if(Item(item))return true;
    for(const auto& card:run_record::cards)if(card.goods==item)return true;
    return false;
}
bool StockId(U32 id) noexcept {
    if(stock::Has(stock::Ids,id)||training_ground::Has(training_catalog::kAbilities,id))return true;
    for(const auto& card:run_record::cards)if(card.goods==id||card.effect==id)return true;
    for(const auto& rule:reward_eligibility::rules)if(rule.item==id||rule.ownedEffect==id)return true;
    return reward_eligibility::once::IsUnique(id);
}
bool StockFlag(U32 id) noexcept {
    using namespace reward_eligibility;
    return stock::Has(stock::Flags,id) || (id>=19530000 && id<=19539999) || id==energyFlag || id==questCardCutoffFlag ||
        FindRule(id)||reward_eligibility_extensions::Find(id)||recluse_latent::IsVirtualFlag(id)||
        ab10_policy::CardFlag(id)||ab10_policy::RowFlag(id)||id==reeds_once::Flag||
        quest_policy::CardFlag(id)||id==quest_jiahao::CardFlag||id==quest_master::Flag;
}
bool Clash(const Slot& s,const char* kind,U32 id,const char* owner) noexcept {
    Log("PACK_CONFLICT|pack=%s|field=%s|id=%u|owner=%s",s.key,kind,id,owner);
#ifdef NATIVE_SELFTEST
    printf("PACK_CONFLICT|pack=%s|field=%s|id=%u|owner=%s\n",s.key,kind,id,owner);
#endif
    return false;
}
bool FreeCard(const Slot& s,const ENR_Affix& v,U32 n) noexcept {
    for(U32 id:{v.item,v.effect}){
        const auto* other=byItem.Get<&ENR_Affix::item>(id);
        if(!other)other=byEffect.Get<&ENR_Affix::effect>(id);
        if(other)return Clash(s,"item_or_effect",id,slots[other->owner].key);
        if(StockId(id))return Clash(s,"item_or_effect",id,"Core");
        for(U32 k=0;k<n;++k)if(s.cards[k].v.item==id||s.cards[k].v.effect==id)return Clash(s,"item_or_effect",id,s.key);
    }
    if(v.flag){
        if(StockFlag(v.flag))return Clash(s,"flag",v.flag,"Core");
        if(const auto* p=byFlag.Get<&ENR_Affix::flag>(v.flag))return Clash(s,"flag",v.flag,slots[p->owner].key);
        for(U32 k=0;k<n;++k)if(s.cards[k].v.flag==v.flag)return Clash(s,"flag",v.flag,s.key);
    }
    return true;
}
bool FontFile(HMODULE module,Font& f) noexcept {
    wchar_t path[1024]{},rel[512]{};
    DWORD n=GetModuleFileNameW(module,path,DWORD(std::size(path)));
    if(!n||n>=std::size(path)||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,f.v.path,-1,rel,int(std::size(rel))))return false;
    auto* p=wcsrchr(path,L'\\');const auto len=wcslen(rel);
    if(!p||len<=4||wcschr(rel,L':')||wcsstr(rel,L"..")||*rel==L'\\'||*rel==L'/'||_wcsicmp(rel+len-4,L".ttf"))return false;
    p[1]=0;
    if(wcslen(path)+len>=std::size(path)||wcscat_s(path,rel))return false;
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    if(!GetFileAttributesExW(path,GetFileExInfoStandard,&attr)||(attr.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)||
        attr.nFileSizeHigh||attr.nFileSizeLow<12||attr.nFileSizeLow>32u*1024u*1024u)return false;
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path,-1,f.file,sizeof f.file,nullptr,nullptr))return false;
    f.v.path=f.file;return true;
}
void Mix(Slot& s,const void* data,size_t n) noexcept {
    const auto* bytes=static_cast<const U8*>(data);
    for(size_t j=0;j<n;++j)s.fingerprint=(s.fingerprint^bytes[j])*1099511628211ull;
}
// Author DLLs keep the lengths they were built with: fields added since then read as 0.
inline constexpr U32 PackV1=136,AffixV1=72,FontV1=24;
static_assert(sizeof(ENR_Pack)>=PackV1&&sizeof(ENR_Affix)>=AffixV1&&sizeof(ENR_Font)>=FontV1);
template<class T>
bool Take(T& out,const void* in,U32 first,U32 most) noexcept {
    const U32 size=*static_cast<const U32*>(in);
    if(size<first||size>most)return false;
    out=T{};memcpy(&out,in,size<sizeof(T)?size:sizeof(T));out.size=sizeof(T);return true;
}
bool Prepare(Slot& s,const ENR_Pack* input) noexcept {
    if(!input||!Take(s.desc,input,PackV1,4096)||s.desc.revision!=ENR_REVISION)return false;
    auto& d=s.desc;
    if(!Copy(s.key,d.key,true))return false;
    for(const char* p=s.key;*p;++p)if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='.'||*p=='_'||*p=='-'))return false;
    for(U32 i=0;i<used;++i)if(!_stricmp(slots[i].key,s.key))return Clash(s,"key",0,slots[i].key);
    d.key=s.key;
    const auto module=static_cast<HMODULE>(d.module);
    if(!d.content||!module||d.reserved||d.cardCount>MaxCards-cardTotal||d.fontCount>MaxFonts||d.questCount>MaxQuests||
       (d.cardCount&&(!d.cards||d.cardStride<AffixV1||d.cardStride>4096))||
       (d.fontCount&&(!d.fonts||d.fontStride<FontV1||d.fontStride>4096))||
       (d.questCount&&(!d.questIds||!d.quest)))return false;
    if(!Owned(d.tick,module)||!Owned(d.hit,module)||!Owned(d.effect,module)||!Owned(d.reroll,module)||!Owned(d.quest,module)||!Owned(d.hp,module))return false;
    s.fingerprint=14695981039346656037ull;
    Mix(s,s.key,strlen(s.key)+1);Mix(s,&d.content,sizeof d.content);
    if(d.cardCount){
        s.cards=static_cast<Card*>(HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,sizeof(Card)*d.cardCount));
        if(!s.cards)return false;
    }
    for(U32 k=0;k<d.cardCount;++k){
        auto& card=s.cards[k];auto& v=card.v;
        if(!Take(v,reinterpret_cast<const U8*>(d.cards)+k*d.cardStride,AffixV1,d.cardStride))return false;
        card.owner=used;
        if(v.reserved||v.alsoCount>std::size(card.also)||(v.alsoCount&&!v.also))return false;
        for(U32 j=0;j<v.alsoCount;++j)if(!(card.also[j]=v.also[j])||card.also[j]>INT32_MAX)return false;
        v.also=card.also;
        if(!v.item||!v.effect||!FreeCard(s,v,k)||v.item<8000000||v.item>=10000000||v.effect>INT32_MAX||
           (!v.flag&&!(v.flags&ENR_AUTO_ONLY))||v.flag>INT32_MAX||(v.heroes&~0x7feu)||(v.flags&~15u)||
           v.tier>3||v.category>3||v.sub>9||!Copy(card.name,v.name,true)||!Copy(card.info,v.info)||
           !Copy(card.group,v.groupName)||!Copy(card.level,v.level))return false;
        if(v.group){
            if(v.group>0xffffu)return false;
            U32 levels=1;
            for(U32 j=0;j<k;++j)if(s.cards[j].v.group==v.group&&++levels>9)return false;
        }
        v.name=card.name;v.info=card.info;v.groupName=card.group;v.level=card.level;
        Mix(s,&v.item,7*sizeof(U32));Mix(s,&v.alsoCount,sizeof v.alsoCount);Mix(s,card.also,v.alsoCount*sizeof(U32));
    }
    for(U32 k=0;k<d.questCount;++k){
        const auto id=s.ids[k]=d.questIds[k];
        if(id<=quest::kQuests)return Clash(s,"quest",id,"Core");
        for(U32 j=0;j<k;++j)if(id==s.ids[j])return Clash(s,"quest",id,s.key);
        for(U32 j=0;j<used;++j)for(U32 t=0;t<slots[j].desc.questCount;++t)
            if(id==slots[j].ids[t])return Clash(s,"quest",id,slots[j].key);
    }
    for(U32 k=0;k<d.fontCount;++k){
        auto& f=s.fonts[k];
        if(!Take(f.v,reinterpret_cast<const U8*>(d.fonts)+k*d.fontStride,FontV1,d.fontStride))return false;
        if(f.v.bold>1||f.v.i18nOnly>1||f.v.reserved||!FontFile(module,f))return false;
    }
    d.cards=nullptr;d.fonts=nullptr;d.questIds=s.ids;
    HMODULE pinned{};
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(module),&pinned)&&pinned==module;
}
U32 __cdecl Register(const ENR_Pack* input) noexcept {
    U32 result=0;
    AcquireSRWLockExclusive(&registration);
    if(used<MaxPacks){
        auto& s=slots[used];bool ok=false;
        __try{ok=Prepare(s,input);}__except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
        if(ok){
            for(U32 i=0;i<s.desc.cardCount;++i){
                Card* p=&s.cards[i];p->record=cardTotal+i;
                run_record::externalCards[p->record]={p->v.effect,p->v.item,U8(p->v.tier),p->v.name};
                byItem.Add(p->v.item,p);byEffect.Add(p->v.effect,p);
                if(p->v.flag)byFlag.Add(p->v.flag,p);
            }
            cardTotal+=s.desc.cardCount;
            const U32 slot=used++;
            if(s.desc.reroll)rolls.fetch_or(1u<<slot,std::memory_order_release);
            active.fetch_or(1u<<slot,std::memory_order_release);generation.fetch_add(1);
            Log("PACK_REGISTERED|pack=%s|slot=%u|cards=%u|quests=%u|fonts=%u",s.key,slot+1,s.desc.cardCount,s.desc.questCount,s.desc.fontCount);
            result=slot+1;
        }else{
            Log("PACK_REJECTED|pack=%.63s|invalid_or_conflict",s.key);
            if(s.cards)HeapFree(GetProcessHeap(),0,s.cards);
            s=Slot{};
        }
    }else Log("PACK_REJECTED|capacity=%u",MaxPacks);
    ReleaseSRWLockExclusive(&registration);return result;
}
U32 __cdecl Hero() noexcept {
    if(active.load())return lastHero.load();
    if(!installed.load()||!ready.load()||faulted.load())return 0;
    const auto data=readyData.load();
    const U32 id=data?Read<U8>(data+0xc7):0;
    return id<=10?id:0;
}
inline ENR_Frame Snapshot() noexcept {
    const auto frame=core_services::LiveFrame();
    ENR_Frame out{sizeof out,frame.flags,0,~0u,0,frame.slot,~0u,~0u,frame.tick,frame.image,frame.player,frame.data};
    if(frame.flags&ENR_READY){
        namespace rs=relic_sys::runsave;
        const int hero=relic_sys::Hero();
        out.hero=hero>=0?U32(hero+1):0;
        out.map=sinner_native::Map();out.rewardMap=ReadRewardMap();out.run=relic_sys::peers::s.run;
        if(quest::atHub.load())out.flags|=ENR_HUB;
        if(training_ground::Inside())out.flags|=ENR_TRAINING;
        if(!(out.flags&ENR_HUB)&&out.run&&rs::rs.live&&rs::rs.decided&&rs::rs.rerollReady&&!relic_sys::run.settled)out.flags|=ENR_IN_RUN;
        out.freeLeft=ability_reroll::Left();
    }
    return out;
}
inline void Dispatch(const ENR_Frame& frame) noexcept {
    lastHero.store(frame.hero);lastRun.store(frame.run);
    for(U32 mask=active.load(),i=0;mask;++i,mask>>=1)if((mask&1u)&&slots[i].desc.tick){
        auto copy=frame;dispatchSlot=i+1;dispatchFrame=&frame;
        (void)Invoke(i,Frame,"tick",slots[i].desc.tick,&copy);
        dispatchFrame=nullptr;dispatchSlot=0;
    }
}
void Tick() noexcept {
    if(dispatchSlot||core_services::dispatching)return;
    const auto frame=Snapshot();Dispatch(frame);
}
inline thread_local ENR_RewriteFn transform{};
int __cdecl Rewrite(UP manager,UP packet) noexcept {
    if(!Enabled(dispatchSlot)||!transform)return -1;
    __try {const int result=transform(manager,packet);if(result<0)Disable(dispatchSlot-1,"rewrite");return result;}
    __except(EXCEPTION_EXECUTE_HANDLER){Disable(dispatchSlot-1,"rewrite",GetExceptionCode());return -1;}
}
U32 __cdecl Choice(U32 id,const ENR_Choice* in,ENR_Receipt* out) noexcept {
    if(!dispatchFrame||dispatchSlot!=id||!Enabled(id)||transform||core_services::activeRequest||!in||!out)return 0;
    __try {
        if(in->size<sizeof *in||out->size<sizeof *out||in->reserved||!Owned(in->rewrite,static_cast<HMODULE>(slots[id-1].desc.module)))return 0;
        eldennr_services::ChoiceRequest q{};eldennr_services::ChoiceReceipt r{};
        q.player=dispatchFrame->player;q.data=dispatchFrame->data;q.slot=dispatchFrame->slot;q.map=dispatchFrame->rewardMap;
        q.lot=in->lot;q.packetLot=in->packetLot;q.expectedCount=in->expectedCount;q.flags=in->flags;
        q.rewrite=in->rewrite?&Rewrite:nullptr;transform=in->rewrite;
        const U32 ok=core_services::RunChoice(q,r,core_services::LiveFrame());
        transform=nullptr;
        *out={sizeof *out,r.completed,r.created,r.rejected,r.rendered,0,r.root,r.manager};
        return ok;
    }__except(EXCEPTION_EXECUTE_HANDLER){transform=nullptr;return 0;}
}
U32 __cdecl ReadGroup(UP manager,UP node,ENR_Group* out) noexcept {
    if(!Enabled(dispatchSlot)||!dispatchFrame||!(dispatchFrame->flags&ENR_READY)||!out)return 0;
    __try {
        reward_eligibility::once::Group g{};
        if(out->size<sizeof *out||!reward_eligibility::once::ReadGroup(manager,node,g,false))return 0;
        *out={sizeof *out,g.count,g.lot,U32(IsLocalRewardLot(g.lot)),{g.nodes[0],g.nodes[1],g.nodes[2]},Read<UP>(node+0x80)};
        return 1;
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
U32 __cdecl LocalLot(U32 lot) noexcept {return IsLocalRewardLot(lot)?1u:0u;}

U32 __cdecl Cards(ENR_Affix* out,U32 cap) noexcept {
    U32 n=0;
    for(U32 mask=active.load(),i=0;mask;++i,mask>>=1)if(mask&1u){
        const auto& s=slots[i];
        for(U32 k=0;k<s.desc.cardCount;++k){
            auto row=s.cards[k].v;
            if(row.flags&ENR_HIDE_TRAINING)continue;
            if(row.group)row.group|=(i+1)<<16;
            if(out&&n<cap)out[n]=row;
            ++n;
        }
    }
    return n;
}
U32 __cdecl Fonts(ENR_Font* out,U32 cap) noexcept {
    U32 n=0;
    for(U32 mask=active.load(),i=0;mask;++i,mask>>=1)if(mask&1u){
        for(U32 k=0;k<slots[i].desc.fontCount;++k){
            if(out&&n<cap)out[n]=slots[i].fonts[k].v;
            ++n;
        }
    }
    return n;
}
template<size_t N> bool TextOk(const char (&v)[N]) noexcept {
    const size_t n=strnlen_s(v,N);
    return n<N&&(!n||MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,v,int(n),nullptr,0)>0);
}
bool ValidQuest(const ENR_Quest& q,U32 id) noexcept {
    if(q.id!=id||q.size!=sizeof q||!q.tiers||q.tiers>32||q.done>q.tiers||q.count>INT32_MAX||
       q.fails>INT32_MAX||q.lost>INT32_MAX||q.paid>INT32_MAX||(q.flags&~63u)||!*q.name||
       !TextOk(q.name)||!TextOk(q.measure)||!TextOk(q.rule)||!TextOk(q.cost)||!TextOk(q.tag)||!TextOk(q.state)||!TextOk(q.hint))return false;
    for(U32 j=0;j<q.tiers;++j){
        const auto& t=q.tier[j];
        if(t.size!=sizeof t||t.goal>INT32_MAX||t.look>4||!TextOk(t.reward)||!TextOk(t.brief))return false;
    }
    return true;
}
U32 __cdecl Quests(ENR_Quest* out,U32 cap) noexcept {
    if(!out||calling[Quest])return 0;
    U32 n=0;
    for(U32 mask=active.load(),i=0;mask&&n<cap;++i,mask>>=1)if(mask&1u){
        const auto& s=slots[i];const U32 start=n;
        for(U32 k=0;k<s.desc.questCount&&n<cap;++k){
            auto& row=out[n];row={};row.size=sizeof row;row.id=s.ids[k];
            for(auto& t:row.tier)t.size=sizeof t;
            const int result=Invoke(i,Quest,"quest",s.desc.quest,s.ids[k],&row);
            if(result==0&&Enabled(i+1))continue;
            if(result!=1||!Enabled(i+1)||!ValidQuest(row,s.ids[k])){Disable(i,"quest_row");n=start;break;}
            ++n;
        }
    }
    return n;
}
float __cdecl Scale(const ENR_Enemy* input) noexcept {
    if(!input||input->size<sizeof *input)return 1.f;
    float hp=input->hpRate;
    for(U32 mask=active.load(),i=0;mask;++i,mask>>=1)if((mask&1u)&&slots[i].desc.hp){
        auto e=*input;e.hpRate=hp;
        double factor=1;
        if(Invoke(i,Hp,"enemy_hp",slots[i].desc.hp,&e,&factor)<0)continue;
        const double next=double(hp)*factor;
        if(!(factor>0)||!std::isfinite(next)||next>3.402823466e38||float(next)<=0){Disable(i,"enemy_multiplier");continue;}
        hp=float(next);
    }
    return hp;
}
inline const EnrHost host{sizeof host,1,&Generation,&Cards,&Fonts,&Quests,&Scale};
inline const ENR_Api api{sizeof api,ENR_REVISION,
    ENR_CARDS|ENR_FRAME|ENR_CHOICE|ENR_HIT|ENR_EFFECT|ENR_REROLL|ENR_QUESTS|ENR_HP|ENR_FONTS|ENR_PEERS,
    &Register,&Hero,&Choice,&host,&ReadGroup,&LocalLot,&Enabled};
}
extern "C" __declspec(dllexport) const ENR_Api* __cdecl EldenNR_PackApiV1(U32 size,U32 revision) noexcept {
    return revision==ENR_REVISION&&size>=ENR_THROUGH(registerPack)&&size<=sizeof(ENR_Api)&&!(size&7u)?&pack_v1::api:nullptr;
}

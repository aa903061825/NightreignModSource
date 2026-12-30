#pragma once
// 圆桌认队友：表情轮盘（EmoteNetwork.cpp）和换装（WardrobeSync.cpp）共用这一份。
//
// 无缝联机的圆桌里，原生会话表要到出发时才有记录，NativeReader 认不出远端角色是谁
// （日志 native_session_table_empty）。房间的 Steam 大厅（RevenantFix 房间桥给出大厅号，
// 和永夜同一个接口）仍列着成员。规则：
//  1. 每位玩家把自己的角色名（PlayerGameData+0x9C，16 个 UTF-16）写进自己的大厅成员数据。
//     成员数据只有本人能写，所以“这个名字是谁报的”由 Steam 认证。
//     离开房间时 Steam（gbe 也是）会清掉成员数据，再进来还是同一个房间号：每轮读回自己的，没了就补报。
//  2. 本机一个没认出的远端角色，名字只对上一位未认出的成员，这位成员也只对上这一个角色，才认。
//     重名、读不到名字都不认。没报名字的成员先用他本次运行里报过的名字，
//     从没报过的（旧版本）用 Steam 昵称代替比较。
//  3. 认过的同一角色对象下一轮沿用；成员离开大厅或角色名变了就作废。
//  4. 还剩恰好一个角色、一位成员时按排除法认（原有规则）。
// 这里只决定“这个角色是哪个 Steam 账号”，不放宽收包：消息仍须来自已认出、角色在场的队友。
#include "PeerNetworkIdentity.h"
#include <cstdio>
#include <cwchar>

namespace meter_peer {
struct RoomName {
    wchar_t text[16]{}; unsigned length=0;
    bool Valid() const noexcept {return length>0;}
    bool Same(const RoomName& o) const noexcept {return length&&length==o.length&&std::wmemcmp(text,o.text,length)==0;}
    void Utf8(char* out,std::size_t size) const noexcept {
        if(!out||!size)return;out[0]=0;
        if(!length){std::snprintf(out,size,"-");return;}
        wchar_t tmp[17]{};std::memcpy(tmp,text,length*sizeof(wchar_t));
        for(unsigned i=0;i<length;++i)if(tmp[i]==L'|'||tmp[i]==L' '||tmp[i]==L'"')tmp[i]=L'_';
        if(!WideCharToMultiByte(CP_UTF8,0,tmp,-1,out,static_cast<int>(size),nullptr,nullptr))std::snprintf(out,size,"?");
    }
};
// ChrIns+0x5A0 → PlayerGameData（NativeReader::Initialize 已核对这条读取指令）；+0x9C 角色名（RevenantFix 同一字段）。
inline bool ReadActorName(U64 actor,RoomName& out) noexcept {
    out={};U64 pgd=0;wchar_t raw[16]{};
    if(!Pointer(actor)||!Read(actor+0x5a0,pgd)||!Pointer(pgd)||!Read(pgd+0x9c,raw))return false;
    unsigned n=0;for(;n<16&&raw[n];++n)if(raw[n]<32)return false;
    if(!n)return false;
    std::memcpy(out.text,raw,n*sizeof(wchar_t));out.length=n;return true;
}

class RoomIdentity {
public:
    static constexpr const char* Key="eldennr_room_name_v1";
    struct Pending {U64 actor=0,handle=0;};
    enum class Via:unsigned char {None,Name,Cached,Single};
    struct Result {U64 id=0;Via via=Via::None;bool fresh=false;};
    static const char* Name(Via v) noexcept {
        switch(v){case Via::Name:return "room_name";case Via::Cached:return "room_cached";case Via::Single:return "lobby_single";default:return "none";}
    }

    void Bind(HMODULE module) noexcept {
        if(!module)return;
        __try {
            if(!matchmaking_){auto get=reinterpret_cast<Getter>(GetProcAddress(module,"SteamAPI_SteamMatchmaking_v009"));if(get)matchmaking_=get();}
            if(!friends_){auto get=reinterpret_cast<Getter>(GetProcAddress(module,"SteamAPI_SteamFriends_v017"));if(get)friends_=get();}
            count_=reinterpret_cast<CountFn>(GetProcAddress(module,"SteamAPI_ISteamMatchmaking_GetNumLobbyMembers"));
            member_=reinterpret_cast<MemberFn>(GetProcAddress(module,"SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex"));
            getData_=reinterpret_cast<GetDataFn>(GetProcAddress(module,"SteamAPI_ISteamMatchmaking_GetLobbyMemberData"));
            setData_=reinterpret_cast<SetDataFn>(GetProcAddress(module,"SteamAPI_ISteamMatchmaking_SetLobbyMemberData"));
            persona_=reinterpret_cast<PersonaFn>(GetProcAddress(module,"SteamAPI_ISteamFriends_GetFriendPersonaName"));
        }__except(EXCEPTION_EXECUTE_HANDLER){matchmaking_=nullptr;friends_=nullptr;}
    }

    // pending：原生认不出的在场远端角色；hidden：另外还有几个连句柄都读不到的远端角色；
    // bound：已认出的 Steam ID。results[i] 对应 pending[i]。layoutVerified＝NativeReader::ready。
    // 每次调用都会（变化时才）把本机角色名写进所在大厅的成员数据。
    std::size_t Resolve(U64 self,U64 localActor,bool layoutVerified,const Pending* pending,std::size_t n,std::size_t hidden,
                        const U64* bound,std::size_t nb,Result* results) noexcept {
        for(std::size_t i=0;i<n;++i)results[i]={};
        report_={};report_.pending=static_cast<unsigned>(n);
        if(!Individual(self)||!matchmaking_||!count_||!member_)return 0;
        RoomName own{};
        if(layoutVerified)(void)ReadActorName(localActor,own);
        report_.ownName=own;
        U64 lobbies[3]{};const std::size_t lobbyCount=Lobbies(lobbies);
        report_.bridge=lobbyCount!=kBridgeFailed;
        // 读大厅：只用包含自己的那个；每个包含自己的大厅都报一次名字。
        Member members[kMax]{};std::size_t m=0;bool found=false;
        if(report_.bridge)for(std::size_t l=0;l<lobbyCount;++l) {
            Member list[kMax]{};std::size_t ln=0;bool hasSelf=false;
            if(!ReadLobby(lobbies[l],self,list,ln,hasSelf)||!hasSelf)continue;
            if(own.Valid())Publish(lobbies[l],self,own);
            if(!found){found=true;report_.lobby=lobbies[l];m=ln;for(std::size_t i=0;i<ln;++i)members[i]=list[i];}
        }
        report_.members=static_cast<unsigned>(m);
        for(std::size_t i=0;i<m;++i)if(members[i].claimed)++report_.claims;
        // 候选：大厅里的其他人，去掉已认出的。
        bool open[kMax]{};
        for(std::size_t i=0;i<m;++i){open[i]=true;for(std::size_t j=0;j<nb;++j)if(bound[j]==members[i].id)open[i]=false;}
        RoomName names[kMax]{};bool todo[kMax]{};
        const std::size_t pn=n<kMax?n:kMax;
        for(std::size_t i=0;i<pn;++i){todo[i]=true;if(layoutVerified&&ReadActorName(pending[i].actor,names[i]))++report_.named;report_.actorNames[i]=names[i];}
        report_.shownActors=static_cast<unsigned>(pn);
        std::size_t resolved=0;
        auto take=[&](std::size_t i,U64 id,Via via) noexcept {
            results[i].id=id;results[i].via=via;todo[i]=false;++resolved;
            for(std::size_t k=0;k<m;++k)if(members[k].id==id)open[k]=false;
        };
        // 3. 沿用：同一角色对象、句柄未变；名字读得到时必须没变；大厅读得到时成员必须还在。
        for(std::size_t i=0;i<pn;++i) {
            const Cached* c=FindCache(pending[i].actor,pending[i].handle);
            if(!c)continue;
            if(names[i].Valid()&&c->name.Valid()&&!names[i].Same(c->name))continue;
            bool alreadyBound=false;for(std::size_t j=0;j<nb;++j)if(bound[j]==c->id)alreadyBound=true;
            if(alreadyBound)continue;
            if(found){bool inLobby=false;for(std::size_t k=0;k<m;++k)if(members[k].id==c->id&&open[k])inLobby=true;if(!inLobby)continue;}
            else if(report_.bridge)continue;   // 大厅能读、但自己不在任何大厅里：作废
            bool dup=false;for(std::size_t j=0;j<i;++j)if(results[j].id==c->id)dup=true;
            if(dup)continue;
            take(i,c->id,Via::Cached);
        }
        // 2. 名字一一对应。
        if(found)for(std::size_t i=0;i<pn;++i) {
            if(!todo[i]||!names[i].Valid())continue;
            std::size_t hit=kMax,hits=0;
            for(std::size_t k=0;k<m;++k)if(open[k]&&members[k].key.Same(names[i])){hit=k;++hits;}
            if(hits!=1){if(hits>1)++report_.ambiguous;continue;}
            std::size_t back=0;
            for(std::size_t j=0;j<pn;++j)if(todo[j]&&names[j].Same(members[hit].key))++back;
            if(back!=1){++report_.ambiguous;continue;}
            take(i,members[hit].id,Via::Name);
        }
        // 4. 排除法：恰好剩一个角色、一位成员，且没有读不到句柄的角色。
        if(found&&!hidden) {
            std::size_t left=0,row=0,cands=0,cand=0;
            for(std::size_t i=0;i<pn;++i)if(todo[i]){++left;row=i;}
            for(std::size_t k=0;k<m;++k)if(open[k]){++cands;cand=k;}
            if(left==1&&cands==1){
                // 名字读得到、成员也报了名字而两者不同时不认：说明这个角色不是这位成员。
                if(!(names[row].Valid()&&members[cand].claimed&&!names[row].Same(members[cand].key)))take(row,members[cand].id,Via::Single);
            }
        }
        // 更新沿用表：只保留本轮认出的。
        Cached next[kMax]{};std::size_t cn=0;
        for(std::size_t i=0;i<pn;++i)if(results[i].id&&cn<kMax) {
            const Cached* c=FindCache(pending[i].actor,pending[i].handle);
            results[i].fresh=!c||c->id!=results[i].id;
            next[cn++]=Cached{pending[i].actor,pending[i].handle,results[i].id,names[i].Valid()?names[i]:(c?c->name:RoomName{})};
        }
        for(std::size_t i=0;i<kMax;++i)cache_[i]=i<cn?next[i]:Cached{};
        report_.matched=static_cast<unsigned>(resolved);
        for(std::size_t i=0;i<m&&i<kMax;++i){report_.memberIds[i]=members[i].id;report_.memberKeys[i]=members[i].key;report_.memberClaimed[i]=members[i].claimed;report_.memberKnown[i]=members[i].known;}
        return resolved;
    }

    // 状态有变化时写一行诊断（含双方名字，方便实机对照）；没变返回 false。
    bool Describe(char* out,std::size_t size) noexcept {
        if(!out||size<64)return false;
        char own[64]{};report_.ownName.Utf8(own,sizeof own);
        int w=std::snprintf(out,size,"lobby=%llu|bridge=%u|members=%u|claims=%u|published=%u|own=%s|pending=%u|named=%u|matched=%u|ambiguous=%u|actors=",
            report_.lobby,report_.bridge?1U:0U,report_.members,report_.claims,publishedOk_?1U:0U,own,report_.pending,report_.named,report_.matched,report_.ambiguous);
        for(unsigned i=0;i<report_.shownActors&&w>0&&static_cast<std::size_t>(w)<size;++i){char t[64]{};report_.actorNames[i].Utf8(t,sizeof t);w+=std::snprintf(out+w,size-w,"%s%s",i?",":"",t);}
        if(w>0&&static_cast<std::size_t>(w)<size)w+=std::snprintf(out+w,size-w,"|peers=");
        for(unsigned i=0;i<report_.members&&i<kMax&&w>0&&static_cast<std::size_t>(w)<size;++i){char t[64]{};report_.memberKeys[i].Utf8(t,sizeof t);w+=std::snprintf(out+w,size-w,"%s%llu:%s:%s",i?",":"",report_.memberIds[i],report_.memberClaimed[i]?"claim":report_.memberKnown[i]?"known":"persona",t);}
        if(w<=0)return false;
        U64 h=1469598103934665603ULL;for(int i=0;i<w&&static_cast<std::size_t>(i)<size;++i){h^=static_cast<unsigned char>(out[i]);h*=1099511628211ULL;}
        if(h==lastDescribe_)return false;
        lastDescribe_=h;return true;
    }
    U64 Lobby() const noexcept {return report_.lobby;}

private:
    static constexpr std::size_t kMax=16,kBridgeFailed=static_cast<std::size_t>(-1);
    static constexpr U64 kRepublishMs=5000;   // 读不回自己报的名字时，隔这么久才再写一次
    using Getter=void*(__cdecl*)();
    using CountFn=int(__cdecl*)(void*,U64);
    using MemberFn=U64(__cdecl*)(void*,U64,int);
    using GetDataFn=const char*(__cdecl*)(void*,U64,U64,const char*);
    using SetDataFn=void(__cdecl*)(void*,U64,const char*,const char*);
    using PersonaFn=const char*(__cdecl*)(void*,U64);
    struct Snapshot {
        std::uint32_t version=1,size=sizeof(Snapshot);
        U64 master=0,savedMaster=0,expedition=0,owner=0,self=0,generation=0,revision=0;
        std::uint32_t nativeLive=0,reserved=0;
    };
    using Query=std::uint32_t(__cdecl*)(Snapshot*);
    struct Member {U64 id=0;RoomName key{};bool claimed=false,known=false;};
    struct Known {U64 id=0;RoomName name{};};
    struct Cached {U64 actor=0,handle=0,id=0;RoomName name{};};
    struct Published {U64 lobby=0;RoomName name{};U64 at=0;};
    struct Report {
        U64 lobby=0;bool bridge=false;unsigned members=0,claims=0,pending=0,named=0,matched=0,ambiguous=0,shownActors=0;
        RoomName ownName{};RoomName actorNames[kMax]{};U64 memberIds[kMax]{};RoomName memberKeys[kMax]{};bool memberClaimed[kMax]{},memberKnown[kMax]{};
    };
    void* matchmaking_=nullptr;void* friends_=nullptr;
    CountFn count_=nullptr;MemberFn member_=nullptr;GetDataFn getData_=nullptr;SetDataFn setData_=nullptr;PersonaFn persona_=nullptr;
    Cached cache_[kMax]{};Known known_[kMax]{};std::size_t knownNext_=0;Published published_[3]{};bool publishedOk_=false;Report report_{};U64 lastDescribe_=0;

    const Cached* FindCache(U64 actor,U64 handle) const noexcept {
        for(const auto& c:cache_)if(c.id&&c.actor==actor&&c.handle==handle)return &c;
        return nullptr;
    }
    // RevenantFix 房间桥（EldenNR_ReconnectAbyssTransportV1，只读调用，不改 RF）。
    std::size_t Lobbies(U64 (&out)[3]) const noexcept {
        const HMODULE module=GetModuleHandleW(L"RevenantFix.dll");
        const auto query=module?reinterpret_cast<Query>(GetProcAddress(module,"EldenNR_ReconnectAbyssTransportV1")):nullptr;
        if(!query)return kBridgeFailed;
        Snapshot s{};
        __try{if(query(&s)!=1||s.version!=1||s.size!=sizeof(s))return kBridgeFailed;}
        __except(EXCEPTION_EXECUTE_HANDLER){return kBridgeFailed;}
        std::size_t n=0;
        for(const U64 lobby:{s.nativeLive?s.expedition:0,s.master,s.expedition}) {
            if(!lobby)continue;bool dup=false;for(std::size_t i=0;i<n;++i)if(out[i]==lobby)dup=true;
            if(!dup&&n<3)out[n++]=lobby;
        }
        return n;
    }
    bool ReadLobby(U64 lobby,U64 self,Member* out,std::size_t& n,bool& hasSelf) noexcept {
        n=0;hasSelf=false;
        __try {
            const int total=count_(matchmaking_,lobby);
            if(total<1||total>static_cast<int>(kMax))return false;
            for(int i=0;i<total;++i) {
                const U64 id=member_(matchmaking_,lobby,i);
                if(id==self){hasSelf=true;continue;}
                if(!Individual(id)||n>=kMax)continue;
                Member& m=out[n++];m.id=id;
                m.claimed=getData_&&Decode(getData_(matchmaking_,lobby,id,Key),m.key);
                Known* k=nullptr;for(auto& e:known_)if(e.id==id){k=&e;break;}
                if(m.claimed) {
                    if(!k){k=&known_[knownNext_];knownNext_=(knownNext_+1)%kMax;}
                    *k=Known{id,m.key};
                }
                else if(k){m.key=k->name;m.known=true;}
                else if(persona_&&friends_)FromUtf8(persona_(friends_,id),m.key);
            }
        }__except(EXCEPTION_EXECUTE_HANDLER){n=0;return false;}
        return true;
    }
    // 自己在这个大厅里报的名字还在不在；没有读取接口时当作还在。
    bool Holds(U64 lobby,U64 self,const RoomName& own) const noexcept {
        if(!getData_)return true;
        RoomName now{};
        __try{return Decode(getData_(matchmaking_,lobby,self,Key),now)&&now.Same(own);}__except(EXCEPTION_EXECUTE_HANDLER){return true;}
    }
    void Publish(U64 lobby,U64 self,const RoomName& own) noexcept {
        if(!setData_)return;
        const U64 now=GetTickCount64();
        Published* slot=nullptr;
        for(auto& p:published_)if(p.lobby==lobby){slot=&p;break;}
        if(slot&&slot->name.Same(own)&&(now-slot->at<kRepublishMs||Holds(lobby,self,own)))return;
        if(slot&&slot->at&&now-slot->at<1000)return;   // 名字变了也最多每秒写一次
        if(!slot){slot=&published_[0];for(auto& p:published_)if(!p.lobby){slot=&p;break;}if(slot->lobby)for(auto& p:published_)if(p.at<slot->at)slot=&p;}
        char value[8+16*4+1]{};Encode(own,value,sizeof value);
        bool ok=true;
        __try{setData_(matchmaking_,lobby,Key,value);}__except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
        slot->lobby=lobby;slot->at=now;slot->name=ok?own:RoomName{};publishedOk_=ok;
    }
    // "1:" + 每个 UTF-16 码元 4 位十六进制。
    static void Encode(const RoomName& name,char* out,std::size_t size) noexcept {
        static const char hex[]="0123456789abcdef";
        std::size_t w=0;if(size<3){if(size)out[0]=0;return;}
        out[w++]='1';out[w++]=':';
        for(unsigned i=0;i<name.length&&w+4<size;++i){const unsigned v=static_cast<unsigned short>(name.text[i]);out[w++]=hex[(v>>12)&15];out[w++]=hex[(v>>8)&15];out[w++]=hex[(v>>4)&15];out[w++]=hex[v&15];}
        out[w]=0;
    }
    static bool Decode(const char* value,RoomName& out) noexcept {
        out={};char text[80]{};
        if(!value)return false;
        std::size_t len=0;for(;len<sizeof(text)-1&&value[len];++len)text[len]=value[len];
        if(value[len]||len<6||text[0]!='1'||text[1]!=':'||(len-2)%4)return false;
        const std::size_t units=(len-2)/4;if(units>16)return false;
        for(std::size_t i=0;i<units;++i) {
            unsigned v=0;
            for(std::size_t k=0;k<4;++k){const char c=text[2+i*4+k];v<<=4;
                if(c>='0'&&c<='9')v|=static_cast<unsigned>(c-'0');else if(c>='a'&&c<='f')v|=static_cast<unsigned>(c-'a'+10);else return false;}
            if(v<32)return false;
            out.text[i]=static_cast<wchar_t>(v);
        }
        out.length=static_cast<unsigned>(units);return true;
    }
    static bool FromUtf8(const char* value,RoomName& out) noexcept {
        out={};if(!value||!value[0])return false;
        char text[128]{};std::size_t len=0;for(;len<sizeof(text)-1&&value[len];++len)text[len]=value[len];
        wchar_t wide[130]{};
        const int units=MultiByteToWideChar(CP_UTF8,0,text,static_cast<int>(len),wide,128);
        if(units<=0)return false;
        const unsigned n=units>16?16U:static_cast<unsigned>(units);
        for(unsigned i=0;i<n;++i)if(wide[i]<32)return false;
        std::memcpy(out.text,wide,n*sizeof(wchar_t));out.length=n;return true;
    }
};
}

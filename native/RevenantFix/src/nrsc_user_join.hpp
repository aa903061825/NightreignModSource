#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace eldennr::lan {
// Shipped NRSC 1.1.3, SHA256 243eec92...ce24e. The registered 333
// GameLobbyJoinRequested handler queues a user intent, never a success result.
inline constexpr unsigned char UserJoinEntry[]={
    0xf3,0x0f,0x1e,0xfa,0x48,0x8b,0x81,0x38,0xff,0xff,0xff,
    0x4c,0x8b,0x02,0x4c,0x89,0x80,0x30,0x01,0x00,0x00,
    0x48,0x8b,0x52,0x08,0x48,0x89,0x90,0x38,0x01,0x00,0x00,
    0x48,0x8b,0x81,0x38,0xff,0xff,0xff,0x48,0x83,0x08,0x10,0xc3};
struct UserJoinRoute { std::uint64_t callback=0,state=0,entry=0,self=0,flags=0; };
struct UserJoinIntent { std::uint64_t lobby=0,friendId=0; };
static_assert(sizeof(UserJoinIntent)==16);
template<class Read> UserJoinRoute ResolveUserJoinRoute(std::uint64_t base,Read read) {
    UserJoinRoute out{};
    if(!base)return out;
    for(unsigned i=0;i<sizeof(UserJoinEntry);++i)
        if(read(base+0x643c0+i,1)!=UserJoinEntry[i])return out;
    const auto root=read(base+0x182ff0,8);
    if(!root)return out;
    const auto callback=root+0x2b8,state=read(root+0x1f0,8);
    if(!state || read(callback,8)!=base+0x147890 ||
       (read(callback+8,1)&1)==0 || read(callback+12,4)!=333 ||
       read(base+0x147898,8)!=base+0x643c0 ||
       read(base+0x1478a0,8)!=base+0x4aa60 ||
       read(root+0x268,8)!=base+0x147750 || read(root+0x274,4)!=504 ||
       read(root+0x258,8)!=base+0x147710 || read(root+0x264,4)!=513)return out;
    out={callback,state,base+0x643c0,read(state+8,8),read(state,8)};
    return out;
}
inline bool ValidUserJoinIntent(const UserJoinRoute& route,const UserJoinIntent& intent,
    std::uint64_t expectedSelf,std::uint64_t verifiedOwner,bool verifiedMaster) noexcept {
    return route.callback && route.state && route.entry && expectedSelf &&
        route.self==expectedSelf && !(route.flags&0x10) && intent.lobby &&
        intent.friendId && intent.friendId!=expectedSelf &&
        intent.friendId==verifiedOwner && verifiedMaster;
}
// The queued intent is bit 0x10 plus lobby/friend at +0x130/+0x138. nrsc's
// LobbyDataUpdate (505) handler clears the bit; the LAN emulator sends that
// update only after RequestLobbyData, real Steam on its own.
inline constexpr std::uint64_t IntentBit=0x10;
struct QueuedIntent { std::uint64_t flags=0,lobby=0,friendId=0; };
template<class Read> QueuedIntent ReadQueuedIntent(std::uint64_t state,Read read) {
    if(!state)return {};
    return {read(state,8),read(state+0x130,8),read(state+0x138,8)};
}
inline bool IsOwnQueuedIntent(const QueuedIntent& queued,const UserJoinIntent& own) noexcept {
    return own.lobby && own.friendId && (queued.flags&IntentBit) &&
        queued.lobby==own.lobby && queued.friendId==own.friendId;
}
// Takes back an intent this module queued and nrsc never checked, leaving the
// state nrsc's own 505 failure path leaves: slot zeroed, bit cleared. An intent
// from a Steam or emulator invite (other lobby or friend) stays untouched.
template<class Read,class Write> bool WithdrawOwnUserJoinIntent(std::uint64_t state,
    const UserJoinIntent& own,Read read,Write write) {
    const auto queued=ReadQueuedIntent(state,read);
    if(!IsOwnQueuedIntent(queued,own))return false;
    return write(state+0x130,0) && write(state+0x138,0) && write(state,queued.flags&~IntentBit);
}
// LAN join by host invite. Calling nrsc's 333 entry alone reaches only nrsc: the
// game registers its own 333 handler (nightreign.exe, next to its 505/506), and
// that one starts the join (check passed, nobody joined). So the
// joiner names the room in its rich presence, and the host whose master lobby it
// is answers with the emulator's lobby invite; with the overlay off the joiner's
// emulator turns that into a real 333 for every registered handler.
inline constexpr char JoinAskKey[]="eldennr.lan.join.v1";
struct JoinAsk { std::uint64_t master=0,owner=0,request=0; };
inline bool FormatJoinAsk(const JoinAsk& ask,char* out,std::size_t cap) noexcept {
    static constexpr char hex[]="0123456789abcdef";
    if(!out || cap<1+1+16+1+16+1+20+1 || !ask.master || !ask.owner || !ask.request)return false;
    std::size_t n=0;out[n++]='1';out[n++]=':';
    for(const auto value:{ask.master,ask.owner}) {
        for(int shift=60;shift>=0;shift-=4)out[n++]=hex[(value>>shift)&15];
        out[n++]=':';
    }
    char digits[20];int count=0;
    for(auto value=ask.request;value;value/=10)digits[count++]=static_cast<char>('0'+value%10);
    while(count)out[n++]=digits[--count];
    out[n]=0;return true;
}
inline bool ParseJoinAsk(const char* text,JoinAsk* out) noexcept {
    if(!out)return false;
    *out={};
    if(!text || text[0]!='1' || text[1]!=':')return false;
    const char* p=text+2;JoinAsk ask{};
    for(auto* field:{&ask.master,&ask.owner}) {
        for(int i=0;i<16;++i,++p) {
            const char c=*p;const int digit=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;
            if(digit<0)return false;
            *field=(*field<<4)|static_cast<std::uint64_t>(digit);
        }
        if(*p++!=':')return false;
    }
    int count=0;
    for(;*p;++p,++count) {
        if(*p<'0' || *p>'9' || count==20)return false;
        const std::uint64_t digit=static_cast<std::uint64_t>(*p-'0');
        if(ask.request>(~std::uint64_t{0}-digit)/10)return false;
        ask.request=ask.request*10+digit;
    }
    if(!count || !ask.master || !ask.owner || !ask.request)return false;
    *out=ask;return true;
}
// Host side: only its own master lobby, only to someone else.
inline bool HostShouldInvite(const JoinAsk& ask,std::uint64_t asker,std::uint64_t self,
    std::uint64_t master,std::uint64_t owner) noexcept {
    return ask.request && asker && self && asker!=self && master && owner==self &&
        ask.master==master && ask.owner==self;
}
// One invite per (asker, request); a retry from the joiner is a new request.
struct InviteMemo { std::uint64_t asker=0,request=0; };
template<std::size_t N> bool RememberInvite(InviteMemo (&memo)[N],std::uint64_t asker,std::uint64_t request) noexcept {
    InviteMemo* slot=nullptr;
    for(auto& entry:memo) {
        if(entry.asker==asker) {if(entry.request==request)return false;slot=&entry;break;}
        if(!slot && !entry.asker)slot=&entry;
    }
    if(!slot) {for(std::size_t i=1;i<N;++i)memo[i-1]=memo[i];slot=&memo[N-1];}
    *slot={asker,request};return true;
}
// Real Steam: the game's own 333 handler, the one that enters the room. Calling nrsc's alone passed nrsc's check and
// joined nobody (LAN ; Steam LAN , 44 of 44 finished requests timed out). nightreign.exe 1.3.3.0:
// 0x2583970 keeps its Steam event object at 0x46fcb18 and 0x2588b99 registers object+0x200 for 333. The handler
// (0x258a2a0) hands the 16 bytes to its listeners; the one there is (0x2581470) copies them into a locked queue.
inline constexpr std::uint64_t GameEventsRva=0x46fcb18,GameJoinVtableRva=0x326a238,GameRunRva=0x2589bb0,
    GameJoinHandlerRva=0x258a2a0,GameJoinListenerRva=0x2581470;
inline constexpr unsigned char GameRunEntry[]={0x48,0x8b,0xc1,0x48,0x8b,0x49,0x10,0x48,0xff,0x60,0x18};
// missing: 0 = usable, otherwise the check that failed (logged; nothing is called then).
struct GameJoinRoute { std::uint64_t callback=0,entry=0; unsigned missing=1; };
template<class Read> GameJoinRoute ResolveGameJoinRoute(std::uint64_t game,Read read) {
    GameJoinRoute out{};
    if(!game)return out;
    out.missing=2;
    const auto object=read(game+GameEventsRva,8);
    if(!object)return out;
    const auto callback=object+0x200;
    out.missing=3;
    if(read(callback,8)!=game+GameJoinVtableRva || read(game+GameJoinVtableRva+8,8)!=game+GameRunRva)return out;
    out.missing=4;
    if((read(callback+8,1)&1)==0 || read(callback+12,4)!=333)return out;
    out.missing=5;
    if(read(callback+0x10,8)!=object || read(callback+0x18,8)!=game+GameJoinHandlerRva)return out;
    out.missing=6;
    for(unsigned i=0;i<sizeof(GameRunEntry);++i)
        if(read(game+GameRunRva+i,1)!=GameRunEntry[i])return out;
    out.missing=7;
    const auto first=read(object+0x110,8),last=read(object+0x118,8);
    if(!first || last<=first || ((last-first)&15) || last-first>16*16)return out;
    for(auto at=first;at<last;at+=16)
        if(read(at,8)==game+GameJoinListenerRva && read(at+8,8)) {
            out={callback,game+GameRunRva,0};
            return out;
        }
    return out;
}
template<class Call> bool DispatchUserJoinIntent(const UserJoinRoute& route,
    const UserJoinIntent& intent,std::uint64_t self,std::uint64_t owner,
    bool master,Call call) {
    if(!ValidUserJoinIntent(route,intent,self,owner,master))return false;
    call(route.entry,route.callback,&intent);
    return true; // Request dispatched; original game confirmation is separate.
}
}

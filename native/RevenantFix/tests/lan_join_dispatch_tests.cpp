#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../src/nrsc_user_join.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace eldennr::lan;
int main() {
    unsigned checks=0,calls=0;
    const auto check=[&](bool ok,const char* name){++checks;if(!ok){std::fprintf(stderr,"FAIL %s\n",name);std::exit(1);}};
    auto* image=static_cast<unsigned char*>(VirtualAlloc(nullptr,0x190000,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    check(image!=nullptr,"isolated_image_allocated");
    const auto base=reinterpret_cast<std::uint64_t>(image),root=base+0x170000,state=base+0x171000;
    const auto put=[&](std::uint64_t address,std::uint64_t value,unsigned bytes=8){std::memcpy(reinterpret_cast<void*>(address),&value,bytes);};
    const auto read=[](std::uint64_t address,unsigned bytes){std::uint64_t v=0;std::memcpy(&v,reinterpret_cast<const void*>(address),bytes);return v;};
    std::memcpy(image+0x643c0,UserJoinEntry,sizeof(UserJoinEntry));
    put(base+0x182ff0,root);put(root+0x1f0,state);put(state+8,123);
    put(root+0x2b8,base+0x147890);put(root+0x2c0,1,1);put(root+0x2c4,333,4);
    put(base+0x147898,base+0x643c0);put(base+0x1478a0,base+0x4aa60);
    put(root+0x268,base+0x147750);put(root+0x274,504,4);
    put(root+0x258,base+0x147710);put(root+0x264,513,4);
    auto route=ResolveUserJoinRoute(base,read);
    check(route.callback==root+0x2b8 && route.state==state && route.self==123,"registered_original_333_route_resolved_without_prior_lobby");
    UserJoinIntent intent{456,789};
    auto invoke=[&](std::uint64_t entry,std::uint64_t callback,const UserJoinIntent* value) {
        ++calls;using Fn=void(__fastcall*)(void*,const UserJoinIntent*);
        reinterpret_cast<Fn>(entry)(reinterpret_cast<void*>(callback),value);
    };
    check(!DispatchUserJoinIntent(route,intent,124,789,true,invoke),"account_mismatch_rejected");
    check(!DispatchUserJoinIntent(route,intent,123,790,true,invoke),"changed_real_backend_owner_rejected");
    check(!DispatchUserJoinIntent(route,intent,123,789,false,invoke),"non_master_lobby_rejected");
    UserJoinIntent self{456,123};check(!DispatchUserJoinIntent(route,self,123,123,true,invoke),"self_join_rejected");
    UserJoinIntent empty{0,789};check(!DispatchUserJoinIntent(route,empty,123,789,true,invoke),"empty_room_rejected");
    check(calls==0 && read(state,8)==0 && read(state+0x130,8)==0,"negative_cases_have_no_request_or_state_write");
    DWORD old=0;check(VirtualProtect(image+0x64000,0x1000,PAGE_EXECUTE_READ,&old)!=0,"only_own_handler_page_executable");
    FlushInstructionCache(GetCurrentProcess(),image+0x643c0,sizeof(UserJoinEntry));
    check(DispatchUserJoinIntent(route,intent,123,789,true,invoke),"local_user_intent_dispatched_to_original_handler");
    check(calls==1 && read(state,8)==0x10,"original_handler_queued_request_bit");
    check(read(state+0x130,8)==456 && read(state+0x138,8)==789,"exact_request_tuple_read_back");
    check(read(state+0x120,8)==0 && read(state+0x128,8)==0,"original_request_does_not_forge_lobby_enter_or_owner");
    route=ResolveUserJoinRoute(base,read);
    check(!DispatchUserJoinIntent(route,intent,123,789,true,invoke) && calls==1,"pending_native_request_not_overwritten_or_duplicated");
    // LAN: no lobby-data update ever reached nrsc, the bit stayed set and every retry was refused.
    const auto write=[&](std::uint64_t address,std::uint64_t value){put(address,value);return true;};
    check(IsOwnQueuedIntent(ReadQueuedIntent(state,read),intent),"unchecked_own_intent_recognised");
    put(state,0x14); // an unrelated nrsc bit must survive
    check(!WithdrawOwnUserJoinIntent(state,UserJoinIntent{456,790},read,write) && read(state+0x138,8)==789,"intent_from_other_friend_kept");
    check(!WithdrawOwnUserJoinIntent(state,UserJoinIntent{457,789},read,write) && read(state,8)==0x14,"intent_for_other_lobby_kept");
    put(state,0x4);
    check(!WithdrawOwnUserJoinIntent(state,intent,read,write) && read(state+0x130,8)==456,"intent_already_checked_by_nrsc_not_withdrawn");
    put(state,0x14);
    check(WithdrawOwnUserJoinIntent(state,intent,read,write),"own_unchecked_intent_withdrawn");
    check(read(state,8)==0x4 && read(state+0x130,8)==0 && read(state+0x138,8)==0,"withdraw_leaves_nrsc_failure_state_and_other_bits");
    check(!WithdrawOwnUserJoinIntent(state,intent,read,write),"second_withdraw_is_a_no_op");
    route=ResolveUserJoinRoute(base,read);
    check(DispatchUserJoinIntent(route,intent,123,789,true,invoke) && calls==2 && read(state,8)==0x14,"retry_after_withdraw_dispatches_again");
    check(!WithdrawOwnUserJoinIntent(0,intent,read,write),"missing_state_rejected");
    put(state,0);put(root+0x2c4,505,4);
    check(!ResolveUserJoinRoute(base,read).callback,"success_callback_cannot_be_used_as_user_request");
    put(root+0x2c4,333,4);put(root+0x2c0,0,1);
    check(!ResolveUserJoinRoute(base,read).callback,"unregistered_callback_rejected");
    put(root+0x2c0,1,1);put(base+0x147898,base+0x647b0);
    check(!ResolveUserJoinRoute(base,read).callback,"wrong_callback_target_rejected");
    put(base+0x147898,base+0x643c0);put(root+0x274,505,4);
    check(!ResolveUserJoinRoute(base,read).callback,"wrong_adjacent_control_layout_rejected");
    put(root+0x274,504,4);VirtualProtect(image+0x64000,0x1000,PAGE_READWRITE,&old);image[0x643c0]=0x90;
    check(!ResolveUserJoinRoute(base,read).callback,"unknown_binary_entry_rejected");
    VirtualFree(image,0,MEM_RELEASE);
    //  real Steam: the same event also goes to the game's own handler, found through its event object.
    {
        auto* game=static_cast<unsigned char*>(VirtualAlloc(nullptr,0x4800000,MEM_RESERVE,PAGE_READWRITE));
        check(game!=nullptr,"isolated_game_image_reserved");
        const auto g=reinterpret_cast<std::uint64_t>(game);
        const auto commit=[&](std::uint64_t rva){return VirtualAlloc(game+(rva&~0xfffull),0x2000,MEM_COMMIT,PAGE_READWRITE)!=nullptr;};
        check(commit(GameEventsRva) && commit(GameJoinVtableRva) && commit(GameRunRva) && commit(GameJoinHandlerRva),"isolated_game_image_committed");
        const auto object=g+GameEventsRva+0x18,callback=object+0x200,listeners=g+GameEventsRva+0x800;
        check(ResolveGameJoinRoute(0,read).missing==1 && ResolveGameJoinRoute(g,read).missing==2,"game_events_not_created_yet");
        std::memcpy(game+GameRunRva,GameRunEntry,sizeof(GameRunEntry));
        // The handler: mov rax,[rdx]; mov [rcx+0x300],rax; mov rax,[rdx+8]; mov [rcx+0x308],rax; ret
        const unsigned char handler[]={0x48,0x8b,0x02,0x48,0x89,0x81,0,3,0,0,0x48,0x8b,0x42,0x08,0x48,0x89,0x81,8,3,0,0,0xc3};
        std::memcpy(game+GameJoinHandlerRva,handler,sizeof(handler));
        put(g+GameEventsRva,object);put(g+GameJoinVtableRva+8,g+GameRunRva);
        put(callback,g+GameJoinVtableRva);put(callback+8,1,1);put(callback+12,333,4);
        put(callback+0x10,object);put(callback+0x18,g+GameJoinHandlerRva);
        check(ResolveGameJoinRoute(g,read).missing==7,"nobody_listening_refused");
        put(listeners,g+GameJoinListenerRva);put(listeners+8,1);put(object+0x110,listeners);put(object+0x118,listeners+16);
        auto found=ResolveGameJoinRoute(g,read);
        check(!found.missing && found.callback==callback && found.entry==g+GameRunRva,"game_333_route_resolved");
        const auto wrong=[&](std::uint64_t at,std::uint64_t value,unsigned bytes,unsigned expected,const char* name) {
            const auto keep=read(at,bytes);put(at,value,bytes);
            const auto r=ResolveGameJoinRoute(g,read);
            check(r.missing==expected && !r.callback && !r.entry,name);put(at,keep,bytes);
        };
        wrong(callback,g+GameJoinVtableRva-0x20,8,3,"other_callback_class_refused");
        wrong(g+GameJoinVtableRva+8,g+GameRunRva+0x10,8,3,"other_run_entry_refused");
        wrong(callback+8,0,1,4,"unregistered_game_callback_refused");
        wrong(callback+12,505,4,4,"game_success_callback_refused");
        wrong(callback+0x10,object+8,8,5,"other_owner_object_refused");
        wrong(callback+0x18,g+GameJoinHandlerRva+0x80,8,5,"other_handler_refused");
        wrong(g+GameRunRva+3,0x90,1,6,"changed_game_code_refused");
        wrong(object+0x118,listeners+8,8,7,"torn_listener_list_refused");
        wrong(object+0x118,listeners+16*17,8,7,"oversized_listener_list_refused");
        wrong(listeners,g+GameJoinListenerRva+0x20,8,7,"unknown_listener_refused");
        DWORD was=0;
        check(VirtualProtect(game+(GameRunRva&~0xfffull),0x2000,PAGE_EXECUTE_READ,&was)!=0,"only_own_game_page_executable");
        FlushInstructionCache(GetCurrentProcess(),game+GameRunRva,0x1000);
        const auto before=calls;
        invoke(found.entry,found.callback,&intent);
        check(calls==before+1 && read(object+0x300,8)==456 && read(object+0x308,8)==789,"game_handler_receives_exact_room_and_host");
        VirtualFree(game,0,MEM_RELEASE);
    }
    // LAN: the 333 entry alone never joined; the joiner asks, the host invites.
    char text[64]{};JoinAsk ask{};
    check(FormatJoinAsk(JoinAsk{0x0186000000000ab0ull,0x0110000100000a11ull,638000000000000011ull},text,sizeof text) &&
          std::strcmp(text,"1:0186000000000ab0:0110000100000a11:638000000000000011")==0,"join_ask_text");
    check(ParseJoinAsk(text,&ask) && ask.master==0x0186000000000ab0ull && ask.owner==0x0110000100000a11ull &&
          ask.request==638000000000000011ull,"join_ask_round_trip");
    check(FormatJoinAsk(JoinAsk{1,2,~0ull},text,sizeof text) && ParseJoinAsk(text,&ask) && ask.request==~0ull,"join_ask_largest_request");
    check(!FormatJoinAsk(JoinAsk{1,2,3},text,56) && !FormatJoinAsk(JoinAsk{0,2,3},text,sizeof text),"join_ask_format_refuses_short_buffer_or_empty_room");
    const char* bad[]={nullptr,"","2:0186000000000ab0:0110000100000a11:1","1:0186000000000AB0:0110000100000a11:1",
        "1:0186000000000ab:0110000100000a11:1","1:0186000000000ab0:0110000100000a11:","1:0186000000000ab0:0110000100000a11:1x",
        "1:0186000000000ab0:0110000100000a11:18446744073709551616","1:0000000000000000:0110000100000a11:1",
        "1:0186000000000ab0:0110000100000a11:0","1:0186000000000ab0;0110000100000a11:1"};
    bool refused=true;for(const char* t:bad)refused=refused && !ParseJoinAsk(t,&ask) && !ask.master && !ask.request;
    check(refused,"join_ask_malformed_text_refused");
    const JoinAsk mine{0xa0,0x73,5};
    check(HostShouldInvite(mine,0x47,0x73,0xa0,0x73),"host_invites_for_own_master_lobby");
    check(!HostShouldInvite(mine,0x47,0x73,0xa1,0x73),"host_ignores_ask_for_other_lobby");
    check(!HostShouldInvite(mine,0x47,0x74,0xa0,0x74),"host_ignores_ask_naming_other_owner");
    check(!HostShouldInvite(mine,0x47,0x73,0xa0,0x74),"guest_never_invites");
    check(!HostShouldInvite(mine,0x73,0x73,0xa0,0x73) && !HostShouldInvite(mine,0,0x73,0xa0,0x73),"no_invite_to_self_or_nobody");
    InviteMemo memo[2]{};
    check(RememberInvite(memo,0x47,5) && !RememberInvite(memo,0x47,5),"one_invite_per_request");
    check(RememberInvite(memo,0x47,6) && memo[0].request==6,"retry_request_invited_again");
    check(RememberInvite(memo,0x48,1) && RememberInvite(memo,0x49,1) && memo[0].asker==0x48 && memo[1].asker==0x49 &&
          RememberInvite(memo,0x47,6),"memo_full_drops_oldest");
    std::printf("LAN_JOIN_DISPATCH_PASS checks=%u original_request_handler=1 gameplay=NOT_RUN\n",checks);
}

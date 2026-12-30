#include "../src/lan_hall_watch.hpp"
#include <cstdio>
#include <cstdlib>
#include <map>
using namespace eldennr::lan;
static HallName Name(const wchar_t* text) {
    HallName n{};
    while(text[n.length] && n.length<16){n.text[n.length]=text[n.length];++n.length;}
    return n;
}
int main() {
    unsigned checks=0;
    const auto check=[&](bool ok,const char* name){++checks;if(!ok){std::fprintf(stderr,"FAIL %s\n",name);std::exit(1);}};
    constexpr std::uint64_t A=0x1860000000000001ull,A2=0x1860000000000002ull,good=76561197960266730ull,ghost=76561197960266729ull;
    std::uint64_t out[kHallGhostRows]{};
    // Untrusted: my world never showed a teammate, so a missing one is not a reading yet.
    {
        HallGhostWatch w;HallMemberView m[]={{ghost,false}};
        check(w.Observe(A,true,m,1,1000,out,16)==0,"untrusted_first_pass");
        check(w.Observe(A,true,m,1,1000+kHallGhostSettleMs+kHallGhostGraceMs*3,out,16)==0,"untrusted_never_invites");
        check(!w.Trusted(),"untrusted_flag");
    }
    // The room: four in my world, one in the lobby only.
    HallGhostWatch w;
    HallMemberView room[]={{good,true},{ghost,false}};
    check(w.Observe(A,true,room,2,1000,out,16)==0,"hall_reached");
    check(w.Trusted(),"present_teammate_proves_reading");
    check(w.Observe(A,true,room,2,1000+kHallGhostSettleMs-1,out,16)==0 && w.Find(ghost)->missingSince==0,"settling_no_clock");
    std::uint64_t t=1000+kHallGhostSettleMs;
    check(w.Observe(A,true,room,2,t,out,16)==0,"grace_starts");
    check(w.Observe(A,true,room,2,t+kHallGhostGraceMs-1,out,16)==0,"inside_grace_no_invite");
    check(w.Observe(A,true,room,2,t+kHallGhostGraceMs,out,16)==1 && out[0]==ghost,"ghost_invited_after_grace");
    check(w.Find(ghost)->invites==1,"first_invite_counted");
    check(w.Find(good)==nullptr || w.Find(good)->invites==0,"present_member_never_invited");
    t+=kHallGhostGraceMs;
    // They leave A and come back after the invite: the clock restarts, the spent invite stays.
    HallMemberView alone[]={{good,true}};
    check(w.Observe(A,true,alone,1,t+3000,out,16)==0,"left_lobby_no_invite");
    check(w.Find(ghost)->missingSince==0 && w.Find(ghost)->invites==1,"left_lobby_keeps_count");
    check(w.Observe(A,true,room,2,t+5000,out,16)==0,"back_restarts_grace");
    check(w.Observe(A,true,room,2,t+5000+kHallGhostGraceMs,out,16)==0,"retry_waits_for_gap");
    check(w.Observe(A,true,room,2,t+kHallGhostRetryMs,out,16)==1 && out[0]==ghost,"second_invite_after_gap");
    check(w.Observe(A,true,room,2,t+kHallGhostRetryMs*5,out,16)==0,"stops_after_max");
    // Once in my world the count clears; a later drop out of the world gets its invites again.
    HallMemberView fixed[]={{good,true},{ghost,true}};
    check(w.Observe(A,true,fixed,2,t+kHallGhostRetryMs*6,out,16)==0 && w.Find(ghost)->invites==0,"recovered_clears_count");
    const auto again=t+kHallGhostRetryMs*7;
    check(w.Observe(A,true,room,2,again,out,16)==0,"new_episode_grace");
    check(w.Observe(A,true,room,2,again+kHallGhostGraceMs,out,16)==1,"new_episode_invites");
    // A start on the way (or loading, or not hosting): no clock, no invite; back in the hall it settles first.
    const auto load=again+kHallGhostGraceMs+kHallGhostRetryMs;
    check(w.Observe(A,false,room,2,load,out,16)==0,"not_in_hall_no_invite");
    check(w.Find(ghost)->missingSince==0,"not_in_hall_resets_clock");
    check(w.Observe(A,true,room,2,load+1000,out,16)==0 && w.Find(ghost)->missingSince==0,"hall_again_settles");
    check(w.Observe(A,true,room,2,load+1000+kHallGhostSettleMs+kHallGhostGraceMs-1,out,16)==0,"settle_then_grace");
    check(w.Observe(A,true,room,2,load+1000+kHallGhostSettleMs+kHallGhostGraceMs,out,16)==0 &&
          w.Find(ghost)->missingSince==load+1000+kHallGhostSettleMs+kHallGhostGraceMs-1,"clock_from_first_settled_pass");
    // A new room starts every member over.
    check(w.Observe(A2,true,room,2,load+2000+kHallGhostSettleMs*4,out,16)==0 && w.Find(ghost)->invites==0,"new_room_resets");
    check(w.Observe(0,true,room,2,load+kHallGhostGraceMs*9,out,16)==0,"no_room_no_invite");
    // Can't tell (no name claimed, an unreadable character, a shared name): never invited, no clock.
    {
        HallGhostWatch u;HallMemberView seen[]={{good,true},{ghost,false,false}};
        u.Observe(A,true,seen,2,1000,out,16);
        check(u.Observe(A,true,seen,2,1000+kHallGhostSettleMs+kHallGhostGraceMs*5,out,16)==0 &&
              u.Find(ghost)->missingSince==0,"unknown_never_invited");
    }
    // Everyone missing (the host alone in its world after a failed start): all of them are asked.
    HallGhostWatch all;HallMemberView before[]={{good,true}};
    all.Observe(A,true,before,1,1000,out,16);
    HallMemberView lost[]={{good,false},{ghost,false}};
    const auto settled=1000+kHallGhostSettleMs;
    all.Observe(A,true,lost,2,settled,out,16);
    check(all.Observe(A,true,lost,2,settled+kHallGhostGraceMs,out,16)==2,"whole_room_reinvited");
    // More members than rows: the oldest row is reused, nothing overflows.
    HallGhostWatch many;HallMemberView crowd[kHallGhostRows+4]{};
    crowd[0]={good,true};
    for(unsigned i=1;i<kHallGhostRows+4;++i)crowd[i]={ghost+i,false};
    check(many.Observe(A,true,crowd,kHallGhostRows+4,1000,out,kHallGhostRows)==0,"overflow_first_pass");
    check(many.Observe(A,true,crowd,kHallGhostRows+4,1000+kHallGhostSettleMs+kHallGhostGraceMs*2,out,kHallGhostRows)<=kHallGhostRows,"overflow_capacity_kept");

    // Name claims: "1:" + 4 lowercase hex digits per UTF-16 unit (RoomPeerIdentity.h).
    HallName n{};
    check(DecodeHallName("1:00410042",n) && n.Same(Name(L"AB")),"decode_ascii");
    check(DecodeHallName("1:75324e59",n) && n.length==2 && n.text[0]==0x7532 && n.text[1]==0x4e59,"decode_cjk");
    check(DecodeHallName("1:0041002e0042002b002b002b002b",n) && n.length==7,"decode_symbols");
    check(!DecodeHallName(nullptr,n) && !n.length,"decode_null");
    check(!DecodeHallName("",n) && !DecodeHallName("1:",n) && !DecodeHallName("1:007",n),"decode_short");
    check(!DecodeHallName("2:0077",n) && !DecodeHallName("1-0077",n),"decode_version");
    check(!DecodeHallName("1:0077007G",n) && !DecodeHallName("1:0077007A",n),"decode_hex_lowercase_only");
    check(!DecodeHallName("1:0009",n),"decode_control_char");
    check(DecodeHallName("1:0061006100610061006100610061006100610061006100610061006100610061",n) && n.length==16,"decode_16_units");
    check(!DecodeHallName("1:006100610061006100610061006100610061006100610061006100610061006100610061",n),"decode_17_units");
    // Only three of the five claimants are present in the hall.
    const HallName claims[]={Name(L"X.Y"),Name(L"AB"),Name(L"Member"),Name(L"Slot3"),Name(L"Guest5")};
    const HallName hall3[]={Name(L"AB"),Name(L"Member"),Name(L"Slot3")};
    check(SightByName(claims,5,0,hall3,3)==HallSight::Missing,"absent_claim_missing");
    check(SightByName(claims,5,1,hall3,3)==HallSight::Present,"present_claim_present");
    check(SightByName(claims,5,4,hall3,3)==HallSight::Missing,"late_joiner_missing");
    // A character whose name can't be read could be anyone missing.
    const HallName hallBlind[]={Name(L"AB"),HallName{},Name(L"Slot3")};
    check(SightByName(claims,5,0,hallBlind,3)==HallSight::Unknown,"unreadable_actor_unknown");
    check(SightByName(claims,5,3,hallBlind,3)==HallSight::Present,"unreadable_actor_others_present");
    // No claim (older wardrobe or emote wheel): never judged.
    const HallName withBlank[]={HallName{},Name(L"AB")};
    check(SightByName(withBlank,2,0,hall3,3)==HallSight::Unknown,"no_claim_unknown");
    // Two members with one name: both present only when two such characters stand in my world.
    const HallName twins[]={Name(L"Twin"),Name(L"Twin")};
    const HallName oneTwin[]={Name(L"Twin")};
    const HallName twoTwin[]={Name(L"Twin"),Name(L"Twin")};
    check(SightByName(twins,2,0,oneTwin,1)==HallSight::Unknown && SightByName(twins,2,1,oneTwin,1)==HallSight::Unknown,"shared_name_one_actor_unknown");
    check(SightByName(twins,2,0,twoTwin,2)==HallSight::Present,"shared_name_two_actors_present");
    check(SightByName(twins,2,0,hall3,3)==HallSight::Missing,"shared_name_none_missing");
    // Nobody in my world at all and nothing claimed matches: missing (the watch still needs trust first).
    check(SightByName(claims,5,1,nullptr,0)==HallSight::Missing,"empty_world_missing");
    // Case and length matter (the claim is the exact PlayerGameData name).
    const HallName lower[]={Name(L"member")};
    check(SightByName(claims,5,2,lower,1)==HallSight::Missing,"case_sensitive");
    // The world's player ChrSet, read from a fake memory map (unmapped = 0, like the SEH reads).
    {
        std::map<std::uint64_t,std::uint64_t> mem;
        const auto read64=[&mem](std::uint64_t a){auto it=mem.find(a);return it==mem.end()?0ull:it->second;};
        const auto read32=[&mem](std::uint64_t a){auto it=mem.find(a);return it==mem.end()?0u:static_cast<std::uint32_t>(it->second);};
        const HallChrSetLayout layout{0x142c15d70ull,0x142c19b48ull,0x142c307f8ull};
        constexpr std::uint64_t set=0x7ff411309a40ull,entries=0x7ff420000000ull,npcVt=0x142c30000ull;
        constexpr std::uint64_t local=0x7ff432cbbab0ull,peer1=0x7ff4358b0cc0ull,peer2=0x7ff443bf63b0ull,peer3=0x7ff443c474d0ull,
            peer4=0x7ff432ecb5b0ull,npc=0x7ff450000000ull;
        const std::uint64_t list[]={local,peer1,peer2,peer3,peer4,npc,peer3};
        const auto build=[&](std::uint64_t vt,std::uint32_t count){
            mem.clear();mem[set]=vt;mem[set+0x10]=count;mem[set+0x18]=entries;
            for(unsigned i=0;i<7;++i)mem[entries+i*0x10ull]=list[i];
            for(auto chr:{local,peer1,peer2,peer3,peer4})mem[chr]=layout.playerVt;
            mem[npc]=npcVt;
        };
        std::uint64_t chrs[8]{};
        build(layout.setVt,7);
        const unsigned found=ReadPlayerChrSet(set,layout,local,read64,read32,chrs,8);
        check(found==4 && chrs[0]==peer1 && chrs[1]==peer2 && chrs[2]==peer3 && chrs[3]==peer4,"chrset_players_once_without_local_or_npc");
        check(ReadPlayerChrSet(set,layout,local,read64,read32,chrs,2)==2,"chrset_capacity_kept");
        build(layout.openFieldSetVt,7);
        check(ReadPlayerChrSet(set,layout,local,read64,read32,chrs,8)==4,"chrset_open_field_vtable");
        build(0x142000000ull,7);
        check(ReadPlayerChrSet(set,layout,local,read64,read32,chrs,8)==0,"chrset_wrong_vtable_none");
        build(layout.setVt,65);
        check(ReadPlayerChrSet(set,layout,local,read64,read32,chrs,8)==0,"chrset_absurd_count_none");
        build(layout.setVt,0);
        check(ReadPlayerChrSet(set,layout,local,read64,read32,chrs,8)==0,"chrset_empty_none");
        bool readable=false;
        check(ReadPlayerChrSet(set,layout,local,read64,read32,chrs,8,&readable)==0 && readable,"guest_empty_readable");
        build(0x142000000ull,7);
        check(ReadPlayerChrSet(set,layout,local,read64,read32,chrs,8,&readable)==0 && !readable,"guest_fault_not_empty");
        check(ReadPlayerChrSet(0,layout,local,read64,read32,chrs,8)==0,"chrset_no_world_none");
        mem.clear();
        check(ReadPlayerChrSet(set,layout,local,read64,read32,chrs,8)==0,"chrset_unmapped_none");

        // Two teammates have slots, four appear in ChrSet and one is still missing.
        std::uint64_t seen[8]{};unsigned n=0;
        check(AddHallActor(seen,n,8,peer1) && AddHallActor(seen,n,8,peer4),"slots_added");
        const HallName slotNames[]={Name(L"P1"),Name(L"P04")};
        const wchar_t ghostText[]={0x6d4b,0x8bd5,0x961f,0x5458,0x7532,0x4e59,0x4e19,0};
        const HallName room[]={Name(L"Slot3"),Name(L"Slot2"),Name(L"P1"),Name(ghostText),Name(L"P04")};
        check(SightByName(room,5,0,slotNames,2)==HallSight::Missing && SightByName(room,5,1,slotNames,2)==HallSight::Missing,
              "slots_alone_false_missing");
        build(layout.setVt,7);
        const unsigned m=ReadPlayerChrSet(set,layout,local,read64,read32,chrs,8);
        HallName merged[8]{};merged[0]=slotNames[0];merged[1]=slotNames[1];
        const auto nameOf=[&](std::uint64_t chr){return chr==peer1?Name(L"P1"):chr==peer2?Name(L"Slot2"):chr==peer3?Name(L"Slot3"):Name(L"P04");};
        for(unsigned i=0;i<m;++i)if(AddHallActor(seen,n,8,chrs[i]))merged[n-1]=nameOf(chrs[i]);
        check(n==4,"merged_counts_each_character_once");
        check(SightByName(room,5,0,merged,n)==HallSight::Present && SightByName(room,5,1,merged,n)==HallSight::Present &&
              SightByName(room,5,2,merged,n)==HallSight::Present && SightByName(room,5,4,merged,n)==HallSight::Present,"merged_all_four_present");
        check(SightByName(room,5,3,merged,n)==HallSight::Missing,"merged_real_ghost_still_missing");
        // A ChrSet character whose name can't be read: the real ghost becomes unknown, never invited.
        merged[n-1]={};
        check(SightByName(room,5,3,merged,n)==HallSight::Unknown,"unnamed_set_actor_blocks_invite");
        // Full: nothing past capacity, duplicates refused.
        std::uint64_t two[2]{};unsigned k=0;
        check(AddHallActor(two,k,2,peer1) && !AddHallActor(two,k,2,peer1) && AddHallActor(two,k,2,peer2) && !AddHallActor(two,k,2,peer3) && k==2,
              "add_actor_dedupe_and_capacity");
        check(!AddHallActor(two,k,2,0),"add_actor_null_refused");
    }
    std::printf("LAN_HALL_WATCH_PASS checks=%u gameplay=NOT_RUN\n",checks);
}

#include "../src/lan_party_protocol.hpp"
#include "../src/nrsc_user_join.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include "../src/lan_guest_hall.hpp"
using namespace eldennr::lan;

static unsigned checks=0;
static void Check(bool ok,const char* why) {
    ++checks;
    if(!ok){std::fprintf(stderr,"FAIL %s\n",why);std::exit(1);}
}
static void CheckRejectedFrame(const Status& reply) {
    static_assert(sizeof(Request)==128 && sizeof(Status)==264 && offsetof(Status,reserved)==164);
    Check(reply.ready && !(reply.reserved&65535),"v1 readiness must survive");
    Check((reply.reserved>>16)==3,"17:26 enter=2, stable owner-only roster, empty world: dropped, not already-joined");
}
static Status Guest() {
    Status s{};
    s.self=33;s.master=s.targetMaster=11;s.owner=s.targetOwner=22;
    s.ready=1;s.phase=1;s.backend=s.expectedBackend=Esl;s.requestId=100;s.joinState=TransportConnected;
    s.pid=123;s.creation=1;
    std::memcpy(s.compatibility,Compatibility,sizeof(Compatibility));
    std::memset(s.runId,'b',sizeof(s.runId));
    return s;
}
int main(int argc,char** argv) {
    Status s=Guest();
    GuestEnter enter{};
    enter.request=s.requestId;
    GuestHallWatch watch{};
    const auto read=[&](GuestRoster roster,bool visible,bool actors,std::uint64_t now){
        return watch.Observe(s,GuestEvidence(roster,enter,s,visible,actors),now);
    };
    const auto rejected=[&](unsigned code){enter.Record(s,s.master,code);};
    const auto frame=[&](GuestHall view){
        Status copy=s;
        SetGuestReply(copy,view,enter);
        return copy;
    };
    // A host only handles each guest request once. Polling the same presence is not another invite.
    InviteMemo memo[8]{};
    const auto invite=[&](std::uint64_t owner) {
        JoinAsk a{s.targetMaster,s.targetOwner,s.requestId};
        char text[64]{};
        JoinAsk parsed{};
        return FormatJoinAsk(a,text,sizeof text) && ParseJoinAsk(text,&parsed) &&
            HostShouldInvite(parsed,s.self,owner,11,owner) && RememberInvite(memo,s.self,parsed.request);
    };
    Check(invite(22) && !invite(22),"one initial invite");
    enter.Record(s,99,2);
    Check(read(GuestRoster::Outside,false,false,500)==GuestHall::Checking,"other lobby ignored");
    rejected(2);
    for(unsigned t=1000;t<3000;t+=500)
        Check(read(GuestRoster::Outside,false,false,t)==GuestHall::Checking,"no transient verdict");
    auto drop=read(GuestRoster::Outside,false,false,3000);
    auto pending=frame(drop);
    CheckRejectedFrame(pending);
    Check(!s.reserved,"pipe reply only");
    s.joinState=TimedOut;s.error=RequestExpired;
    auto expired=frame(drop);
    CheckRejectedFrame(expired);
    Check(!invite(44),"handover cannot invite from prior owner's ask");
    ++s.requestId;s.joinState=Requested;s.error=None;
    enter={s.requestId};
    Check(invite(22) && !invite(22),"one retry invite");
    rejected(1);
    for(unsigned t=61000;t<63000;t+=500)
        Check(read(GuestRoster::Inside,true,true,t)==GuestHall::Checking,"debounce success");
    auto present=frame(read(GuestRoster::Inside,true,true,63000));
    Check((present.reserved>>16)==2,"both in hall");
    s.joinState=TimedOut;
    rejected(2);
    Check(read(GuestRoster::Outside,false,false,301000)==GuestHall::Present,"no 60 s reinvite");
    // Optional fixture for the launcher's wire test. Only synthetic identifiers.
    if(argc==2) {
        FILE* f=nullptr;
        Check(fopen_s(&f,argv[1],"wb")==0 && f,"fixture");
        for(const auto& reply:{pending,expired,present})
            Check(std::fwrite(&reply,sizeof(reply),1,f)==1,"fixture frame");
        std::fclose(f);
    }
    s=Guest();enter={s.requestId};watch={};
    Check(GuestEvidence(GuestRoster::Outside,enter,s,false,false)!=GuestHall::Dropped,"leave alone is not rejection");
    rejected(2);
    Check(read(GuestRoster::Empty,false,false,500)==GuestHall::Checking,"first empty");
    Check(read(GuestRoster::Empty,false,false,3000)==GuestHall::Checking,"sample gap resets");
    Check(read(GuestRoster::Unreadable,false,false,3500)!=GuestHall::Dropped,"read failure");
    Check(read(GuestRoster::Outside,false,true,4000)!=GuestHall::Dropped,"conflicting actor");
    Check(read(GuestRoster::Inside,false,false,4500)==GuestHall::Checking,"host ghost watch owns this");
    for(unsigned t=5000;t<=7000;t+=500)drop=read(GuestRoster::Empty,false,false,t);
    Check(drop==GuestHall::Dropped,"readable empty after rejection");
    rejected(1);
    Check((frame(drop).reserved>>16)!=3,"success raced publication");
    for(unsigned code:{3u,4u,5u,6u,15u}) {
        enter={s.requestId};rejected(code);rejected(2);
        Check((frame(drop).reserved>>16)==4,"permission, full, error, ban, throttle stop retries");
    }
    for(unsigned event:{2u,8u,16u}) {
        enter={s.requestId};
        enter.Member(s,12,s.self,event);enter.Member(s,11,77,event);
        Check(!enter.stopped,"other lobby or peer ignored");
        enter.Member(s,11,s.self,event);rejected(2);
        Check((frame(drop).reserved>>16)==4,"self leave, kick or ban is terminal");
        s.master=0;s.owner=0;
        Check((frame(drop).reserved>>16)==4,"terminal survives clearing A");
        s=Guest();
    }
    s=Guest();enter={s.requestId};rejected(2);
    s.owner=44;
    Check((frame(drop).reserved>>16)!=3,"different owner");
    s=Guest();s.expedition=55;
    Check((frame(drop).reserved>>16)!=3,"no retry in B");
    s=Guest();s.backend=Steam;
    Check(!frame(drop).reserved,"Steam unchanged");
    s=Guest();s.ready=0;s.reserved=32;
    Check(frame(drop).reserved==32,"recovery busy unaffected");
    s=Guest();++s.requestId;
    Check(!frame(drop).reserved,"manual request not observed");
    std::printf("LAN_GUEST_HALL_PASS checks=%u\n",checks);
}

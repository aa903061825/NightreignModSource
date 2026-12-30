#pragma once
#include "lan_party_protocol.hpp"

namespace eldennr::lan {
// Local v1 status reply only. Keep the DLL ABI, request and public presence unchanged.
enum class GuestHall : std::uint32_t { Unknown, Checking, Present, Dropped, Stopped };
enum class GuestRoster { Unreadable, Empty, Outside, Inside, Full };

inline bool GuestRequest(const Status& s) noexcept {
    return s.backend==Esl && s.expectedBackend==Esl && s.requestId && s.self &&
        s.targetMaster && s.targetOwner && s.self!=s.targetOwner && !s.targetExpedition;
}
inline bool GuestHallTarget(const Status& s) noexcept {
    return GuestRequest(s) && s.master==s.targetMaster && s.owner==s.targetOwner && !s.expedition;
}

// Guarded by the publication lock. A terminal callback wins even when A has
// already been cleared, or a delayed "doesn't exist" follows a kick.
struct GuestEnter {
    std::uint64_t request=0;
    unsigned response=0;
    bool stopped=false;
    bool Matches(const Status& s,std::uint64_t lobby) const noexcept {
        return request==s.requestId && GuestRequest(s) && lobby==s.targetMaster;
    }
    void Record(const Status& s,std::uint64_t lobby,unsigned answer) noexcept {
        if(!Matches(s,lobby) || stopped ||
           (s.joinState!=Requested && s.joinState!=TransportConnected && s.joinState!=TimedOut))return;
        response=answer;
        if(answer!=1 && answer!=2)stopped=true;
    }
    void Member(const Status& s,std::uint64_t lobby,std::uint64_t who,unsigned event) noexcept {
        if(Matches(s,lobby) && s.self==who && event!=0xffffffffu && (event & (2u|8u|16u)))stopped=true;
    }
    bool Refused(const Status& s) const noexcept {
        return Matches(s,s.master) && response==2 && !stopped;
    }
};

inline GuestHall GuestEvidence(GuestRoster roster,const GuestEnter& enter,const Status& s,
                               bool hostSeen,bool otherActors) noexcept {
    if(roster==GuestRoster::Full)return GuestHall::Stopped;
    if(roster==GuestRoster::Unreadable)return GuestHall::Unknown;
    if(roster==GuestRoster::Inside)return hostSeen?GuestHall::Present:GuestHall::Checking;
    // Leaving intentionally can also leave just the owner in the cache.
    // Require the failed enter as well, never promote a timeout by itself.
    return !otherActors && enter.Refused(s)?GuestHall::Dropped:GuestHall::Checking;
}

struct GuestHallWatch {
    std::uint64_t request=0,since=0,last=0;
    GuestHall sample=GuestHall::Unknown;
    bool confirmed=false;
    GuestHall Observe(const Status& s,GuestHall sight,std::uint64_t now) noexcept {
        if(!GuestHallTarget(s)){*this={};return GuestHall::Unknown;}
        if(s.requestId!=request){*this={};request=s.requestId;}
        if(confirmed)return GuestHall::Present;
        if(!s.ready || (s.phase!=1 && s.phase!=2) || sight==GuestHall::Unknown)sight=GuestHall::Checking;
        if(sight!=sample || !last || now-last>1500){sample=sight;since=now;}
        last=now;
        if(now-since<2000)return GuestHall::Checking;
        confirmed=sight==GuestHall::Present;
        return sight;
    }
};

inline void SetGuestReply(Status& reply,GuestHall view,const GuestEnter& enter) noexcept {
    if(!reply.ready || reply.reserved || !GuestRequest(reply) || enter.request!=reply.requestId)return;
    if(enter.stopped)view=GuestHall::Stopped;
    else if(!GuestHallTarget(reply))return;
    else if(view==GuestHall::Dropped && !enter.Refused(reply))view=GuestHall::Checking;
    reply.reserved=static_cast<unsigned>(view)<<16;
}
}

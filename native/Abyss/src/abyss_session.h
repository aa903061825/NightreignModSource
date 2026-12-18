// Pure expedition/settlement state used by the DLL and offline regression tests.
#pragma once
#include "abyss_tuning.h"
#include "abyss_curse.h"
#include <algorithm>
#include <cstdint>
namespace abyss {
struct ExpeditionObservation {
    bool known=false,hub=false,day1=false,day2=false,day3=false,won=false,lost=false;
};
struct ExpeditionSettlement {
    bool valid=false,victory=false,abandoned=false,overflow=false;
    uint64_t before=0,after=0,earned=0;
    int stage=1;
    Layers layers{};
    abyss_curse::Spec curse{};   // 深渊 run: points = curse total on a clear
};
struct ExpeditionSession {
    bool active=false,confirmed=false,win=false,defeat=false,client=false,sawOutside=false;
    int stage=1;
    uint64_t before=0;
    Layers layers{};
    abyss_curse::Spec curse{};
    bool Begin(const Layers& chosen,uint64_t points,bool followingHost=false,const abyss_curse::Spec& spec={}) {
        if(active||!ValidLayers(chosen))return false;
        *this=ExpeditionSession{};active=true;layers=chosen;before=points;client=followingHost;curse=spec;return true;
    }
    void Observe(const ExpeditionObservation& o) {
        if(!active||!o.known)return;
        if(!o.hub)sawOutside=true;
        // Never use a previous expedition's latched result to award a new run.
        // A live, outside-hub day with cleared result flags establishes this expedition.
        if(!confirmed){if(o.hub||(!o.day1&&!o.day2&&!o.day3)||o.won||o.lost)return;confirmed=true;}
        if(!o.hub){if(o.day1)stage=std::max(stage,1);if(o.day2)stage=std::max(stage,2);if(o.day3)stage=std::max(stage,3);}
        win=win||o.won;defeat=defeat||o.lost;
    }
    ExpeditionSettlement Settle(bool abandoned=false) {
        ExpeditionSettlement result{};
        if(!active)return result;
        result.valid=true;result.before=before;result.stage=stage;result.layers=layers;result.curse=curse;
        result.victory=confirmed&&win&&!defeat&&!abandoned;
        result.abandoned=abandoned||!confirmed||(!win&&!defeat);
        result.earned=result.victory?abyss_curse::WinPoints(layers,curse):0;
        result.after=AddPoints(before,result.earned,&result.overflow);
        active=false;
        return result;
    }
};
}

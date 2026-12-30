#pragma once
#include "DmGame.h"
namespace dm::statusgap {
// Single consumer of the existing event queue. A gap means the meter stopped
// observing buildup. Immunity and a missing resistance sample are still possible.
struct Trace {
    U64 target=0,at=0;
    unsigned attack=0,weapon=0,mask=0,missing=0,lines=0;
    template<class Sink> void Observe(const game::Event& e,Sink log) noexcept {
        if (lines>=6 || e.kind!=game::EventKind::Owned || !e.direct || e.summon || !e.amount) return;
        if (!e.attack || !e.target) { mask=missing=0; return; }
        if (target!=e.target || attack!=e.attack || weapon!=e.weapon || e.at<at || e.at-at>3000) {
            mask=missing=0; target=e.target; attack=e.attack; weapon=e.weapon;
        }
        at=e.at;
        unsigned active=0;
        for (unsigned i=0;i<e.status.size();++i) {
            const auto& s=e.status[i];
            if (!s.valid) continue;
            // A proc can start a normal refractory period.
            if (s.procs) { mask=missing=0; return; }
            if (s.buildup) active|=1u<<i;
        }
        if (active) { mask=active; missing=0; return; }
        if (!mask || ++missing<3) return;
        log("STATUS_GAP handle=%llx attack=%u weapon=%u priorMask=%u count=%u before=%u after=%u",
            target,attack,weapon,mask,missing,e.beforeHp,e.afterHp);
        mask=missing=0;
        ++lines;
    }
};
}

#pragma once
#include "pack_bridge.h"
#include "abyss_ui.h"
namespace pack_bridge {
// Render thread. The board borrows the current snapshot. A queued toast owns a copy.
inline const QuestBoard* Append(const QuestBoard& stock) {
    const auto* h=Active();
    if(!h||stock.count<0||stock.count>=32||(!stock.quests&&stock.count))return &stock;
    static ENR_Quest rows[32]{};
    static QuestView views[32]{};
    static QuestBoard board;
    const uint32_t n=h->quests(rows,uint32_t(32-stock.count));
    if(!n||n>uint32_t(32-stock.count))return &stock;
    board=stock;board.quests=views;board.extended=true;
    for(int j=0;j<stock.count;++j)views[j]=stock.quests[j];
    for(uint32_t j=0;j<n;++j){
        const auto& row=rows[j];auto& v=views[board.count++];v=QuestView{};
        v.id=row.id;v.name=row.name;v.measure=row.measure;v.rule=row.rule;v.cost=row.cost;v.tag=row.tag;
        v.tagCost=(row.flags&ENR_TAG_COST)!=0;v.level=(row.flags&ENR_LEVEL)!=0;v.clock=(row.flags&ENR_CLOCK)!=0;
        v.staged=(row.flags&ENR_STAGED)!=0;v.compact=(row.flags&ENR_COMPACT)!=0;v.bank=(row.flags&ENR_BANK)!=0;
        v.state=row.state;v.hint=row.hint;v.fails=int(row.fails);v.lost=int(row.lost);v.paid=int(row.paid);
        v.count=int(row.count);v.done=int(row.done);v.tiers=int(row.tiers);
        for(int t=0;t<v.tiers;++t){
            const auto& stage=row.tier[t];
            v.tier[t]={int(stage.goal),stage.reward,QuestLook(stage.look),stage.brief,stage.plain!=0,stage.dropped!=0};
        }
    }
    return &board;
}
}

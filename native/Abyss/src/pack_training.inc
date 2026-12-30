// Only the UI thread exchanges the spans. With no packs they refer directly
// to the generated tables. Core owns the immutable strings for process life.
namespace pack_training {
std::span<const tc::Ability> abilities=tc::kAbilities;
std::span<const tc::AbilityLine> lines=tc::kAbilityLines;
std::span<const uint16_t> order=tc::kLevelRow;
std::span<const char* const> levels=tc::kLevelName;
uint32_t current{};
struct Tables {
    std::vector<tc::Ability> cards;
    std::vector<tc::AbilityLine> groups;
    std::vector<uint16_t> rows;
    std::vector<const char*> names;
};
Tables merged;
void Update(const EnrHost* h,uint32_t gen) {
    Tables next;
    std::vector<ENR_Affix> extra(h->cards(nullptr,0));
    const auto count=h->cards(extra.data(),uint32_t(extra.size()));
    if(count>extra.size()||h->generation()!=gen)return;
    if(!count){
        abilities=tc::kAbilities;lines=tc::kAbilityLines;order=tc::kLevelRow;levels=tc::kLevelName;
        merged={};current=gen;return;
    }
    next.cards.assign(std::begin(tc::kAbilities),std::end(tc::kAbilities));
    next.groups.assign(std::begin(tc::kAbilityLines),std::end(tc::kAbilityLines));
    next.rows.assign(std::begin(tc::kLevelRow),std::end(tc::kLevelRow));
    next.names.assign(std::begin(tc::kLevelName),std::end(tc::kLevelName));
    std::vector<bool> done(count,false);
    for(size_t i=0;i<count;++i){
        if(done[i])continue;
        const auto& first=extra[i];
        const auto line=uint16_t(next.groups.size());
        tc::AbilityLine group{uint16_t(next.rows.size()),0,uint8_t(first.category),uint8_t(first.sub),
            *first.groupName?first.groupName:first.name};
        for(size_t k=i;k<count;++k){
            const auto& row=extra[k];
            if(k!=i&&(!first.group||first.group!=row.group))continue;
            next.rows.push_back(uint16_t(next.cards.size()));
            next.names.push_back(row.level);
            next.cards.push_back({row.item,row.effect,line,row.name,row.info});
            done[k]=true;++group.n;
        }
        next.groups.push_back(group);
    }
    merged=std::move(next);
    abilities=merged.cards;lines=merged.groups;order=merged.rows;levels=merged.names;current=gen;
}
}
void training::SyncPacks() {
    if(const auto* h=pack_bridge::Active()){
        const auto gen=h->generation();
        if(gen!=pack_training::current)pack_training::Update(h,gen);
    }
}

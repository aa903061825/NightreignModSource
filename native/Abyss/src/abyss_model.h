// Shared presentation model. Values are populated from the located, unmodified PARAM rows.
#pragma once
#include "abyss_tuning.h"
#include "schema_fields.h"
#include <limits>
namespace abyss {
struct PanelStats {
    bool ready = false;
    int correctionGroup = 7700;
    int sourceRow = -1;
    double health = 0;
    std::array<double, std::size(kAttackFields)> attack{};
    double toughness = 0;
    std::array<double, std::size(kResistanceFields)> resistance{};
    std::array<int, std::size(kResistanceFields)> resistanceDirection{};
};
inline PanelStats ScalePanel(const PanelStats& baseline, const Layers& layers, bool later) {
    PanelStats p = baseline;
    if (!p.ready) return p;
    p.health *= EffectFactor(Effect::Health, later, layers);
    const double attack = EffectFactor(Effect::Attack, later, layers);
    for (auto& f : p.attack) f *= attack;
    p.toughness /= EffectFactor(Effect::Toughness, later, layers);
    const double resistance = EffectFactor(Effect::Resistance, later, layers);
    for (size_t i = 0; i < p.resistance.size(); ++i)
        p.resistance[i] *= p.resistanceDirection[i] >= 0 ? resistance : 1.0 / resistance;
    return p;
}
// The gameplay model above keeps the actual seven field values. The panel's
// "buildup" row instead shows incoming accumulation: invert a field when the
// depth-direction comparison established that higher means more resistance.
inline auto BuildupRates(const PanelStats& p) {
    auto rates=p.resistance;
    for(size_t i=0;i<rates.size();++i)
        if(p.resistanceDirection[i]>=0)
            rates[i]=rates[i]>0 ? 1.0/rates[i] : std::numeric_limits<double>::quiet_NaN();
    return rates;
}
// Run-wide extras and player-side values; 1 = a normal expedition.
struct RunPanel {
    double mutation = 1; bool skyThunder = false; bool nightlordChain = false;
    double attack = 1, health = 1, damageTaken = 1;
    double stamina = 1;                      // stamina consumption
    double flask = 1, ultimate = 1, heal = 1, rune = 1;
    int statusResist = 0; bool erosion = false;
    int boostLayers = 0, weakenLayers = 0;   // player sliders, summed per side
};
inline RunPanel ScaleRun(const Layers& layers) {
    if (!ValidLayers(layers)) throw std::invalid_argument("invalid Abyss run layers");
    RunPanel r;
    auto factor=[&](Effect e){return EffectFactor(e,false,layers);};
    r.mutation=factor(Effect::Mutation);
    r.attack=factor(Effect::PlayerAttack);r.health=factor(Effect::PlayerHealth);r.damageTaken=factor(Effect::PlayerDamageTaken);r.stamina=factor(Effect::Stamina);
    r.flask=factor(Effect::Flask);r.ultimate=factor(Effect::Ultimate);r.heal=factor(Effect::Heal);r.rune=factor(Effect::Rune);
    for(size_t i=0;i<kOptionCount;++i){
        const auto& o=kOptions[i];const int v=layers[i];
        if(o.effect==Effect::SkyThunder&&v>0)r.skyThunder=true;
        if(o.effect==Effect::NightlordChain&&v>0)r.nightlordChain=true;
        if(o.effect==Effect::Erosion&&v>0)r.erosion=true;
        if(o.effect==Effect::StatusResist)r.statusResist=int(std::lround(v>=0?o.perLayer*v:o.boostPerLayer*-v));
        if(o.category==Category::Player){if(v>0)r.weakenLayers+=v;else r.boostLayers+=-v;}
    }
    return r;
}
} // namespace abyss

#pragma once
// Generated from exact current reward entries and private reservations.
namespace reward_eligibility {
struct Rule {U32 originalFlag,item,ownedEffect;};
inline constexpr U32 firstFlag=19530000;
inline constexpr std::array<Rule,74> rules={{
 {0u,8330700u,8330700u},
 {0u,8350400u,8350400u},
 {0u,8420100u,8420100u},
 {0u,8420200u,8420200u},
 {0u,8430000u,9402098u},
 {0u,8640000u,8640000u},
 {0u,8640100u,8640100u},
 {0u,8642000u,8642000u},
 {0u,8650000u,9402398u},
 {0u,8650100u,9402498u},
 {0u,8660200u,8660200u},
 {0u,8660300u,8660300u},
 {0u,8700002u,8700002u},
 {0u,8710002u,8710002u},
 {0u,8440200u,8440200u},
 {0u,8460400u,8460400u},
 {0u,8600300u,8600300u},
 {0u,8610000u,9402198u},
 {0u,8610100u,9402298u},
 {19009881u,8350400u,8350400u},
 {19009883u,8420100u,8420100u},
 {19009884u,8420200u,8420200u},
 {19009891u,8660300u,8660300u},
 {19009885u,8440200u,8440200u},
 {19009888u,8460400u,8460400u},
 {19009890u,8600300u,8600300u},
 {19009882u,8410100u,8410100u},
 {19009886u,8450100u,8450100u},
 {19009887u,8460200u,8460200u},
 {19009889u,8530200u,8530200u},
 {19009565u,8330700u,8330700u},
 {19009566u,8640000u,8640000u},
 {19009567u,8640100u,8640100u},
 {19009454u,8660200u,8660200u},
 {0u,8972040u,8972154u},
 {19009563u,8972041u,8972154u},
 {19009564u,8972042u,8972154u},
 {19009700u,8972143u,8972154u},
 {19009701u,8972144u,8972154u},
 {19009702u,8972145u,8972154u},
 {19009703u,8972146u,8972154u},
 {19009704u,8972147u,8972154u},
 {19009705u,8972148u,8972154u},
 {19009706u,8972149u,8972154u},
 {19009707u,8972150u,8972154u},
 {19009708u,8972151u,8972154u},
 {19009709u,8972152u,8972154u},
 {19009710u,8972153u,8972154u},
 {19009711u,8972154u,8972154u},
 {19009971u,8976210u,8976210u},
 {0u,8972000u,8972002u},
 {19009551u,8972001u,8972002u},
 {19009552u,8972002u,8972002u},
 {0u,8972010u,8972012u},
 {19009554u,8972011u,8972012u},
 {19009555u,8972012u,8972012u},
 {0u,8972020u,8972022u},
 {19009557u,8972021u,8972022u},
 {19009558u,8972022u,8972022u},
 {0u,8972030u,8972032u},
 {19009560u,8972031u,8972032u},
 {19009561u,8972032u,8972032u},
 {19009568u,8976000u,8976000u},
 {19009569u,8976020u,8976020u},
 {19009455u,8976070u,8976070u},
 {19009571u,8972120u,8972120u},
 {19009968u,8976120u,8976120u},
 {19009970u,8976200u,8976200u},
 {0u,8976220u,8976221u},   //offered until the second pick (8976221)
 {0u,10040u,0u}, // 19530069: tower-only pouch-cap exclusion; never persisted
 {0u,8972033u,8972035u}, // 19530070: Character Skill Damage base; exclude once max tier is owned
 {0u,8972034u,8972035u}, // 19530071: Character Skill Damage +1; exclude once max tier is owned
 {0u,8972035u,8972035u}, // 19530072: Character Skill Damage +2; exclude once max tier is owned
 {0u,8330500u,8330500u}, // 19530073: duration +100%, one personal acquisition
}};
inline constexpr U32 ultimateAwakeningFlag=19530075u; // 19530074 remains historically reserved
inline constexpr Rule ultimateAwakeningRule={0u,8972036u,8972036u};
// Sparse like ultimateAwakeningFlag. Do not fill the reserved holes in the indexed array.
inline constexpr U32 hpSkillFlag=19530086u;
inline constexpr Rule hpSkillRule={0u,8972260u,8972260u};
inline constexpr U32 hawkFlag=19530087u;
inline constexpr Rule hawkRule={0u,8972270u,8972270u};
inline constexpr U32 morgottFlag=19531500u;
inline constexpr Rule morgottRule={0u,8975300u,8975300u};
inline constexpr Rule generalV1[]={
 {0u,8974000u,0u},
 {0u,8974001u,8974001u},
 {0u,8974002u,8974002u},
 {0u,8974003u,8974003u},
 {0u,8974004u,8974004u},
 {0u,8974005u,8974005u},
 {0u,8974006u,8974006u},
 {0u,8974007u,8974007u},
 {0u,8974008u,8974008u},
 {0u,8974009u,8974009u},
 {0u,8974010u,8974010u},
 {0u,8974011u,8974011u},
 {0u,8974012u,8974012u},
 {},
 {0u,8974014u,8974014u},
 {0u,8974000u,0u}
};
inline constexpr U32 heroAFlag=19531102u,heroAFirst=8974102u;
inline constexpr U8 heroAClass[]={1};
inline constexpr Rule heroARules[]={{0u,8974102u,8974102u}};
inline constexpr U32 heroPlayerFlag=19531300u;
inline constexpr U8 heroPlayerClass[]={6,0,2,0,0,0,3,8};
inline constexpr Rule heroPlayerRules[]={
 {0,8975100,8975100},{},{0,8975102,8975102},{},{},{},{0,8975106,8975106},{0,8975107,8975107}};
inline constexpr U32 beastChewCard=8975107u,beastChewFlag=19531307u;   // 【执行者】大狗嚼嚼嚼
constexpr bool HeroPlayerFlag(U32 f) noexcept {return f-heroPlayerFlag<8u&&heroPlayerClass[f-heroPlayerFlag];}
inline constexpr Rule drawSwordRule={0u,8975700u,8975700u};
inline constexpr Rule tarnishedFateRule={0u,8974400u,8974400u};
inline constexpr Rule echoReleaseRule={0u,8974500u,8974503u};   // 残影释放: offered until the fourth step
inline constexpr Rule fateWeaponRule={0u,8974300u,8974300u};
inline constexpr U32 craftsmanCard=8972170u,craftsmanFlag=19532200u;
inline constexpr Rule craftsmanRule={0u,craftsmanCard,craftsmanCard};
inline constexpr U32 goughCard=8974130u,goughFlag=19532400u;   //  盲眼戈夫的觉悟
inline constexpr Rule goughRule={0u,goughCard,goughCard};
inline constexpr U32 clawCard=8974240u,clawFlag=19532500u;   //  【追踪者】技艺后的追击视为蓄力攻击
inline constexpr Rule clawRule={0u,clawCard,clawCard};
inline constexpr U32 jumpFlag=19532299u,jumpCard=8974029u,gargoyleCard=8974036u,steleCard=8974037u,steleFlag=jumpFlag+8u,duchessCard=8974039u,duchessFlag=jumpFlag+10u;   //  跳跃攻击能力: 死骑士的巡游, 风暴王／失乡骑士／鸦山的庇护, 黑骑士／葛孚雷／落叶丹恩／神鸟战士的盟誓, 石像鬼的觉悟, 无赖 踏碑跃击, 女爵 跃影重演
inline constexpr Rule jumpRules[]={
 {0u,8974029u,8974029u},
 {0u,8974030u,8974030u},
 {0u,8974031u,8974031u},
 {0u,8974032u,8974032u},
 {0u,8974033u,8974033u},
 {0u,8974034u,8974034u},
 {0u,8974035u,8974035u},
 {0u,8974036u,8974036u},
 {0u,8974037u,8974037u},
 {0u,8974038u,8974038u},
 {0u,8974039u,8974039u}};
constexpr const Rule* FindRule(U32 flag) noexcept {
 if(flag-jumpFlag<11u)return jumpRules[flag-jumpFlag].item?&jumpRules[flag-jumpFlag]:nullptr;
 if(flag>=19531000u&&flag<=19531015u&&generalV1[flag-19531000u].item)return &generalV1[flag-19531000u];
 if(flag==heroAFlag)return &heroARules[flag-heroAFlag];
 if(HeroPlayerFlag(flag))return &heroPlayerRules[flag-heroPlayerFlag];
 if(flag==19531800u)return &drawSwordRule;
 if(flag==19532000u)return &tarnishedFateRule;
 if(flag==19531900u)return &fateWeaponRule;
 if(flag==19532100u)return &echoReleaseRule;
 if(flag==craftsmanFlag)return &craftsmanRule;
 if(flag==goughFlag)return &goughRule;
 if(flag==clawFlag)return &clawRule;
 if(flag==hawkFlag)return &hawkRule;
 if(flag==morgottFlag)return &morgottRule;
 if(flag==hpSkillFlag)return &hpSkillRule;
 if(flag==ultimateAwakeningFlag)return &ultimateAwakeningRule;
 return flag>=firstFlag && flag-firstFlag<rules.size()?&rules[flag-firstFlag]:nullptr;
}
}

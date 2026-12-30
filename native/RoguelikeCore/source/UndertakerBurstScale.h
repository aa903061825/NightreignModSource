#pragma once
// NightCurse 震地
//the ground crack's AtkParam_Pc rows are flat, because a SpEffect-fired bullet
// gets no weapon attack power. The stat bonus is added in ironeye_triple::Settlement (0x43BE60 entry hook) with the native
// weapon formula: AR = base x (1 + sum(correct / 100 x CalcCorrectGraph(stat) / 100)), using the curve rows the regulation's
// weapons use for that damage type (holy: correctType_Dark 4; physical: correctType_Physics 0).
// Stats = PlayerGameData +0x40 strength / +0x4C faith / +0x50 arcane: SetLevel 0x140209E20 copies HeroStatusParam's eight
// stat bytes (vigor..arcane) to +0x34..+0x50 in order. The settled HP packet is scaled by the AR ratio (defence is not
// recomputed), the same packet fields Iron Eye's sequential damage scales.
//  (-> 按属性补正): every extra summon whose bullets a SpEffect fires (fixed damage) joins the table. Hero-tree summons scale by
// the hero's own stats on the linear 0..300 curve (row 4), weights set so Lv15 = x1.98 like the old HKS level scalers (SpEffect
// 1262980-994 / 1262878-892, now x1.0; 死线轰击's per-level rows now all carry the Lv1 damage); item / ability / oath summons
// (any hero) scale by level: Lv1 x1.0, +0.07 a level to Lv15 x1.98, then +0.036 to Lv30 x2.52.
// Stats = PlayerGameData +0x34.. base + the add*Status bytes (SpEffectParam +0x31E..) of the player's active SpEffects, as
// RelicPeers OwnStats (the status page) reads them, so stat relics and talismans count; a stat past 99 sits on the curve's top.
// Level = PlayerGameData +0x68.:
namespace ut_burst {
struct Curve {float stat[5];float grow[5];};   // CalcCorrectGraph stageMaxVal / stageMaxGrowVal; adjPt_maxGrowVal is 1 (linear) in both rows
// regulation rows for correction curves 0 and 4
constexpr Curve Physical{{0,24,49,74,99},{0,96,168,216,240}};   // row 0
constexpr Curve Holy{{0,99,99,99,99},{0,300,300,300,300}};      // row 4 (linear 0..300 over stat 0..99)
// stat slots in the order of PlayerGameData +0x34.. / SpEffectParam add*Status: vigor mind endurance strength dexterity int faith arcane
enum Stat : unsigned {Strength=3,Dexterity=4,Intelligence=5,Faith=6,Arcane=7,None=8};
struct Entry {U32 lo,hi;const Curve* curve;unsigned stat[2];float correct[2];const char* name;};   // curve nullptr = by level
constexpr Entry Entries[]={
 // NightCurse 震地 (make_prepare.py QUAKE_BLAST holy 150 / QUAKE_B blood 80; its bleed 80 rides the bullet, unscaled);
 //圣光残影  ; 血影爆裂; 圣土 / 血池
 {1260133,1260133,&Holy,{Faith,Strength},{50,30},"holy"},
 {1260135,1260135,&Physical,{Strength,Arcane},{40,40},"blood"},
 {1260214,1260214,&Holy,{Faith,Strength},{50,30},"blink"},
 {1260243,1260243,&Physical,{Strength,Arcane},{40,40},"blink-blood"},
 {1260240,1260241,&Holy,{Faith,Strength},{50,30},"ground"},
 {1260242,1260242,&Physical,{Strength,Arcane},{40,40},"pool-tick"},
 //  hero trees (Lv15 = x1.98 at the hero's Lv15 stats)
 {1260075,1260075,&Holy,{Strength,None},{64.7f,0},"ut-glass"},                 // 送葬者 琉璃迸裂 physical 350
 {1263502,1263502,&Holy,{Intelligence,None},{63.5f,0},"recluse-int"},          // 隐士 元素追击 魔力辉剑
 {1263506,1263507,&Holy,{Intelligence,None},{63.5f,0},"recluse-int"},          // 隐士 血棘爆发 (magic)
 {1263510,1263510,&Holy,{Intelligence,None},{63.5f,0},"recluse-int"},          // 隐士 碎镜余波 魔力
 {1263503,1263503,&Holy,{Faith,None},{63.5f,0},"recluse-fth"},                 // 隐士 元素追击 火焰
 {1263508,1263509,&Holy,{Faith,None},{63.5f,0},"recluse-fth"},                 // 隐士 元素追击 雷电 / 圣光
 {1263511,1263513,&Holy,{Faith,None},{63.5f,0},"recluse-fth"},                 // 隐士 碎镜余波 火焰 / 雷电 / 圣光
 {1262730,1262733,&Holy,{Strength,None},{47.6f,0},"raider-str"},               // 无赖 碑鸣震地 / 撼山重击 / 崩山跃击 / 岩脉秘法
 {9489932,9489932,&Holy,{Strength,None},{47.6f,0},"raider-str"},               // Raider 落地冲击
 {9489935,9489935,&Holy,{Strength,None},{47.6f,0},"raider-str"},
 {1262767,1262796,&Holy,{Strength,Dexterity},{36,36},"wylder-deadline"},       // 追踪者 死线轰击 + 地火 (all levels = Lv1 damage)
 //  item / ability / oath summons, any hero: by level
 {89990000,89990000,nullptr,{None,None},{0,0},"ult-form"},                     // 终极形态 辉剑
 {89763000,89763000,nullptr,{None,None},{0,0},"serpent"},                      // 连续治疗 火蛇
 {89764102,89764102,nullptr,{None,None},{0,0},"meteor"},                       // 防御回蓝 金陨石
 {89765000,89765000,nullptr,{None,None},{0,0},"icecrag"},                      // 防御回血 冰山
 {89765100,89765100,nullptr,{None,None},{0,0},"snowdrift"},                    // 连续回蓝 雪花
 {89767100,89767104,nullptr,{None,None},{0,0},"energy"},                       // 强化之能量 版本 (x1.35 rows; 104 = 跳劈风暴)
 {89768600,89768600,nullptr,{None,None},{0,0},"albinauric"},                   // 白金之子 协同箭矢
 {8972270,8972270,nullptr,{None,None},{0,0},"stormhawk"},
 {8975300,8975303,nullptr,{None,None},{0,0},"omen-king"},
 {8975200,8975200,nullptr,{None,None},{0,0},"blind-sword"},
 {8974068,8974069,nullptr,{None,None},{0,0},"godfrey"},                     // 葛孚雷的盟誓 两段震波
 {8974146,8974147,nullptr,{None,None},{0,0},"death-knight"},                // 死骑士的巡游 落地死雷 / 瞬雷穿过
 {8974158,8974158,nullptr,{None,None},{0,0},"dane"},                        // 落叶丹恩的盟誓 气浪
 {8974168,8974168,nullptr,{None,None},{0,0},"divine-bird"},                 // 神鸟战士的盟誓 飞羽
 {8972180,8972180,nullptr,{None,None},{0,0},"black-knife"},                    // 黑刀之誓
 {9795001,9795001,nullptr,{None,None},{0,0},"blood-star"},                     // 血星之誓
 {9795020,9795020,nullptr,{None,None},{0,0},"all-knowing"},                    // 百智之誓 辉剑
 {9795022,9795022,nullptr,{None,None},{0,0},"all-knowing"},                    // 百智之誓 黄金落雷
 {89101007,89101007,nullptr,{None,None},{0,0},"strong-guard"},                 // 强防接触脉冲
 {89797060,89797060,nullptr,{None,None},{0,0},"rot-arrow"},                    // 腐败眷属 毒箭
 {99832000,99832000,nullptr,{None,None},{0,0},"ironeye-poison"},              // 铁之眼 毒爆箭
 //  by level too
 {9777400,9777414,nullptr,{None,None},{0,0},"malenia"},                        // 玛莲妮亚技艺 追击 L1-15 (all = L1 damage)
 {9777440,9777454,nullptr,{None,None},{0,0},"malenia"},                        // 玛莲妮亚技艺 技艺 L1-15
 {9777460,9777474,nullptr,{None,None},{0,0},"malenia"},                        // 玛莲妮亚技艺 反击 L1-15
 {8492002,8492024,nullptr,{None,None},{0,0},"colossal-blessing"},              // 巨人祝福 跳劈 / 战技波 (stack tiers stay)
 {8974318,8974318,nullptr,{None,None},{0,0},"colossal-blessing"},              //  8500000 again, from slashes 2 and 3 of 追踪者 连翻重斩
 {8500000,8500001,nullptr,{None,None},{0,0},"colossal-blessing"},              // 巨人祝福 (fixed, no weapon correction)
 {9793000,9793005,nullptr,{None,None},{0,0},"lunar-princess"},                 // 月之公主 暗月冰霜爆发
 {76140000,76140000,nullptr,{None,None},{0,0},"jiahao-moon"},                  // 嘉豪 黑月大剑 黑月光波
 {89762401,89762401,nullptr,{None,None},{0,0},"jiahao-cross"},                 // 嘉豪 阿史米之刃 王者十字
 {12982001,12982066,nullptr,{None,None},{0,0},"native-passive"},               // 原版武器词条 / 遗物召唤的私有攻击行 (12982000 = TAE-shared, out)
 {800000010,800000011,nullptr,{None,None},{0,0},"native-passive"},             // 护符 辉剑
 {890000000,890000000,nullptr,{None,None},{0,0},"native-passive"},             // 护符 复仇灵
 {89729500,89729505,nullptr,{None,None},{0,0},"bloodboon"},                    // 血祭 原版脉冲半伤行
 {89742012,89742012,nullptr,{None,None},{0,0},"tempest"},                      // 潜在能力 跳劈风暴
 {89742020,89742020,nullptr,{None,None},{0,0},"starsplitter"},                 // 碎星 引力环
 {89778000,89778001,nullptr,{None,None},{0,0},"madness-burst"},                // 潜在能力 发狂爆发
 {89727300,89727300,nullptr,{None,None},{0,0},"nearby-lightning"},             // 技艺命中 近身落雷
 {12983000,12983000,nullptr,{None,None},{0,0},"abyss-thunder"},                // 深渊 天雷
 {89780000,89780000,nullptr,{None,None},{0,0},"dynast-pool"},                  // 血池
 {89780021,89780021,nullptr,{None,None},{0,0},"fate-pool"}};                   // 腐败雾／池
// native stage lookup: the first stage whose max >= stat, linear inside it (adjPt 1); past the last stage = its top
constexpr float Grow(const Curve& c,float s) noexcept {
 if(s<=c.stat[0])return c.grow[0];
 for(int i=1;i<5;++i){
  if(s<=c.stat[i]){
   const float span=c.stat[i]-c.stat[i-1];if(span<=0.f)continue;
   return c.grow[i-1]+(c.grow[i]-c.grow[i-1])*(s-c.stat[i-1])/span;
  }
 }
 return c.grow[4];
}
constexpr unsigned Permille(const Entry& e,int s0,int s1) noexcept {
 const float bonus=e.correct[0]/100.f*Grow(*e.curve,float(s0))/100.f+e.correct[1]/100.f*Grow(*e.curve,float(s1))/100.f;
 return unsigned(1000.f*(1.f+bonus)+0.5f);
}
constexpr unsigned LevelPermille(int level) noexcept {
 const int lv=level<1?1:level>30?30:level;
 return lv<=15?1000u+70u*unsigned(lv-1):1980u+36u*unsigned(lv-15);
}
constexpr const Entry* Lookup(U32 attack) noexcept {for(const auto& e:Entries)if(attack>=e.lo&&attack<=e.hi)return &e;return nullptr;}
static_assert(Permille(*Lookup(1260133),45,50)==2136,"holy Lv15 (faith 45, strength 50) = x2.136");
static_assert(Permille(*Lookup(1260133),17,18)==1421,"holy Lv2 (faith 17, strength 18) = x1.421");
static_assert(Permille(*Lookup(1260135),50,10)==1840,"blood Lv15 (strength 50, arcane 10) = x1.840");
static_assert(Permille(*Lookup(1260135),18,10)==1448,"blood Lv2 (strength 18, arcane 10) = x1.448");
static_assert(Permille(*Lookup(1260214),45,50)==2136&&Permille(*Lookup(1260243),50,10)==1840,"blink weights");
static_assert(Permille(*Lookup(1260240),45,50)==2136&&Permille(*Lookup(1260241),45,50)==2136&&Permille(*Lookup(1260242),50,10)==1840,"v57 圣土 / 血池");
static_assert(Permille(*Lookup(1263510),51,0)==1981&&Permille(*Lookup(1263510),5,0)==1096&&Permille(*Lookup(1263510),81,0)==2559,"Recluse int: Lv15 51 / Lv1 5 / Lv30 81");
static_assert(Permille(*Lookup(1263512),51,0)==1981,"Recluse faith Lv15 51");
static_assert(Permille(*Lookup(1262731),68,0)==1981&&Permille(*Lookup(1262731),9,0)==1130&&Permille(*Lookup(1262731),108,0)==2428,"Raider str: Lv15 68 / Lv1 9 / Lv30 108 (past 99 = top)");
static_assert(Permille(*Lookup(1262781),50,40)==1982&&Permille(*Lookup(1262796),5,4)==1098&&Permille(*Lookup(1262767),80,65)==2582,"Wylder str+dex: Lv15 50/40 / Lv1 5/4 / Lv30 80/65");
static_assert(Permille(*Lookup(1260075),50,0)==1980,"琉璃迸裂 Undertaker Lv15 strength 50");
static_assert(Lookup(8974318)&&!Lookup(8974318)->curve&&!Lookup(8974317)&&!Lookup(8974319),"slash copies: the one flat burst only");
static_assert(LevelPermille(1)==1000&&LevelPermille(15)==1980&&LevelPermille(30)==2520&&LevelPermille(99)==2520&&LevelPermille(0)==1000,"level curve");
static_assert(Lookup(1262766)==nullptr&&Lookup(1262797)==nullptr&&Lookup(1263514)==nullptr&&Lookup(1263501)==nullptr,"ranges stay inside");
static_assert(Lookup(12982000)==nullptr&&Lookup(12982067)==nullptr&&Lookup(9777415)==nullptr&&Lookup(9777439)==nullptr&&Lookup(9777475)==nullptr
 &&Lookup(8492001)==nullptr&&Lookup(8492025)==nullptr&&Lookup(9793006)==nullptr&&Lookup(89767105)==nullptr,"v2 ranges stay inside");
static_assert(!Lookup(9777414)->curve&&!Lookup(12982033)->curve&&!Lookup(8492024)->curve&&!Lookup(89767104)->curve,"v2 rows scale by level");
inline constexpr std::uint16_t AddAt[8]={0x31E,0x31F,0x320,0x322,0x323,0x324,0x325,0x326};   // RelicPeers.inc kAddAt
// base + active SpEffect adds, like RelicPeers OwnStats (node +0x68 & 0x80000003 = not active; row = node +0; next = node +0x38)
inline bool Stats(UP player,UP data,int (&out)[8]) noexcept {
 int add[8]{};
 __try{
  for(int k=0;k<8;++k){const int v=Read<int>(data+0x34+4*k,-1);if(v<0||v>999)return false;out[k]=v;}
  const UP m=player?Read<UP>(player+0x190):0;
  if(m&&Read<UP>(m+0x10)==player){
   unsigned guard=0;
   for(UP node=Read<UP>(m+8);node&&guard<4096;node=Read<UP>(node+0x38),++guard){
    if(Read<U32>(node+0x68)&0x80000003u)continue;
    const UP row=Read<UP>(node);if(!row)continue;
    for(int k=0;k<8;++k)add[k]+=Read<std::int8_t>(row+AddAt[k]);
   }
  }
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
 for(int k=0;k<8;++k){const int v=out[k]+add[k];out[k]=v<0?0:v>999?999:v;}
 all_knowing::ForReader(player,data,out[Intelligence],out[Faith]);
 return true;
}
struct Result {unsigned permille{};int s0{},s1{};const char* name{};};
inline Result Find(U32 domain,U32 attack,UP data,UP player) noexcept {
 if(domain!=1||!data)return {};
 const Entry* e=Lookup(attack);if(!e)return {};
 if(!e->curve){
  const int lv=Read<int>(data+0x68,-1);if(lv<1||lv>99)return {};
  return {LevelPermille(lv),lv,0,e->name};
 }
 int st[8]{};if(!Stats(player,data,st))return {};
 const int s0=st[e->stat[0]],s1=e->stat[1]<8?st[e->stat[1]]:0;
 if(s0<1)return {};
 return {Permille(*e,s0,s1),s0,s1,e->name};
}
}

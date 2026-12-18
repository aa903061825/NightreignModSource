// 永夜 party room on the settings screen: the host's live choices and the teammates' suggestions.
// Presentation and intent only. The host's layers change only through the host's own screen (采纳 included);
// a teammate's suggestion is a wish, never a layer.
#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include "imgui.h"
#include "abyss_model.h"
namespace abyss_party {
inline constexpr int kMaxMembers = 6;
enum class Verdict : std::uint8_t { None = 0, Accepted = 1, Rejected = 2 };
struct Member {
    std::uint64_t id{};
    std::string name;          // persona name, UTF-8 (logs and tests; the screen draws nameTex)
    ImTextureID avatar{};      // 0 = not loaded (yet): a plain silhouette on a coloured disc
    ImTextureID nameTex{};     // the name drawn by Windows (party_name_raster.h); 0 = not ready
    float nameW{}, nameH{}, nameEm{};  // its pixel size and the font size it was drawn at
    bool host{}, self{};
    int focus = -1;            // option this member is looking at; kOptionCount = 出击; -1 = unknown
    // At most one suggestion per member. A new one gets a new serial.
    int option = -1, target = 0;
    std::uint32_t serial{};
    std::uint8_t quip{};       // picked by the suggester, so everyone sees the same line
    std::uint64_t seconded{};  // id of the member this agrees with (附议), 0 = own idea
    std::uint32_t pokes{};     // running count of 催房主 presses
    Verdict verdict{};         // the host's answer to `serial` (None while it waits)
    bool Suggesting() const { return option >= 0 && option < int(abyss::kOptionCount) && serial; }
    bool Pending() const { return Suggesting() && verdict == Verdict::None; }
};
struct View {
    bool active = false;       // a room with teammates is on the settings screen
    int count = 0;
    std::array<Member, kMaxMembers> members{};
    bool On() const { return active && count > 1; }
    const Member* Find(std::uint64_t id) const {
        for (int i = 0; i < count; ++i) if (members[i].id == id) return &members[i];
        return nullptr;
    }
    const Member* Self() const { for (int i = 0; i < count; ++i) if (members[i].self) return &members[i]; return nullptr; }
    const Member* Host() const { for (int i = 0; i < count; ++i) if (members[i].host) return &members[i]; return nullptr; }
};

// ---- lines. The suggester's quip byte picks one, so everyone sees the same line; direction is read
// against the host's value now. Higher layer = harder for every option (player sliders: right = 削弱).
inline constexpr const char* kHarder[] = {
    "就这？再加点", "怕什么，冲！", "这点难度不够塞牙缝", "我觉得我行", "难一点才好玩", "上强度！",
    "再来亿点点", "手痒了", "不够刺激", "我能打十个", "菜就多练", "强度不够，激情来凑",
    "我的剑早就饥渴难耐了", "加点料", "今天手感好", "怕的话先回圆桌", "躺赢没意思", "难度是用来突破的",
    "我已经热身完了", "再难一点也能过", "这难度我闭眼打", "相信我，没问题"};
inline constexpr const char* kHarderMax[] = {
    "直接拉满！", "加满！加满！", "今天就是来受苦的", "满上！", "要玩就玩最难的", "梭哈！",
    "一步到位", "不拉满不出门", "痛苦面具已戴好", "极限挑战，启动", "全加上，别犹豫", "死了算我的"};
inline constexpr const char* kEasier[] = {
    "求放过", "手下留情啊", "我只是个孩子", "稳一点吧……", "保命要紧", "别太狠了",
    "我还想多活一会", "温柔一点", "今天状态不好", "先热热身", "饶了我吧", "我手柄没电了",
    "昨晚没睡好", "我是来看风景的", "降一点点就好", "别逞强了", "我是来度假的", "上次死得好惨",
    "心脏受不了", "量力而行", "差不多得了", "这谁顶得住啊"};
inline constexpr const char* kEasierMax[] = {
    "全关了吧求你", "我想活着回去", "给条活路", "一键降到底", "我选择当咸鱼", "回归初心",
    "能多简单就多简单", "我是来观光的", "全减！全减！", "今天只想躺平", "让我赢一把吧", "最低难度，最高快乐"};
inline constexpr const char* kSwitchOn[] = {
    "开开开！", "来点刺激的", "不开没意思", "打开看看", "必须安排上",
    "开！出事我背", "整活！", "试试又不会少块肉", "没开过，好奇", "开了才算永夜"};
inline constexpr const char* kSwitchOff[] = {
    "关掉关掉", "这个不要啊", "放过我吧", "关了吧，求你", "这个太折磨了",
    "上次就是它害的", "别开别开", "关了世界清净", "我有心理阴影了", "下次再开"};
inline constexpr const char* kSecond[] = {
    "+1", "附议！", "我也觉得", "说得对", "+10086", "同意", "楼上说得对", "就这么定了",
    "英雄所见略同", "我也是这么想的", "跟一个", "顶！", "举双手赞成", "没毛病", "听他的", "一样一样"};
inline constexpr const char* kStubborn[] = {   // the same row again after 驳回
    "我再说一遍！", "我不服！", "再考虑考虑？", "房主三思啊", "真的不考虑一下？", "我坚持！",
    "就这一次，求你了", "我还会回来的", "驳回无效！", "你再看看", "最后一次，真的", "不接受，重新提"};
inline constexpr const char* kWithdraw[] = {
    "当我没说", "算了算了", "我开玩笑的", "手滑了", "撤了撤了", "我再想想",
    "就当无事发生", "收回收回", "我闭嘴", "刚才不是我", "溜了溜了", "没事了没事了"};
inline constexpr const char* kPoke[] = {
    "快点出击！", "天都黑了", "饭都要凉了", "房主睡着了？", "咚咚咚", "我准备好了！",
    "再不走我先开摆了", "走走走！", "等得花儿都谢了", "房主在泡面吗", "出发出发", "我都打了三个哈欠",
    "还在看说明？", "别调了，走吧", "冲冲冲！", "夜王等急了", "喂喂，还在吗", "3、2、1……",
    "我武器都磨好了", "再不走天就亮了", "你是在下棋吗", "我先去门口等你",
    "急急急", "在？", "家人们谁懂啊", "我真的会谢", "蚌埠住了", "急了急了",
    "你就说走不走吧", "主打一个等待", "我人麻了", "啊对对对，快走", "急急如律令", "鼠鼠我等不及了",
    "房主你是懂拖延的", "我的耐心正在加载", "尊嘟假嘟，还不走", "就差你了", "芜湖，起飞！", "一整个等住了"};
inline constexpr const char* kPokeSpam[] = {   // three or more presses in one burst
    "急急急急急急急急急", "急急急急急急急急急急急急", "急急急急急急急急急！！！", "啊啊啊啊啊啊啊啊",
    "快快快快快快快快", "冲冲冲冲冲冲冲冲", "走走走走走走走走", "？？？？？？？？",
    "催催催催催催催催", "房主房主房主房主", "出击出击出击出击", "在吗在吗在吗在吗"};
inline constexpr const char* kAccepted[] = {   // the suggester's reaction to 采纳
    "被采纳了！", "房主英明", "听我的没错", "我真聪明", "房主好人", "完美！",
    "就知道你懂我", "耶！", "有眼光", "这波我的", "嘿嘿", "房主万岁", "泰裤辣！", "格局打开了"};
inline constexpr const char* kRejected[] = {   // ... and to 驳回
    "被驳回了……", "（委屈）", "房主好凶", "呜呜呜", "好吧……", "我记住你了",
    "哼！", "心碎了", "行吧，你是房主", "我不说话了", "小本本记下了", "等着瞧", "破防了", "我emo了"};
inline constexpr const char* kIdle[] = {   // a teammate with nothing pending (header card)
    "围观中", "嗑瓜子中", "发呆中", "摸鱼中", "在磨刀", "看攻略中", "热身中", "神游中", "喝水去了", "在挑武器"};

// Lines that only make sense on one row. day: 0 = any, 1 = 第一日 rows, 2 = 第二日 rows.
struct RowLine { abyss::Effect effect; int day; bool harder; const char* text; };
inline constexpr RowLine kRowLines[] = {
    {abyss::Effect::Health, 0, true, "血厚才耐砍"}, {abyss::Effect::Health, 0, true, "刮痧也是一种乐趣"},
    {abyss::Effect::Health, 1, true, "第一天就让我砍不动"}, {abyss::Effect::Health, 2, true, "后期怪要有排面"},
    {abyss::Effect::Health, 2, true, "第二天才是正餐"},
    {abyss::Effect::Health, 0, false, "刮痧刮到天亮"}, {abyss::Effect::Health, 0, false, "我砍到手都酸了"},
    {abyss::Effect::Health, 0, false, "一刀一个才爽"}, {abyss::Effect::Health, 1, false, "第一天别这么肉"},
    {abyss::Effect::Health, 2, false, "砍到天亮都砍不完"},
    {abyss::Effect::Attack, 0, true, "疼才记得住"}, {abyss::Effect::Attack, 0, true, "打的就是心跳"},
    {abyss::Effect::Attack, 1, true, "第一天就要见血"}, {abyss::Effect::Attack, 2, true, "后期就该刀刀见血"},
    {abyss::Effect::Attack, 0, false, "一碰就倒谁顶得住"}, {abyss::Effect::Attack, 0, false, "别让我原地躺平"},
    {abyss::Effect::Attack, 1, false, "我还没捡到装备呢"}, {abyss::Effect::Attack, 2, false, "后期一套就没了"},
    {abyss::Effect::Toughness, 0, true, "打不出硬直才刺激"}, {abyss::Effect::Toughness, 0, true, "让它们站稳点"},
    {abyss::Effect::Toughness, 0, true, "硬碰硬才好玩"},
    {abyss::Effect::Toughness, 0, false, "让我砍出个硬直吧"}, {abyss::Effect::Toughness, 0, false, "我的连招需要硬直"},
    {abyss::Effect::Toughness, 0, false, "处决才是浪漫"},
    {abyss::Effect::Resistance, 0, true, "毒不倒才叫对手"}, {abyss::Effect::Resistance, 0, true, "出血流也得有挑战"},
    {abyss::Effect::Resistance, 0, false, "出血流要活下去"}, {abyss::Effect::Resistance, 0, false, "让我的毒刀发挥一下"},
    {abyss::Effect::Resistance, 0, false, "冻住！不许走"},
    {abyss::Effect::Mutation, 0, true, "红皮多，掉宝多"}, {abyss::Effect::Mutation, 0, true, "红色才喜庆"},
    {abyss::Effect::Mutation, 0, true, "全给我变红"},
    {abyss::Effect::Mutation, 0, false, "红皮看着就疼"}, {abyss::Effect::Mutation, 0, false, "见了红皮都绕道"},
    {abyss::Effect::Mutation, 0, false, "红的少一点吧"},
    {abyss::Effect::SkyThunder, 0, true, "让雷来得更猛烈些"}, {abyss::Effect::SkyThunder, 0, true, "人体导电实验"},
    {abyss::Effect::SkyThunder, 0, true, "被劈也是一种缘分"}, {abyss::Effect::SkyThunder, 0, true, "雷电法王在此"},
    {abyss::Effect::SkyThunder, 0, false, "我不想再被雷劈了"}, {abyss::Effect::SkyThunder, 0, false, "上次被劈到怀疑人生"},
    {abyss::Effect::SkyThunder, 0, false, "头发都劈焦了"}, {abyss::Effect::SkyThunder, 0, false, "怕了怕了"},
    {abyss::Effect::PlayerAttack, 0, true, "刮痧流了解一下"}, {abyss::Effect::PlayerAttack, 0, true, "用爱感化敌人"},
    {abyss::Effect::PlayerAttack, 0, true, "攻击太高没意思"},
    {abyss::Effect::PlayerAttack, 0, false, "我要一刀999"}, {abyss::Effect::PlayerAttack, 0, false, "砍不动啊"},
    {abyss::Effect::PlayerAttack, 0, false, "让我多砍一点"},
    {abyss::Effect::PlayerHealth, 0, true, "血少才有紧张感"}, {abyss::Effect::PlayerHealth, 0, true, "一滴血也能过"},
    {abyss::Effect::PlayerHealth, 0, false, "多点血才有安全感"}, {abyss::Effect::PlayerHealth, 0, false, "血条再长一点"},
    {abyss::Effect::PlayerDamageTaken, 0, true, "挨一下就知道疼"}, {abyss::Effect::PlayerDamageTaken, 0, true, "我皮糙肉厚"},
    {abyss::Effect::PlayerDamageTaken, 0, false, "我是脆皮"}, {abyss::Effect::PlayerDamageTaken, 0, false, "疼疼疼，少挨点"},
    {abyss::Effect::PlayerDamageTaken, 0, false, "我怕疼"},
    {abyss::Effect::Stamina, 0, true, "翻滚是奢侈品"}, {abyss::Effect::Stamina, 0, true, "精力管理大师在此"},
    {abyss::Effect::Stamina, 0, false, "我想多滚几下"}, {abyss::Effect::Stamina, 0, false, "翻滚停不下来"},
    {abyss::Effect::Stamina, 0, false, "精力条太短了"},
    {abyss::Effect::Flask, 0, true, "圣杯瓶？那是什么"}, {abyss::Effect::Flask, 0, true, "不喝药才是真勇士"},
    {abyss::Effect::Flask, 0, false, "多喝两口不过分吧"}, {abyss::Effect::Flask, 0, false, "圣杯瓶就是我的命"},
    {abyss::Effect::Flask, 0, false, "让我喝个痛快"},
    {abyss::Effect::Ultimate, 0, true, "绝招要省着用"}, {abyss::Effect::Ultimate, 0, true, "绝招是什么，能吃吗"},
    {abyss::Effect::Ultimate, 0, false, "我要一直放绝招"}, {abyss::Effect::Ultimate, 0, false, "绝招多来点"},
    {abyss::Effect::Heal, 0, true, "回血？不存在的"}, {abyss::Effect::Heal, 0, true, "掉血才有意思"},
    {abyss::Effect::Heal, 0, false, "多回点血嘛"}, {abyss::Effect::Heal, 0, false, "回血慢死了"},
    {abyss::Effect::Rune, 0, true, "穷才能锻炼人"}, {abyss::Effect::Rune, 0, true, "卢恩是身外之物"},
    {abyss::Effect::Rune, 0, false, "我要发财"}, {abyss::Effect::Rune, 0, false, "卢恩多多益善"},
    {abyss::Effect::Rune, 0, false, "让我升级快一点"},
    {abyss::Effect::StatusResist, 0, true, "中毒也是一种体验"}, {abyss::Effect::StatusResist, 0, true, "异常？我不怕"},
    {abyss::Effect::StatusResist, 0, false, "我怕中毒"}, {abyss::Effect::StatusResist, 0, false, "被冻住太难受了"},
    {abyss::Effect::Erosion, 0, true, "边走边掉血，刺激"}, {abyss::Effect::Erosion, 0, true, "让血条动起来"},
    {abyss::Effect::Erosion, 0, true, "跑图也要紧张起来"},
    {abyss::Effect::Erosion, 0, false, "血一直掉好慌"}, {abyss::Effect::Erosion, 0, false, "让我安心跑个图"},
    {abyss::Effect::Erosion, 0, false, "走路都掉血太难了"},
    {abyss::Effect::NightlordChain, 0, true, "一个夜王不够打"}, {abyss::Effect::NightlordChain, 0, true, "连战才过瘾"},
    {abyss::Effect::NightlordChain, 0, true, "买一送一！"}, {abyss::Effect::NightlordChain, 0, true, "夜王全都给我来"},
    {abyss::Effect::NightlordChain, 0, false, "打一个就够累了"}, {abyss::Effect::NightlordChain, 0, false, "一个夜王就要命了"},
    {abyss::Effect::NightlordChain, 0, false, "一个就好，真的"}};

template <std::size_t N> const char* Pick(const char* const (&lines)[N], unsigned i) { return lines[i % N]; }
// Spreads a seed (serial, poke count, member id) over a pool so neighbours don't land on neighbouring lines.
inline unsigned Mix(std::uint64_t x) {
    x ^= x >> 33; x *= 0xff51afd7ed558ccdull; x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ull; x ^= x >> 33;
    return unsigned(x);
}
inline const char* RowPick(int option, bool harder, unsigned i) {
    const auto& o = abyss::kOptions[option];
    const int day = o.period == abyss::Period::FirstDay ? 1 : o.period == abyss::Period::LaterDays ? 2 : 0;
    auto match = [&](const RowLine& l) { return l.effect == o.effect && l.harder == harder && (!l.day || l.day == day); };
    unsigned n = 0;
    for (const auto& l : kRowLines) n += match(l);
    if (!n) return nullptr;
    i %= n;
    for (const auto& l : kRowLines) if (match(l) && !i--) return l.text;
    return nullptr;
}

// `again`: the same row right after the host said no.
inline const char* SuggestLine(const Member& m, int current, bool again = false) {
    if (!m.Suggesting()) return "";
    if (again) return Pick(kStubborn, m.quip);
    if (m.seconded) return Pick(kSecond, m.quip);
    const auto& o = abyss::kOptions[m.option];
    const bool sw = o.cap == 1 && o.boostCap == 0;
    const int d = m.target - current;
    if (!sw && !d) return Pick(kSecond, m.quip);
    const bool harder = sw ? m.target != 0 : d > 0;
    if (m.quip & 1) if (const char* row = RowPick(m.option, harder, m.quip >> 1)) return row;   // half the time
    const unsigned q = m.quip >> 1;
    if (sw) return harder ? Pick(kSwitchOn, q) : Pick(kSwitchOff, q);
    if (harder) return (m.target >= abyss::MaxLayer(m.option) || d >= 5) ? Pick(kHarderMax, q) : Pick(kHarder, q);
    return (m.target <= abyss::MinLayer(m.option) || d <= -5) ? Pick(kEasierMax, q) : Pick(kEasier, q);
}
inline const char* IdleLine(std::uint64_t id) { return Pick(kIdle, Mix(id)); }

//The value the way the row prints it: 「开」「关」, player sliders 「+3 增强」「-2 削弱」, enemy bars the layer count.
inline std::string ValueLabel(int option, int v) {
    const auto& o = abyss::kOptions[option];
    if (o.cap == 1 && o.boostCap == 0) return v ? "开" : "关";
    char b[32];
    if (o.boostCap > 0) {
        if (v < 0) snprintf(b, sizeof b, "+%d 增强", -v);
        else if (v > 0) snprintf(b, sizeof b, "-%d 削弱", v);
        else snprintf(b, sizeof b, "0");
    } else snprintf(b, sizeof b, "%d 层", v);
    return b;
}
}  // namespace abyss_party

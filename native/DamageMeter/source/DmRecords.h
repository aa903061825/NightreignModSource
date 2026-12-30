// 战绩文件：每局一个 JSON，放在 DLL 旁边的 Records/ 里，启动器的「战绩」页读。纯逻辑，单元测试直接用。
// 局内 F9 只看本次启动打完的局；更早的局只在这里（和 DamageMeter.history.dmh）。
#pragma once
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>
#include "DmCore.h"

namespace dm::records {
constexpr const char* Schema = "EldenNR.DamageMeter.Run.v1";
constexpr std::size_t RetainedFiles = 300;
// 联机大厅读的本机实况（DLL 旁边的 live.json，启动器 LobbyGameProbe 读）：当前角色 0..9，别的值写 -1
constexpr const char* LiveSchema = "EldenNR.DamageMeter.Live.v1";
inline std::string LiveJson(unsigned long pid, int hero) {
    char b[96]; std::snprintf(b, sizeof b, "{\"schema\":\"%s\",\"pid\":%lu,\"hero\":%d}", LiveSchema, pid, hero >= 0 && hero <= 9 ? hero : -1);
    return b;
}

inline void Escape(std::string& out, const char* text) {
    out += '"';
    for (const char* p = text; p && *p; ++p) {
        const auto c = static_cast<unsigned char>(*p);
        if (c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += static_cast<char>(c);
    }
    out += '"';
}
inline void Number(std::string& out, const char* key, U64 value, bool comma = true) {
    char b[64]; std::snprintf(b, sizeof b, "\"%s\":%llu%s", key, static_cast<unsigned long long>(value), comma ? "," : ""); out += b;
}
inline const char* OutcomeName(RunOutcome o) {
    switch (o) { case RunOutcome::Victory: return "victory"; case RunOutcome::Defeat: return "defeat"; case RunOutcome::Left: return "left"; default: return "unknown"; }
}
// 文件名：开始时间 + 局号，同一局重写时名字不变
inline std::string FileName(const RunRecord& run) {
    std::tm local{}; const std::time_t t = static_cast<std::time_t>(run.wallStart);
    char b[64];
    if (run.wallStart > 0 && localtime_s(&local, &t) == 0) std::snprintf(b, sizeof b, "run-%04d%02d%02d-%02d%02d%02d-%u.json", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec, run.serial);
    else std::snprintf(b, sizeof b, "run-unknown-%u.json", run.serial);
    return b;
}
inline void Counters(std::string& out, const dm::Counters& c) {
    out += "\"damage\":" + std::to_string(c[Damage]) + ",\"taken\":" + std::to_string(c[Taken]) + ",\"kills\":" + std::to_string(c[Kills]) +
           ",\"hits\":" + std::to_string(c[Hits]) + ",\"dot\":" + std::to_string(c[Dot]) + ",\"summon\":" + std::to_string(c[Summon]);
    out += ",\"types\":{\"physical\":" + std::to_string(c[Phys]) + ",\"magic\":" + std::to_string(c[Magic]) + ",\"fire\":" + std::to_string(c[Fire]) +
           ",\"lightning\":" + std::to_string(c[Light]) + ",\"holy\":" + std::to_string(c[Holy]) + "}";
    static constexpr const char* keys[kAilments] = {"bleed", "frost", "poison", "rot", "sleep", "madness", "deathBlight"};
    out += ",\"ailments\":{";
    for (int i = 0; i < kAilments; ++i) {
        if (i) out += ',';
        out += '"'; out += keys[i]; out += "\":{\"buildup\":" + std::to_string(c[BuildBleed + i]) + ",\"procs\":" + std::to_string(c[ProcBleed + i]) + "}";
    }
    out += '}';
}
inline void Float(std::string& out, float v) {
    char b[32]; std::snprintf(b, sizeof b, "%.2f", static_cast<double>(std::isfinite(v) ? v : 0.0f)); out += b;
}
inline const char* SourceName(LoadoutSource s) {
    switch (s) { case LoadoutSource::Self: return "self"; case LoadoutSource::Peer: return "peer"; case LoadoutSource::Native: return "native"; default: return "none"; }
}
// 结算信息：weapons 按装配槽 0..5（偶数左手、奇数右手），id 是带类别位的物品 ID（0xFFFFFFFF = 空）；route 每点 [毫秒, x, y]（结算地图坐标）
inline void LoadoutJson(std::string& out, const Loadout& l) {
    out += ",\"loadout\":{\"source\":\""; out += SourceName(l.source); out += "\",\"level\":" + std::to_string(l.level) + ",\"downs\":" + (l.downs >= 0 ? std::to_string(l.downs) : std::string("null")) +
           ",\"rescues\":" + (l.rescues >= 0 ? std::to_string(l.rescues) : std::string("null")) + ",\"weapons\":[";
    for (std::size_t i = 0; i < l.weapons.size(); ++i) {
        const auto& w = l.weapons[i];
        if (i) out += ',';
        out += "{\"slot\":" + std::to_string(i) + ",\"id\":" + (w.Valid() ? std::to_string(w.id) : std::string("null")) + ",\"effects\":[";
        for (std::size_t k = 0; k < w.effects.size(); ++k) { if (k) out += ','; out += std::to_string(w.effects[k]); }
        out += "],\"extra\":[" + std::to_string(w.extra[0]) + ',' + std::to_string(w.extra[1]) + "],\"value\":" + std::to_string(w.value) + '}';
    }
    out += "],\"accessories\":[";
    for (std::size_t i = 0; i < l.accessories.size(); ++i) { if (i) out += ','; out += std::to_string(l.accessories[i]); }
    out += "],\"stats\":";
    if (l.statsValid) { out += '['; for (std::size_t i = 0; i < l.stats.size(); ++i) { if (i) out += ','; out += std::to_string(l.stats[i]); } out += ']'; }
    else out += "null";
    out += ",\"relics\":";
    if (RelicsV2Ok(l.relicsV2)) out += l.relicsV2;   // 遗物大改后：Abyss 给的原样（启动器按 "v":2 认）
    else if (l.relics.Valid()) {
        out += "{\"vessel\":" + (l.relics.vessel > 0 ? std::to_string(l.relics.vessel) : std::string("null")) + ",\"slots\":[";
        for (std::size_t i = 0; i < l.relics.slots.size(); ++i) {
            const auto& r = l.relics.slots[i];
            if (i) out += ',';
            out += "{\"id\":" + (r.Valid() ? std::to_string(r.id) : std::string("null")) + ",\"effects\":[";
            for (std::size_t k = 0; k < 3; ++k) { if (k) out += ','; out += std::to_string(r.effects[k]); }
            out += "],\"curses\":[";
            for (std::size_t k = 0; k < 3; ++k) { if (k) out += ','; out += std::to_string(r.curses[k]); }
            out += "]}";
        }
        out += "]}";
    } else out += "null";
    if (PowersOk(l.powers)) { out += ",\"powers\":"; out += l.powers; }
    if (TreeOk(l.tree)) { out += ",\"tree\":"; out += l.tree; }   // 天赋树：Abyss 给的原样（没有就不写）
    out += ",\"route\":[";
    for (std::size_t i = 0; i < l.route.size(); ++i) {
        if (i) out += ',';
        out += '[' + std::to_string(l.route[i].ms) + ','; Float(out, l.route[i].x); out += ','; Float(out, l.route[i].y); out += ']';
    }
    out += "]}";
}
inline void RowJson(std::string& out, const Row& r, bool full, const detail::Fight* split = nullptr) {
    out += "{\"id\":\"" + std::to_string(r.id) + "\",\"name\":"; Escape(out, r.name);
    out += ",\"hero\":" + std::to_string(r.hero) + ",\"local\":" + (r.local ? "true" : "false") + ",\"inParty\":" + (r.inParty ? "true" : "false") + ",\"synced\":" + (r.synced ? "true" : "false") + ',';
    if (full) Counters(out, r.delta);
    else out += "\"damage\":" + std::to_string(r.delta[Damage]) + ",\"taken\":" + std::to_string(r.delta[Taken]) + ",\"kills\":" + std::to_string(r.delta[Kills]);
    // 团队数据：只写有的人（旧版队友没有这几项，启动器显示“—”）
    if (r.team) out += ",\"poise\":" + std::to_string(r.delta[TeamPoise]) + ",\"breaks\":" + std::to_string(r.delta[TeamBreaks]) + ",\"aggroMs\":" + std::to_string(r.delta[AggroMs]);
    // 本机的明细，只有 Boss 场写：来源、其中打在 Boss 本体上的
    if (full && r.local && split) {
        detail::SourcesJson(out, split->all);
        if (split->bossKnown) { out += ",\"onBoss\":"; detail::PartJson(out, split->boss); }
    }
    out += '}';
}
// 全局那一行的明细：各场相加。covered = 有明细的那些场的伤害；重开游戏接上的局，之前的场没有明细，这时比总伤害小
inline void RunSplitJson(std::string& out, const RunRecord& run) {
    detail::Detail all; const FightRecord* top = nullptr;
    for (const auto& f : run.fights) if (f.split) {
        if (f.split->all.best.amount > all.best.amount) top = &f;
        all.Merge(f.split->all);
    }
    if (all.Empty()) return;
    detail::SourcesJson(out, all); out += ",\"covered\":" + std::to_string(all.Damage());
    detail::AttacksJson(out, all, 16);
    if (all.best.amount) {
        detail::BestJson(out, all.best);
        out += ",\"boss\":"; Escape(out, top && top->boss ? top->bossName : ""); out += '}';
    }
}
// 一局的完整战绩。players = 全局（各场相加），fights = 每场（startMs 是离出发多少毫秒）
inline std::string Json(const RunRecord& run) {
    const FightRecord all = run.Summary();
    std::string out;
    out.reserve(4096 + run.fights.size() * 512);
    out += "{\"schema\":\""; out += Schema; out += "\",";
    Number(out, "serial", run.serial);
    Number(out, "startedAt", static_cast<U64>(run.wallStart > 0 ? run.wallStart : 0));
    Number(out, "durationMs", run.DurationMs());
    Number(out, "combatMs", all.DurationMs());
    out += "\"outcome\":\""; out += OutcomeName(run.outcome); out += "\",\"finished\":"; out += run.finished ? "true," : "false,";
    // 这次出征的 Steam 房间（以后对上同一局队友的战绩；断线接上的局也是它）；字符串，免得 JS 丢精度
    out += "\"expedition\":"; out += run.expedition ? "\"" + std::to_string(run.expedition) + "\"," : std::string("null,");
    // 这局的模式和难度：{"mode":"shenyuan","level":20,"brave":true}，
    // 普通的 level 是 null；不知道（没有永夜模块、旧版）= null
    {
        static const char* const modes[] = {nullptr, "normal", "deep", "yongye", "shenyuan"};
        const unsigned kind = run.mode & 15U;
        out += "\"difficulty\":";
        if (kind >= 1 && kind <= 4) {
            out += "{\"mode\":\""; out += modes[kind]; out += "\",\"level\":";
            out += kind == 1 ? std::string("null") : std::to_string((run.mode >> 8) & 255U);
            if (run.mode & (1U << 16)) out += ",\"brave\":true";
            out += "},";
        } else out += "null,";
    }
    // 深渊的本局诅咒：Abyss 给的原样（启动器按 "v":1 认）；没有就不写
    if (CursesOk(run.curses)) { out += "\"curses\":"; out += run.curses; out += ','; }
    Number(out, "unattributed", all.unattributed);
    out += "\"bosses\":[";
    bool first = true;
    for (const auto& f : run.fights) if (f.boss) { if (!first) out += ','; first = false; Escape(out, f.bossName); }
    out += "],\"players\":[";
    for (std::size_t i = 0; i < all.rows.size(); ++i) {
        if (i) out += ',';
        RowJson(out, all.rows[i], true);
        if (all.rows[i].local) { out.pop_back(); RunSplitJson(out, run); out += '}'; }
        if (const auto* l = run.LoadoutOf(all.rows[i].id)) { out.pop_back(); LoadoutJson(out, *l); out += '}'; }
        if (run.mvp) { out.pop_back(); out += ",\"mvp\":"; out += *run.mvp && *run.mvp == all.rows[i].id ? "true}" : "false}"; }
    }
    out += "],\"kudos\":[";
    for (std::size_t i = 0; i < run.kudos.size(); ++i) {
        if (i) out += ',';
        const auto pair = run.kudos[i];
        out += "{\"from\":\"" + std::to_string(pair.from) + "\",\"to\":\"" + std::to_string(pair.to) + "\"}";
    }
    out += "],\"fights\":[";
    for (std::size_t i = 0; i < run.fights.size(); ++i) {
        const auto& f = run.fights[i];
        if (i) out += ',';
        out += '{';
        Number(out, "startMs", f.startMs >= run.startMs ? f.startMs - run.startMs : 0);
        Number(out, "durationMs", f.DurationMs());
        out += "\"boss\":"; out += f.boss ? "true" : "false"; out += ",\"bossName\":"; Escape(out, f.bossName); out += ',';
        Number(out, "bossMaxHp", f.bossMaxHp);
        Number(out, "unattributed", f.unattributed);
        out += "\"rows\":[";
        for (std::size_t k = 0; k < f.rows.size(); ++k) { if (k) out += ','; RowJson(out, f.rows[k], f.boss, f.split.get()); }
        out += "]}";
    }
    // 本机读到的结算地图信息：地图号与换算参数、阶段（a/b 两个字节，含义未全证）、事件（logId = UserDispLogParam）
    out += "],\"map\":";
    if (run.map.valid) {
        out += "{\"raw\":" + std::to_string(run.map.raw) + ",\"tileX\":" + std::to_string(run.map.tileX) + ",\"tileZ\":" + std::to_string(run.map.tileZ) + ",\"originX\":";
        Float(out, run.map.originX); out += ",\"originZ\":"; Float(out, run.map.originZ); out += ",\"offsetX\":"; Float(out, run.map.offsetX);
        out += ",\"offsetY\":"; Float(out, run.map.offsetY); out += ",\"scale\":";
        char b[32]; std::snprintf(b, sizeof b, "%.6f", static_cast<double>(run.map.scale)); out += b; out += '}';
    } else out += "null";
    out += ",\"phases\":[";
    for (std::size_t i = 0; i < run.phases.size(); ++i) {
        const auto& p = run.phases[i];
        if (i) out += ',';
        out += "{\"a\":" + std::to_string(p.a) + ",\"b\":" + std::to_string(p.b) + ",\"value\":"; Float(out, p.value);
        out += ",\"x\":"; Float(out, p.x); out += ",\"y\":"; Float(out, p.y);
        out += ",\"startMs\":" + std::to_string(p.startMs) + ",\"endMs\":" + std::to_string(p.endMs) + '}';
    }
    out += "],\"events\":[";
    for (std::size_t i = 0; i < run.events.size(); ++i) {
        const auto& e = run.events[i];
        if (i) out += ',';
        out += "{\"ms\":" + std::to_string(e.ms) + ",\"logId\":" + std::to_string(e.logId) + ",\"arg\":" + std::to_string(e.arg) + ",\"aux\":" + std::to_string(e.aux) + ",\"x\":";
        Float(out, e.x); out += ",\"y\":"; Float(out, e.y); out += '}';
    }
    out += "]}";
    return out;
}
}

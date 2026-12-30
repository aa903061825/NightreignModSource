"""从本地道具和掉落表生成潜在能力倾向的两份表头。"""
import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent
POOLS = {4200200, 4200220, 4200300, 4200600, 4200680, 16511001, 16511002}


def generate(path, output):
    data = json.loads(path.read_text("utf-8-sig"))["params"]
    spec = json.loads((ROOT / "categories.json").read_text("utf-8"))
    # 分类按界面顺序排列。数值卡匹配全部通用倾向。
    categories = {int(i): bits for i, bits in spec["types"].items()}
    categories.update({i: 191 for i in spec["stat"]})
    rarity = {r["id"]: r["cells"]["rarity"] for r in data["EquipParamGoods"]["rows"]}
    heroes = {}
    for row in data["ItemTableParam"]["rows"]:
        if row["id"] not in POOLS:
            continue
        c = row["cells"]
        item = c["itemId"]
        if c["itemCategory"] == 1 and c["chanceWeight"] > 0 and item in categories:
            hero = c["onlyForClass"]
            if not 0 <= hero <= 10:
                raise ValueError(f"Unknown hero {hero}")
            heroes[item] = heroes.get(item, 0) | (1 << (hero - 1) if hero else 0x3FF)
    catalog = ROOT.parents[2] / "native/Abyss/src/training_catalog.generated.h"
    names = {int(i): n for i, n in re.findall(r'^ *\{(\d+)u, \d+u, \d+, "([^"]*)"', catalog.read_text("utf-8"), re.M)}
    names[8972454] = "弹幕大师"
    for i in categories:
        if i not in heroes or rarity.get(i) not in (2, 3, 9):
            raise ValueError(f"Missing or unsupported card {i}")
    ui = """// Generated from the ability weights and training catalog.
// The purple, gold and red 潜在能力 of each 「潜在能力倾向」 category, in the order they are listed. Blue ones are not affected, so not here.
#pragma once
#include <cstdint>
namespace yongye_lean {
struct Card { uint32_t goods; uint16_t heroes; uint8_t rarity, cats; };   // heroes: bit = hero 0..9 who can draw it; rarity: 3 gold, 2 purple, 9 red; cats: bit = option
inline constexpr int kCats = 8, kShared = 7, kGeneral = 191;   // bit 64 is 执行者 only: 大狗嚼嚼嚼; bit 128 跳跃攻击, the last option of everybody
inline constexpr int CatOf(int option, int options) { return option == 6 && options < kCats ? 7 : option; }   // an option of the list -> its bit: only 执行者 has the one before the last
// the stat cards go with every category at x1.5 (kGeneral), so none of the lists names them.
inline constexpr Card kCards[] = {
""" + "".join(
        f"    {{{i}u, 0x{heroes[i]:03X}, {rarity[i]}, {cats}}},   // {names[i]}\n"
        for i, cats in categories.items()
    ) + """};
struct Text { uint32_t goods; const char* name; const char* info; };   // cards the training catalogue leaves out
inline constexpr Text kMore[] = {
    {8972454u, "弹幕大师", "射出箭、弩箭，或战技、魔法、祷告射出投射物时，额外射出1发"},
};
}  // namespace yongye_lean
"""
    core = """// Shared with the focus list in yongye_lean.generated.h.
// 「潜在能力倾向」 category (what the player sees listed is what weighs more). Bits: 1 近战 2 远程 4 技艺与绝招 8 异常状态 16 生存 32 额外特效 64 执行者 only: 大狗嚼嚼嚼 (×5) 128 跳跃攻击. Sorted by id.
// 191 = the general stat cards (the training page's 能力值): ×1.5 with any category picked (StyleLean.h kGeneral); Abyss does not list them.
#pragma once
struct PickCard { U32 id; U8 cats; };
inline constexpr U32 kPickCats = 8;
inline constexpr PickCard PickCards[] = {
""" + "".join(
        f"    {{{i}, {cats}}},   // {names[i]}\n" for i, cats in sorted(categories.items())
    ) + "};\n"
    output.mkdir(parents=True, exist_ok=True)
    for name, text in (("yongye_lean.generated.h", ui), ("StylePick.generated.h", core)):
        (output / name).write_bytes(text.encode("utf-8"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("tables", type=Path)
    parser.add_argument("--out", type=Path, default=ROOT / "out")
    args = parser.parse_args()
    generate(args.tables, args.out)

"""attack-subcategory: NR attack-type relics/talismans only boost attacks whose AtkParam_Pc.subCategory1-5
carries the matching tag (SpEffect.magicSubCategoryChange): 119 first light hit (强化轻攻击的第一记攻击
7040000), 104 last hit of a light chain (强化连续攻击的最后攻击 8320000 / 双头剑护符), 100 charged attack
(强化蓄力攻击 8320100 / 斧护符). ER has no 119 at all and ERTE/ERR private TAEs never tagged their own Judges,
so ported weapons silently missed these boosts (150 attacks, e.g. 玛莉卡的石槌 charged slam).
130 = melee weapon attack (提升近战攻击力 relics/affixes/ability card 8320500, 8972300): native NR puts it in
subCategory5 of 2900/2911 direct-hit (BehaviorParam refType 0) weapon attacks; 438 ported rows lacked it.
136 = project ranged tag: 提升远程攻击力 is one SpEffect filtering 105 (arrows/bolts) / 118 / 136, so every
spell carries 136 on its Magic row (or, when both Magic slots are taken, on its damaging attacks); check_spells.

Classes follow native NR tagging by animation (backtested on 1.03.5: 119 at 942/979, 104 at 905/963 events):
first = x000 of each light chain, finisher = last present step of the chain, charged = R2 hold releases.
Each weapon's effective TAE is a{spAtkcategory} over a{wepmotionCategory+hand}; Judges resolve per table
(<1000 -> 1e8, else thousands digit x 1e8) through V, V//100*100, then the global row; bullets follow
HitBulletID / intervalCreateBulletId. Native rows left unchanged keep their native tags.
"""
from pathlib import Path

P = "EquipParamWeapon"
SUB = [f"subCategory{i}" for i in range(1, 6)]
DAMAGE = ["atkPhys", "atkMag", "atkFire", "atkThun", "atkDark", "atkPhysCorrection", "atkMagCorrection",
          "atkFireCorrection", "atkThunCorrection", "atkDarkCorrection"]
FIRST_TAG, FINISH_TAG, CHARGE_TAG = 119, 104, 100
MELEE_TAG = 130
RANGED_TAG = 136  # project tag: spells for 提升远程攻击力 8330103/8330104, which filter 105 / 118 / 136
FIRST ={30000, 32000, 34000, 35000, 38000, 38200, 39000, 39200}
CHAINS = [(b, 6) for b in (30000, 32000, 34000, 35000)] + [(b, 3) for b in (38000, 39000)]
CHARGED = {30500, 30510, 30550, 30560, 30600, 30610, 32500, 32510, 32600, 32610, 32806, 32816, 35600, 35610}
# These hold both the plain (x30/x40) and the charged (x35/x45) hit; only the charged Judges count.
CHARGED_BY_JUDGE = {38100, 39100}
NAMES = {FIRST_TAG: "轻攻击第一击", FINISH_TAG: "连续攻击最后一击", CHARGE_TAG: "蓄力攻击"}


def attack_events(animation: dict) -> list[tuple[int, int]]:
    """(Type, Judge) of attack/bullet behaviour events, minus generic and relic-gated hooks."""
    out = []
    for e in animation.get("Events", []):
        p = e.get("Parameters") or {}
        if e.get("Type") not in (1, 2) or "BehaviorJudgeID" not in p:
            continue
        j = int(p["BehaviorJudgeID"])
        # 1-9 are shared helper Judges; 8xxx/9xxx with a StateInfo are relic hooks (蓄力攻击时刮起冰风暴 ...)
        if 1 <= j <= 9 or (8000 <= j < 10000 and int(p.get("StateInfo") or 0)):
            continue
        out.append((e["Type"], j))
    return out


def wanted_tags(anims: dict[int, list]) -> dict[int, int]:
    """Animation id -> required tag for one weapon's effective moveset."""
    with_attacks = {a for a, ev in anims.items() if ev}
    want = {a: FIRST_TAG for a in FIRST if a in with_attacks}
    for base, n in CHAINS:
        present = [base + 10 * k for k in range(n) if base + 10 * k in with_attacks]
        if len(present) >= 2:
            want.setdefault(present[-1], FINISH_TAG)
    for a in CHARGED & with_attacks:
        want.setdefault(a, CHARGE_TAG)
    return want


def behaviour_row(rows: dict, variation: int, judge: int):
    base, suffix = (100000000, judge) if judge < 1000 else ((judge // 1000) * 100000000, judge % 1000)
    for v in (variation, variation // 100 * 100):
        if base + v * 1000 + suffix in rows:
            return rows[base + v * 1000 + suffix]
    return rows.get(base + suffix) if judge >= 1000 else None


def bullet_atks(bullets: dict, bid: int, seen: set) -> list[int]:
    if bid in seen or bid not in bullets:
        return []
    seen.add(bid)
    b = bullets[bid]
    out = [b["atkId_Bullet"]] if b.get("atkId_Bullet", -1) > 0 else []
    for k in ("HitBulletID", "intervalCreateBulletId"):
        if b.get(k, -1) > 0:
            out += bullet_atks(bullets, b[k], seen)
    return out


def reach(behaviour: dict, bullets: dict, variation: int, judge: int) -> list[int]:
    row = behaviour_row(behaviour, variation, judge)
    if not row:
        return []
    if row.get("refType") == 0:
        return [row["refId"]] if row.get("refId", -1) > 0 else []
    if row.get("refType") == 1:
        return bullet_atks(bullets, row.get("refId", -1), set())
    return []


def missing_tags(anims: dict[int, list], behaviour: dict, bullets: dict, variation: int, atk_tags) -> dict[int, dict]:
    """atk -> {tag, animations}; atk_tags(atk) returns its tag set or None to ignore (native/zero damage)."""
    want = wanted_tags(anims)
    uses: dict[int, dict] = {}
    for anim, events in anims.items():
        for _, judge in events:
            tag = want.get(anim)
            if tag is None and anim in CHARGED_BY_JUDGE and judge < 1000 and judge % 10 >= 5:
                tag = CHARGE_TAG
            for atk in reach(behaviour, bullets, variation, judge):
                uses.setdefault(atk, {}).setdefault(tag, set()).add(anim)
    out = {}
    for atk, by_tag in uses.items():
        tags = atk_tags(atk)
        if tags is None:
            continue
        classes = [t for t in by_tag if t is not None]
        # one Judge serving two attack classes (first and finisher) needs a TAE split, not a tag
        if len(classes) == 1 and classes[0] not in tags:
            out[atk] = {"tag": classes[0], "animations": sorted(by_tag[classes[0]])}
    return out


def missing_melee(anims: dict[int, list], behaviour: dict, bullets: dict, variation: int, atk_tags) -> dict[int, list]:
    """atk -> animations for direct-hit attacks (refType 0) without 130; rows also fired by a bullet are ranged."""
    direct: dict[int, set] = {}
    shot: set[int] = set()
    for anim, events in anims.items():
        for _, judge in events:
            row = behaviour_row(behaviour, variation, judge)
            if not row:
                continue
            if row.get("refType") == 0 and row.get("refId", -1) > 0:
                direct.setdefault(row["refId"], set()).add(anim)
            elif row.get("refType") == 1:
                shot.update(bullet_atks(bullets, row.get("refId", -1), set()))
    out = {}
    for atk, used in direct.items():
        tags = None if atk in shot else atk_tags(atk)
        if tags is not None and MELEE_TAG not in tags:
            out[atk] = sorted(used)
    return out


def melee_slot(cells: dict):
    """Native slot for 130 is subCategory5; else the first empty slot."""
    if not cells.get(SUB[-1]):
        return SUB[-1]
    return next((f for f in SUB if not cells.get(f)), None)


MAGIC_SUB = ["subCategory1", "subCategory2"]
MAGIC_REFS = [f"refId{i}" for i in range(1, 11)] + [f"refCategory{i}" for i in range(1, 11)]


def spell_attacks(magic: dict, bullets: dict) -> list[int]:
    """Attack rows a Magic row reaches: refCategory 0 = attack, 1 = bullet (+ its hit/interval children)."""
    out = []
    for i in range(1, 11):
        ref, cat = magic.get(f"refId{i}", -1), magic.get(f"refCategory{i}")
        if ref is None or ref <= 0:
            continue
        if cat == 0:
            out.append(ref)
        elif cat == 1:
            out += bullet_atks(bullets, ref, set())
    return out


def ranged_slot(cells: dict, fields: list[str]):
    """First empty tag slot; for attacks slot 5 last (native home of 130)."""
    return next((f for f in fields if not cells.get(f)), None)


def ranged_tag_gaps(magic_rows: dict, bullets: dict, atk_rows: dict):
    """Where RANGED_TAG is missing. The ranged card (8330103/8330104) has no spell-type filter, so a spell
    counts only through this tag: on the Magic row (the game reads Magic.subCategory1-2 as the cast's tags,
    see native 1910-1928 / 7043200), or, when both Magic slots are taken, on each damaging attack it reaches.
    Returns (magic {id: field}, attacks {atk: field}, stuck [(magic, atk)])."""
    magic_w, atk_w, stuck = {}, {}, []
    for mid, m in magic_rows.items():
        if RANGED_TAG in (m.get(f) for f in MAGIC_SUB):
            continue
        slot = ranged_slot(m, MAGIC_SUB)
        if slot:
            magic_w[mid] = slot
            continue
        for atk in spell_attacks(m, bullets):
            a = atk_rows.get(atk)
            if a is None or not any((a.get(f) or 0) > 0 for f in DAMAGE) or RANGED_TAG in (a.get(f) for f in SUB):
                continue
            slot = ranged_slot(a, SUB)
            if slot:
                atk_w.setdefault(atk, slot)
            else:
                stuck.append((mid, atk))
    return magic_w, atk_w, stuck


def check_spells(pk, rep, cand, objects) -> None:
    """Every Magic row in scope carries RANGED_TAG (or its damaging attacks do); otherwise 提升远程攻击力 skips it."""
    ids = {i for p, i in objects if p == "Magic"}
    if not ids:
        return
    magic = {r["id"]: r["cells"] for r in cand.column("Magic", MAGIC_SUB + MAGIC_REFS) if r["id"] in ids}
    bullets = {r["id"]: r["cells"] for r in cand.column("Bullet", ["atkId_Bullet", "HitBulletID", "intervalCreateBulletId"])}
    atks = {a for m in magic.values() for a in spell_attacks(m, bullets)}
    cand.fetch({"AtkParam_Pc": atks})
    atk_rows = {a: r["cells"] for a in atks if (r := cand.get("AtkParam_Pc", a)) is not None}
    magic_w, atk_w, stuck = ranged_tag_gaps(magic, bullets, atk_rows)
    for mid, slot in sorted(magic_w.items()):
        rep.add("FAIL", "attack-subcategory", f"Magic:{mid}",
                f"法术没有远程标记 {RANGED_TAG}；提升远程攻击力（8330103/8330104）不会加成它。在 Magic {slot} 写 {RANGED_TAG}",
                expected={"tag": RANGED_TAG, "field": slot})
    for atk, slot in sorted(atk_w.items()):
        rep.add("FAIL", "attack-subcategory", f"Magic->AtkParam_Pc:{atk}",
                f"法术的 Magic 两个标记格都占了，它的攻击行要带远程标记 {RANGED_TAG}；在 AtkParam_Pc {slot} 写 {RANGED_TAG}",
                expected={"tag": RANGED_TAG, "field": slot})
    for mid, atk in stuck:
        rep.add("FAIL", "attack-subcategory", f"Magic:{mid}->AtkParam_Pc:{atk}",
                f"Magic 和 AtkParam_Pc 的标记格都满了，放不下远程标记 {RANGED_TAG}", expected={"tag": RANGED_TAG})


def check(pk, rep, cand, objects, work: Path) -> None:
    import weapon_nr
    weapons = [i for p, i in objects if p == P]
    if not weapons:
        return
    cand.fetch({P: set(weapons)})
    roots = [Path(cand.path).parent, pk.default_target_overlay()]
    anibnd = next((r / "chr" / "c0000.anibnd.dcx" for r in roots if (r / "chr" / "c0000.anibnd.dcx").exists()), None)
    if anibnd is None:
        rep.add("WARN", "attack-subcategory", "-", "找不到 chr/c0000.anibnd.dcx，未检查攻击类型标记")
        return
    behaviour = {r["id"]: r["cells"] for r in cand.column("BehaviorParam_PC", ["refType", "refId"])}
    bullets = {r["id"]: r["cells"] for r in cand.column("Bullet", ["atkId_Bullet", "HitBulletID", "intervalCreateBulletId"])}
    native = weapon_nr.native_regulation(pk)
    for wid in weapons:
        row = cand.get(P, wid)
        if row is None:
            continue
        c = row["cells"]
        v = c.get("behaviorVariationId")
        if not pk.is_id(v):
            continue
        motion, sp = c.get("wepmotionCategory"), c.get("spAtkcategory")
        anims: dict[int, list] = {}
        layers = [sp] + [motion + (c.get(h) or 0) for h in ("wepmotionOneHandId", "wepmotionBothHandId")] if pk.is_id(motion) else [sp]
        for category in dict.fromkeys(x for x in layers if pk.is_id(x)):
            for aid, an in (weapon_nr.tae_animations(pk, anibnd, category, work) or {}).items():
                anims.setdefault(int(aid), attack_events(an))  # private sp TAE overrides same-ID base animations
        if not anims:
            continue
        atks = {a for events in anims.values() for _, j in events for a in reach(behaviour, bullets, v, j)}
        cand.fetch({"AtkParam_Pc": atks})
        native.fetch({"AtkParam_Pc": atks})

        def atk_tags(atk):
            r = cand.get("AtkParam_Pc", atk)
            if r is None or not any((r["cells"].get(f) or 0) > 0 for f in DAMAGE):
                return None
            tags = {r["cells"].get(f) for f in SUB}
            n = native.get("AtkParam_Pc", atk)
            if n is not None and {n["cells"].get(f) for f in SUB} == tags:
                return None  # unchanged native attack keeps native design
            return tags

        missing = missing_tags(anims, behaviour, bullets, v, atk_tags)
        for atk, m in sorted(missing.items()):
            rep.add("FAIL", "attack-subcategory", f"{P}:{wid}->AtkParam_Pc:{atk}",
                    f"动画 {m['animations']} 是{NAMES[m['tag']]}，AtkParam_Pc {atk} 的 subCategory1-5 没有 {m['tag']}；"
                    f"对应的遗物／护符增伤不会生效。在空的 subCategory 格写 {m['tag']}",
                    expected={"tag": m["tag"]})
        for atk, used in sorted(missing_melee(anims, behaviour, bullets, v, atk_tags).items()):
            rep.add("FAIL", "attack-subcategory", f"{P}:{wid}->AtkParam_Pc:{atk}",
                    f"动画 {used[:6]} 是武器直接命中（近战），AtkParam_Pc {atk} 的 subCategory1-5 没有 {MELEE_TAG}；"
                    f"提升近战攻击力的遗物／词条／潜在能力不会生效。原生写在 subCategory5",
                    expected={"tag": MELEE_TAG})

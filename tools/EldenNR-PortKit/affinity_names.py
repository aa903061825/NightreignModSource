"""Affinity variant names.

Every EquipParamWeapon row whose originEquipWep is a checked root (id != root) is a
variant the native affinity draw can hand out; the game shows its own WeaponName.
N01 (2.6.x) shipped 45 glove variants without names, so they appeared nameless.
A missing name on a row the base lacks is the port's: FAIL. Base rows only WARN.
"""


def check(pk, rep, cand, base, objects, msg_dir):
    roots = {i for p, i in objects if p == "EquipParamWeapon"}
    if not roots:
        return
    origin = {r["id"]: r["cells"]["originEquipWep"] for r in cand.column("EquipParamWeapon", ["originEquipWep"])}
    variants = sorted(i for i, o in origin.items() if o in roots and i != o)
    if not variants:
        return
    base.fetch({"EquipParamWeapon": set(variants)})
    names = pk.text_lookup(msg_dir, "EquipParamWeapon", sorted(roots) + variants)
    for i in variants:
        root = origin[i]
        name = names.get(i, {}).get("WeaponName")
        root_name = names.get(root, {}).get("WeaponName")
        if not name:
            new = base.get("EquipParamWeapon", i) is None
            rep.add("FAIL" if new else "WARN", "affinity-name", f"EquipParamWeapon:{i}",
                    f"质变行（根 {root}{'「' + root_name + '」' if root_name else ''}，偏移 {i - root}）缺少 WeaponName，"
                    "抽到时显示无名；按「前缀+根名」补 WeaponName 与 WeaponName_dlc01")
        elif root_name and root_name not in name:
            rep.add("WARN", "affinity-name", f"EquipParamWeapon:{i}",
                    f"质变名「{name}」不含根名「{root_name}」")

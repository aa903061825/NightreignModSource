"""Bound NR-owned field provenance for cross-game numeric ID collisions."""
import hashlib
from pathlib import Path


def verify_native_fields(pk, candidate, base, source, idmap, report):
    authority = idmap.get("nativeFieldAuthority")
    if not authority:
        return set()
    if authority.get("schema") != "EldenNR.PortKit.NativeFieldAuthority.v1" or authority.get("baseSha256") != hashlib.sha256(Path(base.path).read_bytes()).hexdigest():
        report.add("FAIL", "native-field-authority", "-", "NR 字段来源的基底哈希／结构失效")
        return set()
    fwd, _, _ = pk.load_idmap_data(idmap)
    verified = set()
    for record in authority.get("records", []):
        if record.get("kind") not in ("native-ailment-seed", "native-column"):
            report.add("FAIL", "native-field-authority", "-", "未知 NR 字段来源证明类型")
            continue
        table, target, src_id, donor = record["table"], int(record["targetId"]), int(record["sourceId"]), int(record["donorRowId"])
        owner = f"{table}:{target}"
        base.fetch({table: {donor}});candidate.fetch({table: {target}});source.fetch({table: {src_id}})
        b, c, s = base.get(table, donor), candidate.get(table, target), source.get(table, src_id)
        if not b or not c or not s or fwd.get((table, src_id)) != target:
            report.add("FAIL", "native-field-authority", owner, "NR 字段来源缺少准确行／映射")
            continue
        bc, cc, sc = b["cells"], c["cells"], s["cells"]
        clone = record.get("kind") == "native-ailment-seed"
        if clone and (table != "SpEffectParam" or set(bc) != set(cc) or any(cc[f] != v for f, v in bc.items() if f not in pk.RULES["ailmentFields"])):
            report.add("FAIL", "native-field-authority", owner, "异常量表复制不等于完整 NR 种子，额外字段不能豁免")
            continue
        for field in record.get("fields", []):
            if field not in bc or cc.get(field) != bc[field] or (not clone and field in sc):
                report.add("FAIL", "native-field-authority", owner+"."+field, "字段不是准确 NR 独有列／完整种子原生引用")
                continue
            verified.add((table, target, field))
    return verified

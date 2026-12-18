"""ERR custom SpEffect stateInfo values that NR uses for native states.

ERR gives its ailment aftermath rows private stateInfo values (155 post-madness = 609, 64 = 600, 66 = 607 ...).
ER defines none of them, so in ERR they are labels. NR uses the same numbers for engine states: a copied
ERR 155 put "Cursed Sword Active" (609) on players after self-madness from 魔物的符文/封镇/有序混乱, and the
player stopped charging the Ultimate Art gauge and took no Night's Tide damage. 22 rows from six port batches
carried such values.

state-type-collision  A new or changed SpEffectParam row in the closure has one of these values.
                      FAIL when the mapped source row has the same value (copied unchanged from ERR);
                      WARN otherwise (could be a deliberate NR native state, e.g. Concealing Aromatic -> 600).
Value set = stateInfo used by both installed NR and ERR rows, used by no ER 1.16 row; names from Smithbox NR
SP_EFFECT_TYPE. 
"""

NR_NATIVE_STATES = {
    283: 'Tears of Denial Trigger', 600: 'Apply Concealment', 601: 'Restage', 602: 'Unknown: SpEffect 103100',
    603: 'Spectral Hawk?', 604: 'Infinite Skill Usage', 605: 'Infinite Ultimate Art Usage', 606: 'Deflecting',
    607: 'Sixth Sense', 608: 'Soulblood Song', 609: 'Cursed Sword Active', 610: 'Temporary Poise Window',
    611: 'Temporary Poise Window', 612: 'Temporary Poise Window', 619: 'Change HeroStatus',
    620: 'Near Death Hit FX Change', 621: 'Set Force Target', 622: 'Is Forced Target',
    623: 'On Faurtis Stone Form Effect', 624: 'Is Hero/Player Character', 625: 'Flask of Crimson Tears',
    626: 'Damaged by Healing Incantations (Boss)', 627: 'Disable Near Death Timer', 628: 'Related to Revenant',
    629: 'Related to Damage Immunity', 630: 'Infinite Consumable Usage', 631: "Night's Tide",
    632: 'Unknown: SpEffect 61110', 633: 'Related to Scholar', 2001: 'HP Recovery from Successful Guarding',
    2002: 'FP Recovery from Successful Guarding', 2010: 'Apply when guarding', 2011: 'Art Gauge from Critical',
    2012: 'Attack Boost on grease use', 2013: 'Items confer effect to all nearby allies',
    2014: 'Items confer effect to all nearby allies', 2015: 'Gradual Restoration by Flask',
    2016: 'Wylder: Art activation spreads fire in area', 2017: 'Chance to Revive from Near Death',
    2018: 'Duchess: Dagger chain attack reprises event upon nearby enemies',
    2019: 'Executor: While Character Skill is active, unlocking use of cursed sword restores HP',
    2020: 'Revenant: Strengthens family and allies when Ultimate Art is activated',
    2025: 'Ironeye: Regular Charged Ultimate',
    2026: 'Raider: Damage taken while using Character Skill improves attack power and stamina',
    2099: 'Unknown: SpEffect 540160', 2225: 'Madness in Vicinity for Libra', 2227: 'Hero: Undertaker',
    2288: 'Libra: Power of a Demon', 2290: 'Unknown', 2291: 'Unknown', 2292: 'Unknown', 2293: 'Unknown',
    2294: 'Unknown', 2295: 'Unknown', 2296: 'Unknown', 2297: 'Unknown', 2299: 'Unknown',
    2301: 'Enable Gaping Dragon Max HP Reduction', 2302: 'Unknown: SpEFfect 46555',
    2303: 'Unknown: SpEffect 46430', 2345: 'Maris: Sleep Damage Level 1', 2346: 'Maris: Sleep Damage Level 2',
    2347: 'Maris: Sleep Damage Level 3', 2349: 'Caligo: Unknown', 2350: 'Unknown: SpEffect 47176',
    2351: 'Unknown: SpEffect 47108', 2357: 'Unknown: SpEffect 49159', 2360: 'Unknown: SpEffect 49123',
    2361: 'Unknown: SpEffects 49740/49746', 2370: 'Unknown: SpEffect 45872', 2371: 'Unknown: SpEffect 49166',
    2398: 'Libra Condemned Golden Buff',
}


def check(candidate, source, rev, report, changed):
    rows = sorted(i for p, i in changed if p == "SpEffectParam")
    if not rows:
        return
    candidate.fetch({"SpEffectParam": set(rows)})
    hits = []
    for rid in rows:
        row = candidate.get("SpEffectParam", rid)
        value = row["cells"].get("stateInfo") if row else None
        if value in NR_NATIVE_STATES:
            hits.append((rid, value, rev.get(("SpEffectParam", rid))))
    if source is not None:
        source.fetch({"SpEffectParam": {s for _, _, s in hits if s is not None}})
    for rid, value, sid in hits:
        src = source.get("SpEffectParam", sid) if source is not None and sid is not None else None
        copied = src is not None and src["cells"].get("stateInfo") == value
        tail = f"，源 SpEffectParam:{sid} 也是 {value}，是原样带过来的" if copied else ""
        report.add("FAIL" if copied else "WARN", "state-type-collision", f"SpEffectParam:{rid}.stateInfo",
                   f"stateInfo {value} 在 NR 是原生状态「{NR_NATIVE_STATES[value]}」{tail}；"
                   "ERR 自定状态号要改 0（数值效果不变），确实要用 NR 原生状态时可忽略", value=value, source=sid)

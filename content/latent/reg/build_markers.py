"""Build metadata/marker-definitions.json matching exact physical SpEffectParam cells and MarkerBuildGate rules."""
import json
from pathlib import Path

TASK = Path(__file__).resolve().parents[1]
(TASK / "metadata").mkdir(exist_ok=True)
OUT = TASK / "metadata" / "marker-definitions.json"
OUT.parent.mkdir(parents=True, exist_ok=True)

markers = [
    {
        "semanticKey": "recluse-latent.card.blood-star-oath",
        "id": 8972240,
        "purpose": "血星的盟誓（可叠加金色潜在能力）局内已选状态",
        "role": "marker",
        "overrides": {"iconId": 32019, "saveCategory": 10, "effectTargetFriend": 1, "spEffectTextId_1": 8972240},
        "producer": "ItemTableParam / TrainingGround; read by NightreignRoguelikeCore and c0000.hks",
        "lifecycle": "SYNCED; persistent run latent ability",
    },
    {
        "semanticKey": "recluse-latent.card.carian-oath",
        "id": 8972241,
        "purpose": "卡利亚的盟誓（紫色潜在能力）局内已选状态",
        "role": "marker",
        "overrides": {"iconId": 32013, "spCategory": 20, "saveCategory": 10, "effectTargetFriend": 1, "spEffectTextId_1": 8972241},
        "producer": "ItemTableParam / TrainingGround; read by NightreignRoguelikeCore, NightreignGameplayFixes and c0000.hks",
        "lifecycle": "SYNCED; persistent run latent ability",
    },
    {
        "semanticKey": "recluse-latent.card.all-knowing-oath",
        "id": 8972242,
        "purpose": "百智的盟誓（金色潜在能力）局内已选状态",
        "role": "marker",
        "overrides": {"iconId": 32019, "spCategory": 20, "saveCategory": 10, "effectTargetFriend": 1, "spEffectTextId_1": 8972242},
        "producer": "ItemTableParam / TrainingGround; read by NightreignRoguelikeCore and c0000.hks",
        "lifecycle": "SYNCED; persistent run latent ability",
    },
    {
        "semanticKey": "recluse-latent.card.element-overload",
        "id": 8972243,
        "purpose": "【隐士】元素超载（隐士专属金色潜在能力）局内已选状态",
        "role": "marker",
        "overrides": {"iconId": 32019, "spCategory": 20, "saveCategory": 10, "effectTargetFriend": 1, "spEffectTextId_1": 8972243},
        "producer": "ItemTableParam / TrainingGround; read by NightreignRoguelikeCore",
        "lifecycle": "SYNCED; persistent run latent ability",
    },
    # 8972244 【隐士】强化混合魔法 is no marker : the card row itself carries x1.2 tag-122 damage (like native
    # 8972033), and MarkerBuildGate only takes neutral rows. GF still reads it with HasEffect.
    {
        "semanticKey": "recluse-latent.card.witch-path-quest",
        "id": 8972245,
        "purpose": "【隐士】任务：魔女之路（隐士专属紫色潜在能力）局内已选状态",
        "role": "marker",
        "overrides": {"iconId": 32031, "spCategory": 20, "saveCategory": 10, "effectTargetFriend": 1, "spEffectTextId_1": 8972245},
        "producer": "ItemTableParam / TrainingGround; read by NightreignRoguelikeCore",
        "lifecycle": "SYNCED; persistent run latent ability",
    },
    {
        "semanticKey": "recluse-latent.affix.uninterruptible-cast",
        "id": 8885300,
        "purpose": "咏唱魔法、祷告时，不会被打断（手杖与圣印记专属词条激活状态）",
        "role": "marker",
        "overrides": {"spCategory": 20, "effectTargetFriend": 1},
        "producer": "AttachEffectParam 8885300 (isPersistentEffect=0); read by c0000.hks",
        "lifecycle": "SYNCED; active while the rolled staff or sacred seal is in hand",
        "reuseException": {
            "mechanism": "weapon.held.effect",
            "reason": "8885300 IS the AttachEffectParam passiveSpEffectId_1 for this new weapon affix; it reuses native AttachEffectParam isPersistentEffect=0 rather than adding a polling loop",
            "evidence": "reg/build_reg.py AttachEffectParam 8885300 (isPersistentEffect=0, passiveSpEffectId_1=8885300) in Staff/Seal AttachEffectTableParam pools",
        },
    },
    {
        "semanticKey": "recluse-latent.blood-star.window",
        "id": 8973200,
        "purpose": "血星的盟誓 绝招后 20 秒激活窗口",
        "role": "marker",
        "overrides": {"iconId": 20504, "effectEndurance": 20.0, "effectTargetFriend": 1},
        "producer": "c0000.hks NRRecluseLatentOnUltimate",
        "lifecycle": "SYNCED; 20s duration after Ultimate Art",
    },
]

markers.append({
    "semanticKey": "recluse-latent.blood-star.swing-marker",
    "id": 8973265,
    "purpose": "血星的盟誓 挥刀标记：没有原版效果 31 的攻击动作在每个攻击判定开头挂 0.1 秒，HKS 看它的上升沿唤出血星",
    "role": "marker",
    "overrides": {"effectEndurance": 0.1, "effectTargetFriend": 1, "effectTargetEnemy": 1,
                  "effectTargetOpposeTarget": 1, "effectTargetFriendlyTarget": 1},
    "producer": "c0000.anibnd TAE Type66 events (tae/build_tae.py mark_targets, 10999 events in 205 members); read by c0000.hks NRRecluseLatentUpdate",
    "lifecycle": "LOCAL per character; 3-frame TAE event + 0.1s endurance at every attack window, no HKS add/clear",
})

hand_defs = [
    ("right-staff", 8973260, "本机右手装备手杖（wepType 57）状态"),
    ("left-staff",  8973261, "本机左手装备手杖（wepType 57）状态"),
    ("right-seal",  8973262, "本机右手装备圣印记（wepType 61）状态"),
    ("left-seal",   8973263, "本机左手装备圣印记（wepType 61）状态"),
]
for slug, sid, purpose in hand_defs:
    markers.append({
        "semanticKey": f"recluse-latent.hand.{slug}",
        "id": sid,
        "purpose": purpose,
        "role": "marker",
        "overrides": {"effectTargetFriend": 1, "isDisableNetSync": 1},
        "producer": "NightreignRoguelikeCore RecluseLatent; read by c0000.hks",
        "lifecycle": "LOCAL; synced with active hand catalyst wepType while 8972241 or 8972242 is active",
        "reuseException": {
            "mechanism": "weapon.held.effect",
            "reason": "Must classify arbitrary vanilla and ERR staves (wepType 57) vs sacred seals (wepType 61) by left/right hand for c0000.hks without patching every EquipParamWeapon row",
            "evidence": "native/core-src/source/RecluseLatent.h ActiveHandWeaponType -> EquipParamWeapon +0x1A6",
        },
    })

for tier in range(1, 6):
    markers.append({
        "semanticKey": f"recluse-latent.blood-star.stack-{tier}",
        "id": 8973270 + tier,
        "purpose": f"血星的盟誓 叠加层数状态（第 {tier} 层，决定单次唤出 {tier} 颗血星）",
        "role": "marker",
        "overrides": {"effectTargetFriend": 1},
        "producer": "NightreignRoguelikeCore RecluseLatent; read by c0000.hks",
        "lifecycle": "SYNCED; synced to active copy count of 8972240 (1..5)",
    })

doc = {
    "schema": "EldenNR.MarkerDeclarations.v1",
    "markers": markers,
}
OUT.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
print(f"Wrote {OUT} ({len(markers)} markers)")

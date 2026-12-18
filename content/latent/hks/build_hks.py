"""Build overlay/action/script/c0000.hks with Recluse Latent Abilities combat hooks + compile & ID checks."""
import json, os, re, subprocess, sys
from pathlib import Path

TASK = Path(__file__).resolve().parents[1]
BASE_HKS = Path(os.environ.get("RL_BASE_HKS", TASK / "base/action/script/c0000.hks"))
OUT_HKS = Path(os.environ.get("RL_OUT_ROOT", TASK / "overlay")) / "action" / "script" / "c0000.hks"
HKS_WORK = TASK / "hks"
HKS_WORK.mkdir(parents=True, exist_ok=True)
OUT_HKS.parent.mkdir(parents=True, exist_ok=True)

src = BASE_HKS.read_text("utf-8")

# 1. Hook RogueV60Update()
anchor1 = "NRBlackKnifeOathUpdate()   --  黑刀的盟誓"
assert src.count(anchor1) == 1, f"Expected 1 occurrence of anchor1, got {src.count(anchor1)}"
src = src.replace(anchor1, anchor1 + "\nNRRecluseLatentUpdate()    --  隐士衍生潜在能力", 1)

# 2. Hook RoguelikeGoldAbilityOnUltimateRequest()
anchor2 = "    RelicOnUltimateRequest()   -- EldenNR 遗物大改 v15：任何英雄放绝招"
assert src.count(anchor2) == 1, f"Expected 1 occurrence of anchor2, got {src.count(anchor2)}"
src = src.replace(anchor2, anchor2 + "\n    if NRRecluseLatentOnUltimate ~= nil then NRRecluseLatentOnUltimate() end", 1)

# 3. Hook ExecMagic() right after real launch dispatch (line 9539)
anchor3 = """    elseif magic_hand == HAND_RIGHT then
        ExecEventHalfBlend(Event_MagicLaunchRight, blend_type)
    else
        ExecEventHalfBlend(Event_MagicLaunchLeft, blend_type)
    end
    act(SetIsMagicInUse, TRUE)"""
# Support CRLF or LF
src_norm = src.replace("\r\n", "\n")
assert src_norm.count(anchor3) == 1, f"Expected 1 occurrence of anchor3, got {src_norm.count(anchor3)}"
src_norm = src_norm.replace(
    anchor3,
    anchor3 + "\n    if NRRecluseLatentOnCast ~= nil then NRRecluseLatentOnCast(wep_hand) end",
    1,
)

# 4. No RogueV23ArrowState hook any more: its swing check is native SpEffect 31, which 78 of 192 weapon movesets
#    (ER ports such as Rellana's Twin Blades a60) never add. NRRecluseLatentUpdate reads 31 OR the TAE marker 8973265.


#     needs 10 FP to arm and spends 10 FP (native HKS FP-consume row 9160010) when the attack fires.
#     The class damage scale SpEffects (2.9 s, kept from overlapping by the old 3 s cooldown) are cleared before the new one.
WM = [
    ("""    if env(GetSpEffectID, 8972160) ~= TRUE or env(GetSpEffectID, 8972162) == TRUE then return end""",
     """    if env(GetSpEffectID, 8972160) ~= TRUE or env(GetFP) < 10 then return end   -- 10 FP, no cooldown"""),
    ("""    act(AddSpEffect, 8972161)
    act(AddSpEffect, 8972162)
    act(AddSpEffect, 8972163)""",
     """    act(AddSpEffect, 8972161)
    act(AddSpEffect, 9160010)   -- spend 10 FP (was the 3 s cooldown 8972162)
    act(AddSpEffect, 8972163)"""),
    ("""    if cat ~= nil and scales[cat] ~= nil then
        act(AddSpEffect, scales[cat])""",
     """    for _, sid in ipairs({8972165, 8972166, 8972167, 8972168, 8972169, 8972171, 8972172, 8972173, 8972174, 8972175, 8972176}) do
        act(ClearSpEffect, sid)   -- no cooldown, so a quick second switch must not stack two class scales
    end
    if cat ~= nil and scales[cat] ~= nil then
        act(AddSpEffect, scales[cat])"""),
]
for a, b in WM:
    assert src_norm.count(a) == 1, f"weapon master anchor: {src_norm.count(a)} x {a[:60]!r}"
    src_norm = src_norm.replace(a, b, 1)

# 5. Append Recluse Latent Abilities module cleanly at the end of c0000.hks
mod_path = HKS_WORK / "recluse_latent_module.lua"
MODULE = mod_path.read_text(encoding="utf-8")

final_txt = src_norm + "\n" + MODULE.lstrip("\n")
OUT_HKS.write_text(final_txt, encoding="utf-8", newline="\r\n")

# Syntax check with luac50 (or lua50) AND our module standalone check
# Note: c0000.hks uses Lua 5.1 syntax (`#t`, `...`), so check standalone module + verify with Python / HKS adapter if available


# Check all integer IDs in our module are float32-exact (< 16777216) and present in regulation.bin operations.json
ops = json.loads((Path(os.environ.get("RL_REG_WORK", TASK / "reg")) / "operations.json").read_text("utf-8"))["operations"]
sp_ids = {o["targetRowId"] for o in ops if o["targetParam"] == "SpEffectParam"}
used_ids = {int(m) for m in re.findall(r"(?:GetSpEffectID|AddSpEffect|ClearSpEffect)\s*,\s*(\d+)", MODULE)}
NATIVE_SP = {31}   # native counter-frame swing marker, read only
missing = sorted(used_ids - sp_ids - NATIVE_SP)
over_f32 = sorted(x for x in used_ids if x >= 16777216)
assert not missing, f"Missing SpEffect IDs in regulation: {missing}"
assert not over_f32, f"Float32-unsafe IDs in HKS: {over_f32}"

# Compile module with luac50 (since our module uses only 5.0/5.1-compatible syntax!)
luac = Path(__file__).resolve().parents[3] / "tools/EldenNR-LuaAI/bin/luac50.exe"
r = subprocess.run([str(luac), "-p", str(mod_path)], capture_output=True, text=True)
print(f"luac50 module parse: rc={r.returncode} stderr={r.stderr.strip()}")
assert r.returncode == 0, r.stderr

print(f"HKS_BUILD_PASS|lines={len(final_txt.splitlines())}|sp_ids_verified={len(used_ids)}|out={OUT_HKS}")

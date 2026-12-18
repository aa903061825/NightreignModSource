import re
import sys
from pathlib import Path

P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent
sys.path.insert(0, str(P / "tools/EldenNR-PortKit"))
sys.path.insert(0, str(P / "tools/EldenNR-PortKit/weaponport"))
sys.path.insert(0, str(P / "tools/HksSemanticAdapter"))

import SourceFunctionPatch as sf
from core import Batch, save, sha

from local_batch import LocalBatch
b = LocalBatch(W)
R = W / "runtime"
base_hks_path = b.effective("action/script/c0000.hks")
base_hks_text = base_hks_path.read_text("utf-8-sig")
_, decls = sf.parse(base_hks_text)

top_list = [d for d in decls if d["parentFunctionId"] is None]
counts = {}
for d in top_list:
    counts[d["name"]] = counts.get(d["name"], 0) + 1

req_fns = (
    "ERRBatchPrivateGroup",
    "Selected20CanonicalMotion",
    "ERRBatchSetRoute",
    "GetMagicPutOppositeWeapon",
    "ExecEventHalfBlend",
    "HalfBlendLowerCommonFunction",
)
for fn in req_fns:
    if counts.get(fn, 0) != 1:
        raise SystemExit(f"Expected exactly 1 top-level {fn}, got {counts.get(fn, 0)}")

top_decls = {d["name"]: base_hks_text[d["start"]:d["end"]] for d in top_list}

# 1. ERRBatchPrivateGroup
before_pgrp = top_decls["ERRBatchPrivateGroup"]
after_pgrp = before_pgrp.replace(
    "function ERRBatchPrivateGroup(magic_type)\n",
    "function ERRBatchPrivateGroup(magic_type)\n"
    "    if magic_type == 240 then return 192 end\n"
    "    if magic_type == 241 then return 199 end\n"
    "    if magic_type == 242 then return 11 end\n"
    "    if magic_type == 243 then return 18 end\n"
    "    if magic_type == 244 then return 19 end\n"
    "    if magic_type == 245 then return 74 end\n",
    1,
)
assert after_pgrp != before_pgrp

# 2. Selected20CanonicalMotion
before_canon = top_decls["Selected20CanonicalMotion"]
after_canon = before_canon.replace(
    "function Selected20CanonicalMotion(magic_type)\n",
    "function Selected20CanonicalMotion(magic_type)\n"
    "    if magic_type == 240 then return 120 end\n"
    "    if magic_type == 241 then return 11 end\n"
    "    if magic_type == 242 then return 13 end\n"
    "    if magic_type == 243 then return 127 end\n"
    "    if magic_type == 244 then return 128 end\n"
    "    if magic_type == 245 then return 34 end\n",
    1,
)
assert after_canon != before_canon

# 3. ERRBatchSetRoute
before_route = top_decls["ERRBatchSetRoute"]
spells7_route_block = """    local spells7_route = 0
    if g_MagicIndex == 240 then
        spells7_route = 1
    elseif g_MagicIndex == 241 then
        spells7_route = 2
    elseif g_MagicIndex == 242 then
        spells7_route = 3
    elseif g_MagicIndex == 243 then
        spells7_route = 4
        local speed = GetVariable("MoveSpeedLevel")
        if speed ~= nil and speed >= 0.1 then
            if (GetVariable("IsLockon") ~= true and env(IsPrecisionShoot) == FALSE and (NRFC_COM or env(IsCOMPlayer)) == FALSE) or env(GetSpEffectID, 100002) == TRUE then
                spells7_route = 7
            else
                local ang = GetVariable("MoveAngle") or 0
                local rf = GetVariable("RollingAngleThresholdRightFrontTest") or 45
                local lf = GetVariable("RollingAngleThresholdLeftFrontTest") or -45
                local rb = GetVariable("RollingAngleThresholdRightBackTest") or 135
                local lb = GetVariable("RollingAngleThresholdLeftBackTest") or -135
                if ang <= rf and ang >= lf then
                    spells7_route = 7
                elseif ang > rf and ang < rb then
                    spells7_route = 10
                elseif ang < lf and ang > lb then
                    spells7_route = 9
                else
                    spells7_route = 8
                end
            end
        end
    elseif g_MagicIndex == 244 then
        spells7_route = 5
    elseif g_MagicIndex == 245 then
        spells7_route = 6
    end
    SetVariable("IndexMagicType", spells7_route)
end"""
after_route = re.sub(r"\bend\s*$", spells7_route_block, before_route)
assert after_route != before_route

# 4. GetMagicPutOppositeWeapon
before_opp = top_decls["GetMagicPutOppositeWeapon"]
assert "tableIndex >= 216 and tableIndex <= 218" in before_opp
after_opp = before_opp.replace(
    "tableIndex >= 216 and tableIndex <= 218",
    "(tableIndex >= 216 and tableIndex <= 218) or (tableIndex >= 240 and tableIndex <= 245)",
    1,
)
assert after_opp != before_opp

# 5. ExecEventHalfBlend: force ALLBODY + unlocked/locked 360-degree stick facing for Miriam's Vanishing (g_MagicIndex == 243)
before_ehb = top_decls["ExecEventHalfBlend"]
miriam_ehb_hook = """ERRBatchSetRoute()
    if g_MagicIndex == 243 and event_table ~= nil and (event_table[1] == "W_MagicFireRight" or event_table[1] == "W_MagicFireLeft") then
        blend_type = ALLBODY
        SetVariable("LocomotionState", 0)
        local mv_speed = GetVariable("MoveSpeedLevel")
        if mv_speed ~= nil and mv_speed >= 0.1 then
            if (GetVariable("IsLockon") ~= true and env(IsPrecisionShoot) == FALSE and (NRFC_COM or env(IsCOMPlayer)) == FALSE) or env(GetSpEffectID, 100002) == TRUE then
                local stick_turn = GetVariable("TurnAngle") or 0
                act(FaceDirection, stick_turn)
            else
                local mv_ang = GetVariable("MoveAngle") or 0
                local rf = GetVariable("RollingAngleThresholdRightFrontTest") or 45
                local lf = GetVariable("RollingAngleThresholdLeftFrontTest") or -45
                local rb = GetVariable("RollingAngleThresholdRightBackTest") or 135
                local lb = GetVariable("RollingAngleThresholdLeftBackTest") or -135
                local target_ang = mv_ang
                if mv_ang <= rf and mv_ang >= lf then
                    target_ang = mv_ang
                elseif mv_ang > rf and mv_ang < rb then
                    target_ang = mv_ang - 90
                elseif mv_ang < lf and mv_ang > lb then
                    target_ang = mv_ang + 90
                else
                    target_ang = mv_ang - 180
                end
                if GetVariable("IsLockon") == true then
                    act(TurnToLockonTargetImmediately, target_ang)
                else
                    act(FaceDirection, target_ang)
                end
            end
        end
    end"""
assert "ERRBatchSetRoute()" in before_ehb
after_ehb = before_ehb.replace("ERRBatchSetRoute()", miriam_ehb_hook, 1)
assert after_ehb != before_ehb

# 6. HalfBlendLowerCommonFunction: prevent MoveStart from hijacking Lower_SM during Miriam's Vanishing before IsMoveCancelPossible
before_hbl = top_decls["HalfBlendLowerCommonFunction"]
miriam_hbl_guard = (
    "function HalfBlendLowerCommonFunction(event, lower_state, to_idle_on_cancel, disable_stealth_move)\n"
    "    if g_MagicIndex == 243 and event ~= nil and (event[1] == \"W_MagicFireRight\" or event[1] == \"W_MagicFireLeft\") and env(IsMoveCancelPossible) == FALSE then\n"
    "        return FALSE\n"
    "    end\n"
)
after_hbl = before_hbl.replace(
    "function HalfBlendLowerCommonFunction(event, lower_state, to_idle_on_cancel, disable_stealth_move)\n",
    miriam_hbl_guard,
    1,
)
assert after_hbl != before_hbl

hks_functions_spec = dict(functions=[
    dict(name="ERRBatchPrivateGroup", before=before_pgrp, after=after_pgrp),
    dict(name="Selected20CanonicalMotion", before=before_canon, after=after_canon),
    dict(name="ERRBatchSetRoute", before=before_route, after=after_route),
    dict(name="GetMagicPutOppositeWeapon", before=before_opp, after=after_opp),
    dict(name="ExecEventHalfBlend", before=before_ehb, after=after_ehb),
    dict(name="HalfBlendLowerCommonFunction", before=before_hbl, after=after_hbl),
])
save(R / "hks-functions-spec.json", hks_functions_spec)

cand_hks_preview = base_hks_text
for fn_item in hks_functions_spec["functions"]:
    assert cand_hks_preview.count(fn_item["before"]) == 1
    cand_hks_preview = cand_hks_preview.replace(fn_item["before"], fn_item["after"], 1)
cand_hks_preview_path = R / "candidate-preview.hks"
cand_hks_preview_path.write_text(cand_hks_preview, encoding="utf-8")

b.run([
    "py", "-3", "-X", "utf8", P / "tools/EldenNR-PortKit/portkit.py", "check-hks",
    "--source", cand_hks_preview_path,
    "--base", base_hks_path,
    "--out", R / "check-hks-preview.json",
], "runtime/check-hks-preview-v2")
print("check-hks v2 preview PASS!")

# Build SourceDispatchAudit harness covering all 6 modified HKS functions!
harness_lua = """TRUE = 1
FALSE = 0
ALLBODY = 0
LOWER = 1
UPPER = 2
LOWER_IDLE = 0
LOWER_MOVE = 1
LOWER_TURN = 2
LOWER_END_TURN = 3
HAND_RIGHT = 0
HAND_LEFT = 1
HAND_RIGHT_BOTH = 2
HAND_LEFT_BOTH = 3
IsPrecisionShoot = 101
IsCOMPlayer = 102
GetSpEffectID = 103
GetEquipWeaponSpecialCategoryNumber = 104
IsMoveCancelPossible = 105
FaceDirection = 2029
TurnToLockonTargetImmediately = 2030
Event_Move = {"W_Move"}
Event_Stealth_Move = {"W_Stealth_Move"}
Event_MagicFireRight = {"W_MagicFireRight"}
Event_MagicFireLeft = {"W_MagicFireLeft"}
Event_MagicLaunchRight = {"W_MagicLaunchRight"}
NRFC_WSP = {}
NRFC_COM = FALSE
c_IsStealth = FALSE
Selected20SourceMotion = {}
MagicPutOppositeWeapon = {
    [11] = {FALSE, FALSE, TRUE},
    [13] = {TRUE, TRUE, TRUE},
    [34] = {TRUE, TRUE, TRUE},
    [120] = {TRUE, TRUE, TRUE},
    [127] = {TRUE, TRUE, TRUE},
    [128] = {TRUE, TRUE, TRUE},
}

local vars = {}
local env_state = {}
local fired_events = {}
local last_act = nil

function GetVariable(k) return vars[k] end
function SetVariable(k, v) vars[k] = v end
function NRColossalSemanticSpecial(x) return x end
function ExecEvent(e) table.insert(fired_events, e) end
function ExecEvents(a, b) table.insert(fired_events, a); table.insert(fired_events, b) end
function act(k, a) last_act = tostring(k) .. ":" .. tostring(a) end
function MoveStart(bt, ev, gh) return TRUE end
function ExecStopHalfBlend(ev, ti) return FALSE end
function env(k, a)
    if k == GetSpEffectID then return env_state["sp_" .. tostring(a)] or FALSE end
    if k == GetEquipWeaponSpecialCategoryNumber then return env_state["wsp_" .. tostring(a)] or 0 end
    return env_state[k] or FALSE
end

local rows = {}
local function add_case(id, actual, expected)
    table.insert(rows, id .. "\\t" .. tostring(actual) .. "\\t" .. tostring(expected))
end

-- 1. ERRBatchPrivateGroup
add_case("pgrp-216", ERRBatchPrivateGroup(216), 398)
add_case("pgrp-205", ERRBatchPrivateGroup(205), 689)
add_case("pgrp-240", ERRBatchPrivateGroup(240), 192)
add_case("pgrp-241", ERRBatchPrivateGroup(241), 199)
add_case("pgrp-242", ERRBatchPrivateGroup(242), 11)
add_case("pgrp-243", ERRBatchPrivateGroup(243), 18)
add_case("pgrp-244", ERRBatchPrivateGroup(244), 19)
add_case("pgrp-245", ERRBatchPrivateGroup(245), 74)

-- 2. Selected20CanonicalMotion
add_case("canon-216", Selected20CanonicalMotion(216), 140)
add_case("canon-240", Selected20CanonicalMotion(240), 120)
add_case("canon-241", Selected20CanonicalMotion(241), 11)
add_case("canon-242", Selected20CanonicalMotion(242), 13)
add_case("canon-243", Selected20CanonicalMotion(243), 127)
add_case("canon-244", Selected20CanonicalMotion(244), 128)
add_case("canon-245", Selected20CanonicalMotion(245), 34)

-- 3. ERRBatchSetRoute
vars = {MoveSpeedLevel = 0}
g_MagicIndex = 240; ERRBatchSetRoute(); add_case("route-240", vars["IndexMagicType"], 1)
g_MagicIndex = 241; ERRBatchSetRoute(); add_case("route-241", vars["IndexMagicType"], 2)
g_MagicIndex = 242; ERRBatchSetRoute(); add_case("route-242", vars["IndexMagicType"], 3)
g_MagicIndex = 244; ERRBatchSetRoute(); add_case("route-244", vars["IndexMagicType"], 5)
g_MagicIndex = 245; ERRBatchSetRoute(); add_case("route-245", vars["IndexMagicType"], 6)

g_MagicIndex = 243
vars = {MoveSpeedLevel = 0.0, IsLockon = false}; ERRBatchSetRoute(); add_case("route-243-neutral", vars["IndexMagicType"], 4)
vars = {MoveSpeedLevel = 0.8, TurnAngle = 120, MoveAngle = 0, IsLockon = false}; ERRBatchSetRoute(); add_case("route-243-unlocked-front", vars["IndexMagicType"], 7)
vars = {MoveSpeedLevel = 0.8, MoveAngle = 0, IsLockon = true}; ERRBatchSetRoute(); add_case("route-243-lock-front", vars["IndexMagicType"], 7)
vars = {MoveSpeedLevel = 0.8, MoveAngle = 90, IsLockon = true}; ERRBatchSetRoute(); add_case("route-243-lock-right", vars["IndexMagicType"], 10)
vars = {MoveSpeedLevel = 0.8, MoveAngle = -90, IsLockon = true}; ERRBatchSetRoute(); add_case("route-243-lock-left", vars["IndexMagicType"], 9)
vars = {MoveSpeedLevel = 0.8, MoveAngle = 170, IsLockon = true}; ERRBatchSetRoute(); add_case("route-243-lock-back", vars["IndexMagicType"], 8)

-- 4. GetMagicPutOppositeWeapon
c_Style = HAND_RIGHT; g_Magichand = HAND_LEFT
g_MagicIndex = 241; add_case("opp-241-enchant", GetMagicPutOppositeWeapon(), FALSE)
g_MagicIndex = 240; add_case("opp-240-gravity", GetMagicPutOppositeWeapon(), TRUE)

-- 5. ExecEventHalfBlend: Miriam's Vanishing forces ALLBODY + facing even when called with UPPER!
fired_events = {}; last_act = "none"
g_MagicIndex = 243
vars = {MoveSpeedLevel = 0.9, TurnAngle = 135, MoveAngle = 0, IsLockon = false, LocomotionState = 1}
ExecEventHalfBlend(Event_MagicFireRight, UPPER)
add_case("ehb-243-unlocked-events", table.concat(fired_events, ","), "W_MagicFireRight,W_MagicFireRight_Upper")
add_case("ehb-243-unlocked-face", last_act, "2029:135")
add_case("ehb-243-loco-reset", vars["LocomotionState"], 0)

fired_events = {}; last_act = "none"
vars = {MoveSpeedLevel = 0.9, TurnAngle = 0, MoveAngle = 90, IsLockon = true, LocomotionState = 1}
ExecEventHalfBlend(Event_MagicFireLeft, UPPER)
add_case("ehb-243-lock-events", table.concat(fired_events, ","), "W_MagicFireLeft,W_MagicFireLeft_Upper")
add_case("ehb-243-lock-face", last_act, "2030:0")
add_case("ehb-243-lock-route", vars["IndexMagicType"], 10)

-- Non-Miriam spell preserves UPPER on MagicFire
fired_events = {}; last_act = "none"
g_MagicIndex = 240
vars = {MoveSpeedLevel = 0.9, IsLockon = false}
ExecEventHalfBlend(Event_MagicFireRight, UPPER)
add_case("ehb-240-keeps-upper", table.concat(fired_events, ","), "W_MagicFireRight_Upper")

-- 6. HalfBlendLowerCommonFunction: blocks premature MoveStart during Miriam MagicFire until IsMoveCancelPossible == TRUE
g_MagicIndex = 243
env_state[IsMoveCancelPossible] = FALSE
add_case("hbl-243-locked-before-cancel", HalfBlendLowerCommonFunction(Event_MagicFireRight, LOWER_IDLE, FALSE), FALSE)
env_state[IsMoveCancelPossible] = TRUE
add_case("hbl-243-released-on-cancel", HalfBlendLowerCommonFunction(Event_MagicFireRight, LOWER_IDLE, FALSE), TRUE)

return table.concat(rows, "\\n")
"""
harness_path = R / "dispatch-harness.lua"
harness_path.write_text(harness_lua, encoding="utf-8")

dispatch_profile = dict(
    schema="EldenNR.HksSourceDispatchAudit.v1",
    functions=[
        "ERRBatchPrivateGroup",
        "Selected20CanonicalMotion",
        "ERRBatchSetRoute",
        "GetMagicPutOppositeWeapon",
        "ExecEventHalfBlend",
        "HalfBlendLowerCommonFunction",
    ],
    literalTables=[],
    luaRuntime="LUPA_LUA51_V1",
    harness="dispatch-harness.lua",
    harnessSha256=sha(harness_path),
)
save(R / "hks-dispatch-profile.json", dispatch_profile)

b.run([
    "py", "-3", "-X", "utf8", P / "tools/HksSemanticAdapter/SourceDispatchAudit.py",
    "--source", cand_hks_preview_path,
    "--profile", R / "hks-dispatch-profile.json",
    "--report", R / "hks-dispatch-preview-report.json",
], "runtime/dispatch-audit-preview-v2")
print("SourceDispatchAudit v2 preview PASS!")

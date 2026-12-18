-- unit test for recluse_latent_module.lua under lua50.exe: blood star swing markers (31 / 8973265)
TRUE = 1
FALSE = 0
HAND_RIGHT = 0
HAND_LEFT = 1
IsCOMPlayer = 1
GetHP = 2
GetSpEffectID = 3
AddSpEffect = 10
ClearSpEffect = 11

local active = {}
local added = {}
local nowDt = 0.1
NRFC_COM = FALSE
NRFC_ROLE = 1

function GetDeltaTime() return nowDt end
function IsNodeActive(n) return FALSE end
function env(k, a)
    if k == IsCOMPlayer then return FALSE end
    if k == 9901 then return 1 end
    if k == GetHP then return 500 end
    if k == GetSpEffectID then return active[a] and TRUE or FALSE end
    return 0
end
function act(k, a)
    if k == AddSpEffect then table.insert(added, a); active[a] = true
    elseif k == ClearSpEffect then active[a] = nil end
end

dofile("recluse_latent_module.lua")

local function has(v) for i = 1, table.getn(added) do if added[i] == v then return true end end return false end
local function stars() return has(8973201) or has(8973202) or has(8973203) end
local function frame() added = {}; NRRecluseLatentUpdate() end

-- card held, window not open: a swing fires nothing
active = {[8972240] = true}
frame()
active[8973265] = true; frame()
assert(not stars(), "no stars outside the post-Ult window")
active[8973265] = nil; frame()

-- open the window (Ult), tier 1 = 2 stars (right 8973201 + left 8973204)
added = {}; NRRecluseLatentOnUltimate()
assert(has(8973200), "Ult opens 8973200")
nowDt = 1.0; frame(); nowDt = 0.1

-- ported moveset: TAE marker 8973265 rising edge fires once, holding it does not refire
active[8973265] = true; frame()
assert(has(8973201) and has(8973204), "marker swing fires 2 stars at tier 1")
nowDt = 1.0; frame(); nowDt = 0.1
assert(not stars(), "held marker does not refire")
active[8973265] = nil; frame()

-- native moveset: SpEffect 31 rising edge fires
nowDt = 1.0; frame(); nowDt = 0.1
active[31] = true; frame()
assert(has(8973201), "native 31 swing fires")
active[31] = nil; frame()

-- 0.6 s ICD: a new swing right after is blocked
active[31] = true; frame()
assert(not stars(), "ICD blocks a swing 0.1 s later")
active[31] = nil; frame()

-- both markers at once count as one swing
nowDt = 1.0; frame(); nowDt = 0.1
active[31] = true; active[8973265] = true; frame()
local n = 0
for i = 1, table.getn(added) do if added[i] == 8973201 then n = n + 1 end end
assert(n == 1, "31 + marker together = one salvo")

print("HKS_V9_UNIT_TEST_PASS")

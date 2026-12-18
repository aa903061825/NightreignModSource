
-- ============================================================================
-- Recluse-derived Latent Abilities & Catalyst Affix
--   8972240 血星的盟誓: post-Ult 20s (8973200), swings (SpEffect 31 / TAE marker 8973265) and casts emit 2..6 stars
--                        (right fan 8973201..8973203 + left fan 8973204, 8973205, 8973207)
--   8972241 卡利亚的盟誓: cast fallback enchant (8973210/8973213; GF overrides exact element);
--                        blade waves come from TAE events gated by StateInfo 2401 (8973264, held here)
--   8972242 百智的盟誓: staff cast after a seal cast -> glintblade phalanx (8973220);
--                        seal cast after a staff cast -> golden lightning (8973221)
--   8885300 咏唱魔法、祷告时，不会被打断: held-only Staff/Seal affix -> pure Endure poise (8885301) while casting
-- ============================================================================
function NRRecluseLatentState()
    if type(NR_RECLUSE_LATENT) ~= "table" then
        NR_RECLUSE_LATENT = {
            now = 0,
            bloodNext = 0,
            glintNext = 0,
            boltNext = 0,
            lastCast = nil,
            poiseRefresh = 0,
            poiseHeld = false,
            swingHeld = false,
        }
    end
    return NR_RECLUSE_LATENT
end

function NRRecluseLatentLocal()
    if (NRFC_COM or env(IsCOMPlayer)) == TRUE then return false end
    local role = NRFC_ROLE or env(9901)
    return role == 1
end

function NRRecluseLatentFireBloodStars()
    local s = NRRecluseLatentState()
    if s.now < s.bloodNext then return end
    if env(GetSpEffectID, 8972240) ~= TRUE or env(GetSpEffectID, 8973200) ~= TRUE then return end
    s.bloodNext = s.now + 0.60
    local tier = 1
    if env(GetSpEffectID, 8973275) == TRUE then tier = 5
    elseif env(GetSpEffectID, 8973274) == TRUE then tier = 4
    elseif env(GetSpEffectID, 8973273) == TRUE then tier = 3
    elseif env(GetSpEffectID, 8973272) == TRUE then tier = 2
    end
    -- tier 1..5 -> 2..6 stars: right fan floor((tier+2)/2) (8973201..8973203), left fan floor((tier+1)/2) (8973204, 8973205, 8973207)
    local right = math.floor((tier + 2) / 2)
    local left = math.floor((tier + 1) / 2)
    if right == 3 then act(AddSpEffect, 8973203)
    elseif right == 2 then act(AddSpEffect, 8973202)
    else act(AddSpEffect, 8973201)
    end
    if left == 3 then act(AddSpEffect, 8973207)
    elseif left == 2 then act(AddSpEffect, 8973205)
    else act(AddSpEffect, 8973204)
    end
end

function NRRecluseLatentOnUltimate()
    if not NRRecluseLatentLocal() then return end
    if env(GetHP) <= 0 then return end
    if env(GetSpEffectID, 8972240) == TRUE then
        act(AddSpEffect, 8973200)
    end
end

function NRRecluseLatentOnCast(wep_hand)
    if not NRRecluseLatentLocal() then return end
    if env(GetHP) <= 0 then return end
    local s = NRRecluseLatentState()
    local isRight = (wep_hand == HAND_RIGHT)
    local isStaff = (isRight and env(GetSpEffectID, 8973260) == TRUE) or ((not isRight) and env(GetSpEffectID, 8973261) == TRUE)
    local isSeal  = (isRight and env(GetSpEffectID, 8973262) == TRUE) or ((not isRight) and env(GetSpEffectID, 8973263) == TRUE)

    -- 8972240 血星的盟誓: spell cast during 15s post-Ult window
    if env(GetSpEffectID, 8972240) == TRUE and env(GetSpEffectID, 8973200) == TRUE then
        NRRecluseLatentFireBloodStars()
    end

    -- 8972241 卡利亚的盟誓: immediate fallback enchant on cast (GF upgrades to exact bullet element)
    if env(GetSpEffectID, 8972241) == TRUE then
        if isSeal and not isStaff then
            act(AddSpEffect, 8973213)
        else
            act(AddSpEffect, 8973210)
        end
    end

    -- 8972242 百智的盟誓: only when sorcery and incantation alternate
    if env(GetSpEffectID, 8972242) == TRUE then
        if isStaff and not isSeal then
            if s.lastCast == "I" and s.now >= s.glintNext then
                s.glintNext = s.now + 0.80
                act(AddSpEffect, 8973220)
            end
            s.lastCast = "S"
        elseif isSeal and not isStaff then
            if s.lastCast == "S" and s.now >= s.boltNext then
                s.boltNext = s.now + 1.00
                act(AddSpEffect, 8973221)
            end
            s.lastCast = "I"
        end
    else
        s.lastCast = nil
    end
end

function NRRecluseLatentUpdate()
    if not NRRecluseLatentLocal() then return end
    local s = NRRecluseLatentState()
    local dt = GetDeltaTime()
    if dt ~= dt or dt < 0 or dt > 1 then dt = 0 end
    s.now = s.now + dt

    local alive = env(GetHP) > 0
    -- 8972240 血星的盟誓: every swing during the post-Ult window. Swing = rising edge of native SpEffect 31 (counter
    -- frames, NR movesets) or 8973265 (TAE marker added at the Type1 windows of movesets without 31, e.g. Rellana's Twin Blades).
    local swing = alive and (env(GetSpEffectID, 31) == TRUE or env(GetSpEffectID, 8973265) == TRUE)
    if swing and not s.swingHeld
        and env(GetSpEffectID, 8972240) == TRUE and env(GetSpEffectID, 8973200) == TRUE then
        NRRecluseLatentFireBloodStars()
    end
    s.swingHeld = swing
    -- 8972241 卡利亚的盟誓: StateInfo 2401 gate for the TAE blade-wave events (no waves from a right-hand catalyst)
    local wantGate = alive
        and env(GetSpEffectID, 8972241) == TRUE
        and env(GetSpEffectID, 8973260) ~= TRUE
        and env(GetSpEffectID, 8973262) ~= TRUE
    if wantGate then
        if env(GetSpEffectID, 8973264) ~= TRUE then act(AddSpEffect, 8973264) end
    elseif env(GetSpEffectID, 8973264) == TRUE then
        act(ClearSpEffect, 8973264)
    end

    -- 8885300 咏唱魔法、祷告时，不会被打断 (Staff/Seal held-only affix -> pure Endure poise 8885301 while casting)
    local wantPoise = alive
        and env(GetSpEffectID, 8885300) == TRUE
        and (IsNodeActive("Magic_Upper_SM") == TRUE or IsNodeActive("Magic_Lower_SM") == TRUE)
    if wantPoise then
        if (not s.poiseHeld) or s.now >= s.poiseRefresh or env(GetSpEffectID, 8885301) ~= TRUE then
            act(AddSpEffect, 8885301)
            s.poiseRefresh = s.now + 0.25
            s.poiseHeld = true
        end
    else
        if s.poiseHeld or env(GetSpEffectID, 8885301) == TRUE then
            act(ClearSpEffect, 8885301)
            s.poiseHeld = false
        end
    end
end

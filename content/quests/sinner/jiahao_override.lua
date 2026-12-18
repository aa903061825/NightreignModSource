-- EldenNR 黑夜嘉豪 (NpcThinkParam 600031014) on the shared sinner battle goal 029999.
-- Every other NPC that runs this goal takes the native code unchanged.
-- 1) ParryTiming: shield art parry (L2) with a high chance, as the native branch does with its own lower chance.
-- 2) SuccessParry: R1 (the riposte) right away, then back roll -> hookshot -> jump (c0000.hks turns it into the air ult) -> greeting.
--    - phase 1 = R1 1.2 s, probe wait 0.8 s, wait 4.3 s; once the probe is over Update goes on as soon as he is not throwing
--      (no riposte: at +2.0 s; riposte: when it ends);
--    - phase 2 = back roll when the player is closer than 4.5 m (else a 0.1 s wait), hookshot 0.8 s, jump 0.5 s, wait 4 s,
--      greeting 3 s. The runtime flies him along the hook to the player and puts 1261261 on him when he arrives; c0000.hks
--      then jumps (the jump press is still pending) and takes the air ult. Update starts the greeting as soon as the
--      ult lock 1261260 has come and gone (it ends with the landing);
--    - Activate during phase 1 (the battle goal was replanned) resumes phase 1 without the R1.
--    While the combo runs no other interrupt replans it; an empty queue clears the mark.
local EldenNRJiahao = {
    think = { [600031014] = true },
    key = "EldenNR_JiahaoCombo",
    phaseKey = "EldenNR_JiahaoPhase",     -- 1 = riposte phase, 2 = moves, 3 = greeting
    ultKey = "EldenNR_JiahaoUltSeen",
    ultLock = 1261260,
    parryChance = 65,
    closeDist = 4.5,
    phase1Rest = 6,                       -- queue size while phase 1's last wait runs (1 + the 5 phase-2 steps)
    greetings = { 1000, 1001, 1002, 1003, 1004, 1006, 1007, 1023 },
    activate = Goal.Activate,
    update = Goal.Update,
    interrupt = Goal.Interrupt,
}

local function EldenNRIsJiahao(ai)
    return EldenNRJiahao.think[ai:GetNpcThinkParamID()] == true
end

local function EldenNRStep(goal, life, act, angle)
    goal:AddSubGoal(GOAL_COMMON_AttackTunableSpin, life, act, TARGET_ENE_0, 999, 0, angle):SetLifeEndSuccess(true)
end

local function EldenNRWait(goal, life)
    goal:AddSubGoal(GOAL_COMMON_Wait, life, TARGET_ENE_0, 0, 0, 0):SetLifeEndSuccess(true)
end

local function EldenNRGreeting(ai, goal)
    local g = EldenNRJiahao.greetings
    EldenNRStep(goal, 3, g[ai:GetRandam_Int(1, table.getn(g))], 0)
end

-- Phase 2: always 5 steps (Update counts on it).
local function EldenNRAfterRiposte(ai, goal)
    ai:SetStringIndexedNumber(EldenNRJiahao.ultKey, 0)
    if ai:GetDist(TARGET_ENE_0) < EldenNRJiahao.closeDist then
        EldenNRStep(goal, 0.9, NPC_ATK_StepB, 0)
    else
        EldenNRWait(goal, 0.1)
    end
    EldenNRStep(goal, 0.8, NPC_ATK_Skill, 0)
    EldenNRStep(goal, 0.5, NPC_ATK_Jump, 0)
    EldenNRWait(goal, 4)
    EldenNRGreeting(ai, goal)
end

local function EldenNRPhase2(ai, goal)
    goal:ClearSubGoal()
    ai:SetStringIndexedNumber(EldenNRJiahao.phaseKey, 2)
    EldenNRAfterRiposte(ai, goal)
end

-- Phase 1: R1 (or, when resuming, a 0.1 s wait), probe wait, rest wait, then phase 2 as a static fallback.
local function EldenNRCombo(ai, goal, resume)
    goal:ClearSubGoal()
    ai:SetStringIndexedNumber(EldenNRJiahao.key, 1)
    ai:SetStringIndexedNumber(EldenNRJiahao.phaseKey, 1)
    if resume then
        EldenNRWait(goal, 0.1)
        EldenNRWait(goal, 0.1)
    else
        EldenNRStep(goal, 1.2, NPC_ATK_R1, -1)
        EldenNRWait(goal, 0.8)
    end
    EldenNRWait(goal, 4.3)
    EldenNRAfterRiposte(ai, goal)
end

local function EldenNRClear(ai)
    ai:SetStringIndexedNumber(EldenNRJiahao.key, 0)
    ai:SetStringIndexedNumber(EldenNRJiahao.phaseKey, 0)
end

Goal.Activate = function(self, ai, goal)
    if EldenNRIsJiahao(ai) then
        local resume = ai:GetStringIndexedNumber(EldenNRJiahao.key) == 1 and ai:GetStringIndexedNumber(EldenNRJiahao.phaseKey) == 1
        EldenNRClear(ai)
        local r = EldenNRJiahao.activate(self, ai, goal)
        if resume then
            EldenNRCombo(ai, goal, true)
        end
        return r
    end
    return EldenNRJiahao.activate(self, ai, goal)
end

Goal.Update = function(self, ai, goal)
    if EldenNRIsJiahao(ai) then
        local n = goal:GetSubGoalNum()
        if n <= 0 then
            EldenNRClear(ai)
        elseif ai:GetStringIndexedNumber(EldenNRJiahao.key) == 1 then
            local phase = ai:GetStringIndexedNumber(EldenNRJiahao.phaseKey)
            if phase == 1 then
                if n == EldenNRJiahao.phase1Rest and ai:IsThrowing() ~= true then
                    -- R1 and the probe are done and he is not (or no longer) in the riposte: go on now.
                    EldenNRPhase2(ai, goal)
                elseif n < EldenNRJiahao.phase1Rest then
                    ai:SetStringIndexedNumber(EldenNRJiahao.phaseKey, 2)
                end
            elseif phase == 2 then
                local locked = ai:HasSpecialEffectId(TARGET_SELF, EldenNRJiahao.ultLock) == true
                if locked then
                    ai:SetStringIndexedNumber(EldenNRJiahao.ultKey, 1)
                elseif n == 2 and ai:GetStringIndexedNumber(EldenNRJiahao.ultKey) == 1 then
                    -- the air ult has landed (its 3.6 s lock is over): greet now instead of waiting out the 4 s.
                    goal:ClearSubGoal()
                    ai:SetStringIndexedNumber(EldenNRJiahao.phaseKey, 3)
                    EldenNRGreeting(ai, goal)
                end
            end
        end
    end
    return EldenNRJiahao.update(self, ai, goal)
end

Goal.Interrupt = function(self, ai, goal)
    if EldenNRIsJiahao(ai) then
        if ai:GetStringIndexedNumber(EldenNRJiahao.key) == 1 then
            return false
        end
        if ai:IsInterupt(INTERUPT_SuccessParry) then
            EldenNRCombo(ai, goal, false)
            return true
        end
        if ai:IsInterupt(INTERUPT_ParryTiming) and ai:GetRandam_Int(1, 100) <= EldenNRJiahao.parryChance then
            goal:ClearSubGoal()
            goal:AddSubGoal(GOAL_COMMON_AttackTunableSpin, 0.2, NPC_ATK_L2, TARGET_ENE_0, 999, 0, 0)
            return true
        end
    end
    return EldenNRJiahao.interrupt(self, ai, goal)
end

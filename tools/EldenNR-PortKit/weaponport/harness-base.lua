HAND_LEFT=0;HAND_RIGHT=1;HAND_LEFT_BOTH=2;HAND_RIGHT_BOTH=3;TRUE=1;FALSE=0;INVALID="INVALID"
GetEquipWeaponSpecialCategoryNumber='weapon';GetSpEffectID='effect';GetFP='fp';GetStamina='stamina';IsAnimEnd='end';GetHP='hp';GetSwordArtsRollAngle='angle';ClearSpEffect='clear';AddSpEffect='add';PlayEvent='play';PlayEventSync='sync'
weapons={[0]=-1,[1]=-1};effects={};variables={};calls={};fp=0;ended=0;c_Style=1;c_SwordArtsHand=1;c_SwordArtsID=0;g_MagicIndex=0;g_NRCurvedRanahPaid=0
function SetVariable(key,value) variables[key]=value end
function GetVariable(key) return variables[key] or 0 end
function act(key,value) if key=='clear' then effects[value]=nil elseif key=='add' then effects[value]=true else calls[#calls+1]=tostring(key)..':'..tostring(value) end end
function hkbFireEvent(event) calls[#calls+1]='fire:'..event end
function NRCurvedPassiveUpdate() end
function NRCurvedArtIndex() return 0 end
function NRCurvedMotionIndex() return 0 end
function NRCurvedPlungingUpdate() end
function NRFlowingLightRouteUpdate() end
function ERRBatchSetRoute() end
function ExecutorMindStrengthOwnsEvent() return false end
function ExecutorMindCarrierEvent(event) return event end
function FiaV1BeforeEvent() end
function NA15_EnsureState() end
function NA15_OnEvent() end
function ResetRequest() end
function EldenNRResolveImpalerDashEvent(event) return event end
function EldenNRHeldKatanaDashEnabled() return 0 end
function IsNodeActive() return 0 end
function CHDFCragbladeEquipped() return 0 end
function ClearAttackQueue() end
function WeaponAuditBlackKnifeSkillUpdate() end
function NA15_BlessingSkillUpdate() end
function NRColossalSkillTick() end
function FourHeroesConsumeWeaponSkillFP() end
function SetSwordArtsWepCategory_DrawStanceRightAttackLight() stanceCalls=stanceCalls+1 end
function CHDFCragbladeOriginalExecAttack(...) observedAttackArgs={...};return 0 end
GetStateChangeType='state';DoesAnimExist='exists';ActionDuration='duration'
IsCOMPlayer='com';GetArtsID='arts';GetSwordArtID='arts';IsAbilityInsufficient='ability';GetEquipWeaponCategory='category'
HasEnoughArtsPoints='points';ActionRequest='request';ACTION_ARM_L2=ACTION_ARM_L2 or 3;ACTION_ARM_R2=ACTION_ARM_R2 or 1
stateAttack=0;commonResult=1;artsCalls=0;endValue=0;duration=0;observedGroup=0;transitionCalls=0;staminaValue=0;pointsValue=0;requestValue=0
function env(key,id,other)
 if key=='weapon' then return weapons[id] or -1 elseif key=='effect' then return effects[id] and 1 or 0
 elseif key=='state' then return stateAttack elseif key=='end' then return endValue
 elseif key=='duration' then return duration elseif key=='exists' then observedGroup=id;return 0
 elseif key=='arts' then return c_SwordArtsID elseif key=='category' then return 29
 elseif key=='hp' then return 100 elseif key=='fp' then return fp elseif key=='stamina' then return staminaValue
 elseif key=='points' then return pointsValue elseif key=='request' then return requestValue end return 0
end
function ArtsCommonFunction(...) artsCalls=artsCalls+1;return commonResult end
function SetArtsGeneratorTransitionIndex() transitionCalls=transitionCalls+1 end
local results={}
local function check(id,actual,expected) results[#results+1]=id..'\t'..tostring(actual)..'\t'..tostring(expected) end

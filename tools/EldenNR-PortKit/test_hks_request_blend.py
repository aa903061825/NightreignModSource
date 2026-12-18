"""Regression for Moonstaff: fake two-argument harness hid real one-argument caller."""
import hks_allocation as h

def issues(source):
    tokens, declarations, ends = h.parse(source)
    return h.request_blend_issues(source, tokens, declarations, ends)

def test_direct_missing_blend_fails():
    source = "function GetAttackRequest(guard, blend_type) ExecEventHalfBlend(Event, blend_type) end\nfunction ExecAttack() GetAttackRequest(FALSE) end"
    assert len(issues(source)) == 1

def test_forwarded_missing_blend_fails():
    source = "function GetAttackRequest(guard, blend_type) AbilityStart(blend_type) end\nfunction AbilityStart(blend_type) ExecEventHalfBlend(Event, blend_type) end\nfunction ExecAttack() GetAttackRequest(FALSE) end"
    assert len(issues(source)) == 1

def test_pure_classifier_keeps_native_one_argument_calls():
    source = "function GetAttackRequest(guard, blend_type) return 'ability:request' end\nfunction ExecAttack(blend_type) local request=GetAttackRequest(FALSE); ExecEventHalfBlend(Event,blend_type) end"
    assert not issues(source)

def test_explicit_argument_or_default_is_not_missing():
    source = "function GetAttackRequest(guard, blend_type) ExecEventHalfBlend(Event, blend_type) end\nfunction ExecAttack(blend_type) GetAttackRequest(FALSE,blend_type) end"
    assert not issues(source)
    source = "function GetAttackRequest(guard, blend_type) if blend_type==nil then blend_type=UPPER end; ExecEventHalfBlend(Event,blend_type) end\nGetAttackRequest(FALSE)"
    assert not issues(source)

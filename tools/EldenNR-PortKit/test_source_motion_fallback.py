import port_gates as g


def test_absent_private_binding_uses_present_exact_motion_owner():
    source=lambda c:{33250: {'ImportedAnimation': 280033250}} if c==980 else ({33250: {'PhysicalImport': {'ImportsHKX': True, 'ImportHKXSourceAnimID': 280033230}}} if c==280 else ({33250: {'ImportedAnimation': 20033230},33230:{}} if c==20 else {}))
    target=lambda c:{33250:{'PhysicalImport': {'ImportsHKX':True,'ImportHKXSourceAnimID':273033230}}} if c==980 else {}
    nodes=[{'m_animId':33250,'Children':[]}]
    exists=lambda pair:pair==(20,33230)
    before=g.compare_animations(source,target,980,20,980,20,nodes,lambda a,b:False,source_exists=exists)
    drift=next(x for x in before if x['check']=='anim-physical-drift')
    assert drift['sourceUnavailablePhysical']=='a280_033230'
    assert drift['sourceFallbackPhysical']=='a020_033230'
    target=lambda c:{33250:{}} if c==980 else {}
    after=g.compare_animations(source,target,980,20,980,20,nodes,lambda a,b:a==(20,33230) and b==(980,33250),source_exists=exists)
    assert not any(v['level']=='FAIL' for v in after)


def test_missing_motion_binding_still_rejects_private_drift():
    source=lambda c:{33250:{'PhysicalImport':{'ImportsHKX':True,'ImportHKXSourceAnimID':280033230}}} if c==980 else ({33250:{}} if c==20 else {})
    target=lambda c:{33250:{}} if c==980 else {}
    issues=g.compare_animations(source,target,980,20,980,20,[{'m_animId':33250,'Children':[]}],lambda a,b:True,source_exists=lambda pair:False)
    assert any(v['check']=='anim-physical-drift' for v in issues)

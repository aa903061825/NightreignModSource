import attack_subcategory as ac


def ev(*judges, t=1, state=0):
    return {"Events": [{"Type": t, "Parameters": {"BehaviorJudgeID": j, "StateInfo": state}} for j in judges]}


def test_classes_follow_native_chain_and_charge():
    anims = {30000: [(1, 0)], 30010: [(1, 10)], 30020: [(1, 20)], 30500: [(1, 105)], 30505: [(1, 100)], 30200: [(1, 7000)]}
    assert ac.wanted_tags(anims) == {30000: 119, 30020: 104, 30500: 100}


def test_relic_hooks_and_helpers_are_ignored():
    assert ac.attack_events(ev(9010, t=2, state=2213)) == []
    assert ac.attack_events(ev(1)) == []
    assert ac.attack_events(ev(9000, state=0)) == [(1, 9000)]


def test_private_table_judge_resolves_globally_and_bullets_follow_children():
    behaviour = {700000661: {"refType": 1, "refId": 10}, 101100000: {"refType": 0, "refId": 1100000}}
    bullets = {10: {"atkId_Bullet": 5, "HitBulletID": 11, "intervalCreateBulletId": -1},
               11: {"atkId_Bullet": 6, "HitBulletID": -1, "intervalCreateBulletId": -1}}
    assert ac.reach(behaviour, bullets, 1115, 7661) == [5, 6]
    assert ac.reach(behaviour, bullets, 1115, 0) == [1100000]  # V1115 falls back to V1100


def test_missing_tag_reported_and_mixed_class_judge_skipped():
    behaviour = {100777000: {"refType": 0, "refId": 1}, 100777010: {"refType": 0, "refId": 2},
                 100777105: {"refType": 0, "refId": 3}, 700000360: {"refType": 0, "refId": 4}}
    anims = {30000: [(1, 0), (1, 7360)], 30010: [(1, 10), (1, 7360)], 30500: [(1, 105)]}
    tags = {1: {119, 0}, 2: {0}, 3: {0, 130}, 4: {0}}
    got = ac.missing_tags(anims, behaviour, {}, 777, lambda a: tags[a])
    # 1 already tagged; 2 is the finisher; 3 charged; 4 serves first and finisher at once -> needs a TAE split
    assert got == {2: {"tag": 104, "animations": [30010]}, 3: {"tag": 100, "animations": [30500]}}


def test_untouched_native_attack_is_left_alone():
    behaviour = {100777000: {"refType": 0, "refId": 1}}
    assert ac.missing_tags({30000: [(1, 0)]}, behaviour, {}, 777, lambda a: None) == {}


def test_direct_hit_without_melee_tag_reported_bullet_rows_skipped():
    behaviour = {100777000: {"refType": 0, "refId": 1}, 100777010: {"refType": 0, "refId": 2},
                 100777020: {"refType": 0, "refId": 3}, 100777030: {"refType": 1, "refId": 10}}
    bullets = {10: {"atkId_Bullet": 3, "HitBulletID": -1, "intervalCreateBulletId": -1}}
    anims = {30000: [(1, 0)], 30010: [(1, 10)], 30020: [(1, 20), (1, 30)]}
    tags = {1: {119, 0, 130}, 2: {0}, 3: {0}}
    # 1 tagged; 2 melee without 130; 3 is also fired by a bullet -> not a melee row
    assert ac.missing_melee(anims, behaviour, bullets, 777, lambda a: tags[a]) == {2: [30010]}
    assert ac.missing_melee(anims, behaviour, bullets, 777, lambda a: None) == {}


def test_melee_tag_goes_to_native_slot5_first():
    assert ac.melee_slot({"subCategory1": 112}) == "subCategory5"
    assert ac.melee_slot({"subCategory1": 1, "subCategory5": 9}) == "subCategory2"
    assert ac.melee_slot({f"subCategory{i}": 1 for i in range(1, 6)}) is None

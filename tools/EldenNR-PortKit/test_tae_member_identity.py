import weapon_nr


def test_private_three_digit_tae_resolves_by_category_identity():
    assert weapon_nr.tae_member_name(91, {'a091.tae': {'ID': 5000091}}) == 'a091.tae'
    assert weapon_nr.tae_member_name(92, {'a092.tae': {'ID': 5000092}}) == 'a092.tae'


def test_native_two_digit_and_missing_tae_keep_exact_names():
    assert weapon_nr.tae_member_name(28, {'a28.tae': {'ID': 5000028}}) == 'a28.tae'
    assert weapon_nr.tae_member_name(91, {'a091.tae': {'ID': 5000092}}) == 'a91.tae'


def test_duplicate_category_identity_is_not_absence():
    try:
        weapon_nr.tae_member_name(91, {'a91.tae': {'ID': 5000091}, 'a091.tae': {'ID': 5000091}})
    except ValueError:
        pass
    else:
        raise AssertionError('Ambiguous physical owner accepted')

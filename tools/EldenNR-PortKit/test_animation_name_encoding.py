import unittest
import port_gates as g


def child(name, fingerprint, clip=None):
    return {'m_animationName':name,'m_name':clip or name,'SemanticFingerprint':fingerprint}


def node(children, core='core'):
    return {'Name':'SwordArtsOneShot_CMSG','CoreFingerprint':core,'Children':children}


class AnimationNameEncoding(unittest.TestCase):
    def test_four_digit_group_and_wrong_clip_identity_fail(self):
        for name,clip in [('a1022_040000','a1022_040000'),
                          ('a26_032000','a26_032000'),
                          ('a921_032000','a920_032000')]:
            with self.subTest(name=name,clip=clip):
                self.assertEqual(g.animation_name_encoding([node([child(name,'new',clip)])])[0]['check'],
                                 'anim-name-encoding')

    def test_three_digit_group_and_native_clip_suffix_pass(self):
        self.assertEqual(g.animation_name_encoding([node([child('a921_032000','new','a921_032000_1')])]),[])
        for clip in ('a921_032000.hkx','a921_032000.hkx01'):
            self.assertEqual(g.animation_name_encoding([node([child('a921_032000','new',clip)])]),[])
        self.assertEqual(len(g.animation_name_encoding([node([child('a921_032000','new','a921_032000x')])])),1)

    def test_private_logical_clip_passes_only_with_matching_tae_import(self):
        clip=child('a999_020205','new','a375_591620_hkx_MaleniaNewRelic_ExactRoute')
        imports={'a375_591620':'a999_020205'}.get
        self.assertEqual(g.animation_name_encoding([node([clip])],(),imports),[])
        self.assertEqual(len(g.animation_name_encoding([node([clip])])),1)
        self.assertEqual(len(g.animation_name_encoding([node([clip])],(),{'a375_591620':'a999_020206'}.get)),1)
        self.assertEqual(len(g.animation_name_encoding([node([child('a999_020205','new','a3750_591620_x')])],(),imports)),1)

    def test_inheritance_is_exact_and_occurrence_bounded(self):
        bad=child('a1022_032000','old')
        before=[node([bad])]
        self.assertEqual(g.animation_name_encoding([node([bad])],before),[])
        self.assertEqual(len(g.animation_name_encoding([node([bad,bad])],before)),1)
        self.assertEqual(len(g.animation_name_encoding([node([bad],'changed')],before)),1)
        self.assertEqual(len(g.animation_name_encoding([node([bad])],before+before)),1)


if __name__=='__main__':
    unittest.main()

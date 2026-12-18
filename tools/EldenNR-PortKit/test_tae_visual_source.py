import unittest,copy,struct
from tae_visual_source import validate_profile,validate_events

class TaeVisualSourceTests(unittest.TestCase):
    def setUp(self):
        self.source=dict(kind='TAE',taePath='native.tae',sha256='a'*64,animationId=40000,eventIndex=90,fxrId=440071,audioEventIndex=61,soundId=440070)
        self.document={'Input':{'Sha256':'a'*64},'Tae':{'Animations':[{'ID':40000,'Events':[{'Index':90,'Type':96,'RawParameterHex':struct.pack('<i',440071).hex()},{'Index':61,'Type':129,'RawParameterHex':struct.pack('<ii',5,440070).hex()}]}]}}
    def test_native_producer_matches(self):
        validate_profile(self.source);validate_events(self.source,self.document)
    def test_wrong_stone_effect_is_rejected(self):
        self.source['fxrId']=300727
        with self.assertRaises(ValueError):validate_events(self.source,self.document)
    def test_wrong_sound_category_is_rejected(self):
        self.document['Tae']['Animations'][0]['Events'][1]['RawParameterHex']=struct.pack('<ii',1,440070).hex()
        with self.assertRaises(ValueError):validate_events(self.source,self.document)
    def test_stale_tae_source_is_rejected(self):
        self.document['Input']['Sha256']='b'*64
        with self.assertRaises(ValueError):validate_events(self.source,self.document)
    def test_unknown_profile_and_invalid_selector_are_rejected(self):
        self.source['eventIndex']=-1
        with self.assertRaises(ValueError):validate_profile(self.source)
        self.source['eventIndex']=90;self.source['unexpected']=True
        with self.assertRaises(ValueError):validate_profile(self.source)

if __name__=='__main__':unittest.main()

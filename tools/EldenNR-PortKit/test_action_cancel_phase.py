import copy,struct,unittest
import action_cancel_phase as g

def event(kind,start,end,flag=26):
    raw=struct.pack('<i',flag) if kind==0 else struct.pack('<H',flag)
    return dict(Type=kind,StartTime=start,EndTime=end,RawParameterHex=raw.hex(),RawParameterSha256='permission')

class CancelPhaseTests(unittest.TestCase):
    def setUp(self):
        self.attack=dict(Type=1,StartTime=1.6,EndTime=1.9,RawParameterHex='',RawParameterSha256='attack')
        self.check=dict(flag=26,notBefore=2.,requiredWindow=[2.0666666,4.1666665],
            protectedAttacks=[dict(type=1,parameterSha256='attack',startBits=g.bits(1.6),endBits=g.bits(1.9))])
        self.action=dict(Events=[self.attack,event(300,2.,2.0666666),event(0,2.0666666,4.1666665)])
    def test_closed_windup_and_open_recovery(self):self.assertTrue(g.compare(self.action,self.check)[0])
    def test_early_direct_permission(self):
        self.action['Events'].append(event(0,0.,1.5));self.assertFalse(g.compare(self.action,self.check)[0])
    def test_early_activator_also_counts(self):
        self.action['Events'].append(event(300,1.8,1.9));self.assertFalse(g.compare(self.action,self.check)[0])
    def test_other_flag_is_not_a_cancel_owner(self):
        self.action['Events'].append(event(0,0.,3.,87));self.assertTrue(g.compare(self.action,self.check)[0])
    def test_late_window_gap(self):
        self.action['Events'][2]['StartTime']=2.2;self.assertFalse(g.compare(self.action,self.check)[0])
    def test_missing_protected_strike(self):
        self.action['Events'].pop(0);self.assertFalse(g.compare(self.action,self.check)[0])
    def test_retimed_or_duplicate_protected_strike(self):
        self.action['Events'].append(copy.deepcopy(self.attack));self.assertFalse(g.compare(self.action,self.check)[0])
    def test_contract_cannot_end_before_attack(self):
        self.check['notBefore']=1.8
        with self.assertRaises(ValueError):g.compare(self.action,self.check)
    def test_bad_time_rejected(self):
        for v in (True,float('nan'),-1):
            with self.assertRaises(ValueError):g.number(v)

if __name__=='__main__':unittest.main()

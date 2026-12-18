"""Regression tests for producer-view independence and final-clip verification."""
from __future__ import annotations
import copy
from pathlib import Path
import unittest
import compact_selectors as compact
from producer_contract import writer_inventory
from request_route_gate import GraphProof, exercise_requests

ROOT=Path(__file__).resolve().parents[2]
SOURCE='CHDFT1ArtsRoute'
MIRROR='NRCompact_0b73a15d7d6e4c7a'
DOMAINS={SOURCE:{'values':[0,1,2,3]}}
PLAN={'Mirrors':[{'SourceVariable':SOURCE,'NewVariable':MIRROR,'OldToNew':[0,0,1,2],'OldCount':4,'NewCount':3}],
      'Nodes':[{'Name':'Route','SourceVariable':SOURCE,'NewVariable':MIRROR,
                'ExpectedChildObjectIndices':[2,2,3,2],'NewChildOldIndices':[0,2,3],'OldToNew':[0,0,1,2]}]}


def fixture():
    def leaf(i,name,physical):
        return {'ObjectIndex':i,'Name':name,'Key':'hkbClipGenerator:'+name,'Type':'hkbClipGenerator',
                'Fields':{'m_animationName':physical,'m_animationInternalId':{'Name':physical+'.hkx','Table':'Animation'}},
                'GeneratorChildren':[]}
    def parent(i,name,typ,kids,fields):
        f=dict(fields);f['m_generators']=[{'Ref':k['Key']} for k in kids]
        return {'ObjectIndex':i,'Name':name,'Key':typ+':'+name,'Type':typ,'Fields':f,
                'GeneratorChildren':[{'Path':f'm_generators[{j}]','ObjectIndex':k['ObjectIndex'],'Key':k['Key'],'Name':k['Name'],'Type':k['Type']} for j,k in enumerate(kids)]}
    native=leaf(4,'NativeHit','a834_040020');private=leaf(5,'PrivateHit','a926_100004');other=leaf(6,'OtherHit','a861_040020')
    a=parent(2,'Native_CMSG','CustomManualSelectorGenerator',[native,other],{'m_animId':40020,'m_offsetType':18})
    b=parent(3,'Private_CMSG','CustomManualSelectorGenerator',[private],{'m_animId':606040020,'m_offsetType':0})
    binding={'m_bindings':[{'m_memberPath':'selectedGeneratorIndex','m_variableIndex':{'Table':'Variable','Name':SOURCE},'m_bindingType':0,'m_bitIndex':-1}]}
    root=parent(1,'Route','hkbManualSelectorGenerator',[a,a,b,a],{'m_selectedGeneratorIndex':0,'m_variableBindingSet':binding})
    before={'Nodes':[root,a,b,native,private,other],'Variables':[{'Name':SOURCE,'Index':0,'Info':{'m_type':2},'Initial':{'m_value':0}}],
            'EventNames':[],'AnimationNames':['a834_040020','a926_100004','a861_040020'],'CharacterPropertyNames':[]}
    after=copy.deepcopy(before)
    for n in after['Nodes']:
        n['ObjectIndex']+=100
        for e in n['GeneratorChildren']:e['ObjectIndex']+=100
    r=after['Nodes'][0]
    r['Fields']['m_variableBindingSet']['m_bindings'][0]['m_variableIndex']['Name']=MIRROR
    r['Fields']['m_generators']=[r['Fields']['m_generators'][j] for j in [0,2,3]]
    r['GeneratorChildren']=[r['GeneratorChildren'][j] for j in [0,2,3]]
    for j,e in enumerate(r['GeneratorChildren']):e['Path']=f'm_generators[{j}]'
    after['Variables'].append({'Name':MIRROR,'Index':1,'Info':{'m_type':2},'Initial':{'m_value':0}})
    return before,after


class RequestValueTests(unittest.TestCase):
    def test_request_value_independent_of_every_read_view(self):
        out=exercise_requests(compact.lua_insert(PLAN),PLAN,DOMAINS,{SOURCE,MIRROR,'Other'})
        self.assertTrue(out['passed']);self.assertEqual(out['getterCalls'],0)
        self.assertGreater(out['mirrorChecks'],0)
        self.assertTrue(out['unrelatedSetterUnchanged'])

    def test_published_readback_pattern_rejected(self):
        program=compact.lua_insert(PLAN).replace('local index = value','local index = GetVariable(name)')
        out=exercise_requests(program,PLAN,DOMAINS,{SOURCE,MIRROR,'Other'})
        self.assertFalse(out['passed']);self.assertGreater(out['getterCalls'],0)
        witness=out['stampConditionalCounterexample']
        self.assertEqual(witness['expected'],1);self.assertEqual(witness['actual'],0)
        self.assertEqual(witness['readViewModel'],'zero-view')

    def test_wrong_constant_translator_rejected(self):
        out=exercise_requests(compact.lua_insert(PLAN).replace('local index = value','local index = 0'),PLAN,DOMAINS,{SOURCE,MIRROR,'Other'})
        self.assertFalse(out['passed'])

    def test_wrong_original_source_write_rejected(self):
        out=exercise_requests(compact.lua_insert(PLAN).replace('act(SetHavokVariable, name, value)','act(SetHavokVariable, name, 0)'),PLAN,DOMAINS,{SOURCE,MIRROR,'Other'})
        self.assertFalse(out['passed'])


class PhysicalGraphTests(unittest.TestCase):
    def test_complete_descendants_and_native_candidates(self):
        a,b=fixture();out=GraphProof(a,b,PLAN,DOMAINS).run()
        self.assertTrue(out['passed'],out['diffs'])
        self.assertEqual(len(out['finalPhysicalClips']),3)
        self.assertEqual(len(out['nativeLogicalRequests']),2)
        self.assertEqual(out['counts']['producerSlotCases'],4)

    def test_physical_file_change_rejected_even_with_same_node_name(self):
        a,b=fixture();b['Nodes'][4]['Fields']['m_animationName']='a834_040020'
        self.assertFalse(GraphProof(a,b,PLAN,DOMAINS).run()['passed'])

    def test_native_logical_request_change_rejected(self):
        a,b=fixture();b['Nodes'][1]['Fields']['m_animId']=40010
        self.assertFalse(GraphProof(a,b,PLAN,DOMAINS).run()['passed'])

    def test_native_candidate_order_change_rejected(self):
        a,b=fixture();b['Nodes'][1]['GeneratorChildren'].reverse()
        b['Nodes'][1]['Fields']['m_generators'].reverse()
        self.assertFalse(GraphProof(a,b,PLAN,DOMAINS).run()['passed'])

    def test_wrong_binding_rejected(self):
        a,b=fixture();b['Nodes'][0]['Fields']['m_variableBindingSet']['m_bindings'][0]['m_variableIndex']['Name']='WrongMirror'
        self.assertFalse(GraphProof(a,b,PLAN,DOMAINS).run()['passed'])

    def test_source_domain_above_array_not_assumed_clamped(self):
        a,b=fixture();d=copy.deepcopy(DOMAINS);d[SOURCE]['values'].append(7)
        self.assertFalse(GraphProof(a,b,PLAN,d).run()['passed'])


class ProducerInventoryTests(unittest.TestCase):
    def inventory(self,text):return writer_inventory(ROOT,text,[SOURCE])

    def test_new_source_writer_detected(self):
        self.assertEqual(self.inventory('function idle() end'),[])
        self.assertEqual(len(self.inventory('function added() SetVariable("CHDFT1ArtsRoute",99) end')),1)

    def test_unrelated_literal_writer_not_a_source_producer(self):
        self.assertEqual(self.inventory('function added() SetVariable("Unrelated",99) end'),[])

    def test_dynamic_alias_detected(self):
        inv=self.inventory('function added() local f=SetVariable; f("CHDFT1ArtsRoute",99) end')
        self.assertTrue(any(x['kind']=='SetVariable::alias' for x in inv))

    def test_numeric_native_setter_detected(self):
        inv=self.inventory('function added() act(148,"CHDFT1ArtsRoute",99) end')
        self.assertTrue(any(x['kind']=='native-variable-write' for x in inv))

    def test_crlf_only_does_not_invalidate_review(self):
        text='function route()\n SetVariable("CHDFT1ArtsRoute",2)\nend\n'
        self.assertEqual(self.inventory(text),self.inventory(text.replace('\n','\r\n')))

    def test_generated_setter_is_not_misclassified_as_new_source(self):
        self.assertEqual(self.inventory(compact.lua_insert(PLAN)),[])


if __name__=='__main__':unittest.main(verbosity=2)

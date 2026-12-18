#!/usr/bin/env python3
"""Real-input compaction regression and refusal tests. Never launches the game."""
from __future__ import annotations
import argparse,copy,hashlib,json,subprocess,sys
from collections import Counter
from pathlib import Path
from compact_selectors import read_json,sha,need,write_json


def topology(g):
    nodes={n['ObjectIndex']:n for n in g['Nodes']}
    roots=[n['ObjectIndex'] for n in g['Nodes'] if n['Type']=='hkbBehaviorGraph']
    need(len(roots)==1,'one behavior root required')
    edges={k:[e['ObjectIndex'] for e in n['GeneratorChildren']] for k,n in nodes.items()}
    need(all(x in nodes for xs in edges.values() for x in xs),'dangling generator reference')
    memo={};visiting=set();reachable=set()
    def walk(k):
        reachable.add(k)
        if k in memo:return memo[k]
        need(k not in visiting,'generator cycle')
        visiting.add(k);vals=[walk(v) for v in edges[k]];visiting.remove(k)
        memo[k]=(1+sum(v[0] for v in vals),1+max([v[1] for v in vals],default=0))
        return memo[k]
    count,depth=walk(roots[0])
    return {'reachableDistinctGenerators':len(reachable),'staticExpandedReferences':count,
        'maxDepth':depth,'cycles':0,'generatorEdges':sum(map(len,edges.values())),
        'note':'Static traversal metric only; not actual runtime workload or memory.'}


def main():
    a=argparse.ArgumentParser(description=__doc__)
    for key in ['project','input','registry','plan','result','before_inventory','after_inventory','hks_input','hks_integration','output']:
        a.add_argument('--'+key.replace('_','-'),type=Path,required=True)
    args=a.parse_args();out=args.output
    need(not out.exists(),'test output exists');out.mkdir(parents=True)
    exe=args.project/'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe'
    p=read_json(args.plan);result=read_json(args.result)
    need(result['Status']=='PASS' and result['InputSha256']==sha(args.input),'positive preimage proof missing')
    before=read_json(args.before_inventory);after=read_json(args.after_inventory)
    need(before['InputSha256']==sha(args.input) and after['InputSha256']==result['OutputSha256'],'inventory pins')
    need(not after['InvalidReferences'],'invalid graph symbols')
    for field in ['AnimationNames','EventNames','CharacterPropertyNames']:
        need(before[field]==after[field],'unrelated string table changed: '+field)
    preserved={}
    for typ in ['CustomManualSelectorGenerator','hkbClipGenerator','hkbStateMachine']:
        left=Counter(n['Fingerprint'] for n in before['Nodes'] if n['Type']==typ)
        right=Counter(n['Fingerprint'] for n in after['Nodes'] if n['Type']==typ)
        need(left==right,'unrelated graph object changed: '+typ)
        preserved[typ]=sum(left.values())
    tests=[]
    def refusal(label,q,expected):
        root=out/label;root.mkdir();policy=root/'policy.json';write_json(policy,q)
        target=root/'must-not-exist.hkx';report=root/'must-not-exist.json'
        proc=subprocess.run([str(exe),'compact-selector-slots',str(args.registry),str(args.input),
            str(policy),str(target),str(report)],capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=60)
        text=proc.stdout+'\n'+proc.stderr;(root/'process.log').write_text(text,encoding='utf-8')
        need(proc.returncode!=0 and expected in text and not target.exists() and not report.exists(),label+' refusal failed')
        tests.append({'test':label,'status':'PASS','exitCode':proc.returncode,'expectedDiagnostic':expected,'noOutputCommitted':True})
    q=copy.deepcopy(p);q['ExpectedInputSha256']='0'*64;refusal('stale-input',q,'input identity')
    q=copy.deepcopy(p);q['Nodes'].append(q['Nodes'][0]);refusal('duplicate-selector',q,'duplicate node request')
    q=copy.deepcopy(p);q['UnexpectedPolicyFlag']=True;refusal('unknown-field',q,'UnexpectedPolicyFlag')
    q=copy.deepcopy(p);n=next(n for n in q['Nodes'] if len(n['NewChildOldIndices'])>2)
    n['ExpectedChildObjectIndices'][0]=-987;refusal('wrong-child-preimage',q,'child identity preimage')
    q=copy.deepcopy(p);n=next(n for n in q['Nodes'] if len(n['NewChildOldIndices'])>2)
    mi=next(m for m in q['Mirrors'] if m['NewVariable']==n['NewVariable'])
    mi['OldToNew'][1]=(mi['OldToNew'][1]+1)%mi['NewCount']
    for other in q['Nodes']:
        if other['NewVariable']==mi['NewVariable']:other['OldToNew']=list(mi['OldToNew'])
    # The ordered-pair proof encounters the changed j=1 child while i=0,
    # before the single-input loop reaches that same child.
    refusal('wrong-action-map',q,'pair outcome changed')
    driver=args.project/'tools/EldenNR-HavokSelectorOptions/compact_selectors.py'
    raw=args.hks_input.read_bytes();old=b'act(SetHavokVariable, name, value)'
    need(raw.count(old)==1,'setter fixture identity')
    for label,bad,diagnostic in [('changed-setter-contract',raw.replace(old,b'act(SetHavokVariable, name, 0)'), 'setter contract changed'),
                                  ('setter-bypass',raw+b'\nfunction CompactionBypassFixture() act(SetHavokVariable, "CHDFT3Route", 0) end\n','direct Havok setter bypasses')]:
        root=out/label;root.mkdir();source=root/'fixture.hks';source.write_bytes(bad)
        target=root/'must-not-exist.hks';report=root/'must-not-exist.json'
        proc=subprocess.run([sys.executable,'-B',str(driver),'integrate-hks','--project',str(args.project),
            '--plan',str(args.plan),'--input',str(source),'--expected-sha256',sha(source),
            '--output',str(target),'--report',str(report)],capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=60)
        text=proc.stdout+'\n'+proc.stderr;(root/'process.log').write_text(text,encoding='utf-8')
        need(proc.returncode!=0 and diagnostic in text and not target.exists() and not report.exists(),label+' refusal failed')
        tests.append({'test':label,'status':'PASS','exitCode':proc.returncode,'noOutputCommitted':True})
    h=read_json(args.hks_integration)
    need(sha(Path(h['output']))==h['outputSha256'] and h['reverseDeltaByteIdentical'],'HKS output identity')
    report={'schema':'EldenNR.SelectorCompaction.RegressionTests.v1','status':'PASS','tests':tests,
        'before':topology(before),'after':topology(after),'unchangedTypes':preserved,
        'privateVariableCount':len(after['VariableNames'])-len(before['VariableNames']),
        'invalidReferences':0,'unrelatedHksFunctionsByteIdentical':h['unchangedFunctions'],
        'toolSha256':sha(exe),'planSha256':sha(args.plan),'nativeResultSha256':sha(args.result),
        'gameplayVerified':False}
    write_json(out/'tests.json',report)
    print('REFUSAL_TESTS_PASS',len(tests),'UNCHANGED',preserved)
    print('STATIC_PATHS',report['before']['staticExpandedReferences'],'->',report['after']['staticExpandedReferences'])


if __name__=='__main__':main()

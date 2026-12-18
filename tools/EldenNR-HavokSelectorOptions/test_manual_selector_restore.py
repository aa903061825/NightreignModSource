#!/usr/bin/env python3
"""Exercise the real typed restoration adapter using frozen production graphs."""
from __future__ import annotations
import argparse,copy,hashlib,json,subprocess
from pathlib import Path


def sha(path):
    with Path(path).open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ('project','policy','input','after','registry','work'):ap.add_argument('--'+name,type=Path,required=True)
    args=ap.parse_args();args.work.mkdir(parents=True,exist_ok=True)
    tool=args.project/'tools/EldenNR-ComponentReplay/adapters/HavokExactCmsgDeep/bin/Release/net8.0/EldenNR-HavokExactCmsgRouteDeepTool.exe'
    plan=json.loads(args.policy.read_text(encoding='utf-8-sig'))
    pins={str(p):sha(p) for p in (args.input,args.after,args.registry)}
    tests=[]
    def execute(name,policy,source,expect_success=False,expect_reused=False):
        directory=args.work/name;directory.mkdir()
        policy['ExpectedTargetSha256']=sha(source)
        request=directory/'policy.json';request.write_text(json.dumps(policy,ensure_ascii=False,indent=2),encoding='utf-8')
        out=directory/'output.hkx';report=directory/'report.json'
        result=subprocess.run([str(tool),'fields',str(args.registry),str(source),str(request),str(out),str(report)],capture_output=True,text=True,encoding='utf-8',errors='replace')
        (directory/'execution.log').write_text(result.stdout+'\n'+result.stderr,encoding='utf-8')
        if expect_success:
            assert result.returncode==0,(name,result.stdout,result.stderr)
            data=json.loads(report.read_text(encoding='utf-8-sig'))
            assert data['reused']==len(policy['Operations']) and data['applied']==0 and data['writes']==0 and not out.exists(),name
        else:
            assert result.returncode!=0 and not out.exists() and not report.exists(),(name,result.stdout,result.stderr)
        tests.append({'name':name,'passed':True,'exitCode':result.returncode,'outputsAbsent':not out.exists()})
    p=copy.deepcopy(plan);p['Operations'][0]['before']['variable']='NRCompact_not_the_source';execute('wrong-preimage',p,args.input)
    p=copy.deepcopy(plan);p['Operations'][0]['requires']['expandFromIndices'][0]=999;execute('map-out-of-range',p,args.input)
    p=copy.deepcopy(plan);p['Operations'][0]['after']['children'][0]['name']='Wrong_physical_generator';execute('substituted-child',p,args.input)
    p=copy.deepcopy(plan);p['Operations'][0]['requires']['sourceVariableType']=4;execute('wrong-source-type',p,args.input)
    p=copy.deepcopy(plan);p['Operations'][0]['requires']['sourceInitialValue']=999;execute('wrong-source-initial',p,args.input)
    p=copy.deepcopy(plan);p['Operations'][0]['after']['selectedIndex']=999;execute('invalid-selected-index',p,args.input)
    p=copy.deepcopy(plan);p['Operations'][0]['after']['variable']='NRCompact_unsupported_retarget';execute('not-original-source-variable',p,args.input)
    p=copy.deepcopy(plan);p['Operations'][0]['node']='Missing_manual_selector';execute('missing-node',p,args.input)
    p=copy.deepcopy(plan);p['Operations'][0]['requires']['allowWholeGraphReplacement']=True;execute('unknown-bypass-guard',p,args.input)
    execute('idempotent-real-readback',copy.deepcopy(plan),args.after,True,True)
    assert all(sha(path)==value for path,value in pins.items()),'frozen graph inputs modified'
    result={'schema':'EldenNR.ManualSelectorRestore.Tests.v1','status':'PASS','tests':tests,'inputsUnchanged':pins,
            'adapterSha256':sha(tool.with_suffix('.dll')),'liveGameplayVerified':False}
    (args.work/'tests.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print('MANUAL_RESTORE_TESTS_PASS',len(tests))


if __name__=='__main__':main()

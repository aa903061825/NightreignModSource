"""Actual-input positive/refusal tests. Does not launch or modify the game."""
from __future__ import annotations
import argparse,copy,json,subprocess,sys
from pathlib import Path

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ('project','old-candidate','candidate','profile','out'):ap.add_argument('--'+name,type=Path,required=True)
    a=ap.parse_args();a.out.mkdir(parents=True,exist_ok=False)
    sys.path.insert(0,str(a.project/'tools/EldenNR-ComponentReplay'))
    from pwsh_resolver import resolve_pwsh
    profile=json.loads(a.profile.read_text('utf-8-sig'));tool=a.project/'tools/EldenNR-PortKit/tae_followup_windows.ps1';results=[]
    def run(label,p,candidate,expected,diagnostic=None):
        d=a.out/label;d.mkdir();config=d/'profile.json';report=d/'report.json'
        config.write_text(json.dumps(p,indent=2),'utf-8')
        # A pre-existing PASS must never survive a newly failing invocation.
        report.write_text('{"status":"PASS","staleFixture":true}','utf-8')
        proc=subprocess.run([str(resolve_pwsh()),'-NoProfile','-File',str(tool),'-CandidateRoot',str(candidate),'-ProfilePath',str(config),'-ReportPath',str(report)],capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=120)
        (d/'process.log').write_text(proc.stdout+'\n'+proc.stderr,'utf-8')
        proof=json.loads(report.read_text('utf-8-sig'))
        assert proof.get('status')==expected and 'staleFixture' not in proof,(label,proof,proc.stderr)
        assert (proc.returncode==0)==(expected=='PASS'),(label,proc.returncode)
        if diagnostic:assert any(diagnostic in x for x in proof.get('errors',[])),(label,proof)
        results.append({'name':label,'status':'PASS','observed':expected,'exitCode':proc.returncode})
    run('old-real-candidate',profile,a.old_candidate,'FAIL','FOLLOWUP_MARKER_WITHOUT_INPUT_PERMISSION')
    run('fixed-real-candidate',profile,a.candidate,'PASS')
    p=copy.deepcopy(profile);p['checks'][0]['markerId']=2147000000;run('missing-marker',p,a.candidate,'FAIL','marker is absent')
    p=copy.deepcopy(profile);p['checks'][0]['permissionCodes']=[999];run('wrong-permission',p,a.candidate,'FAIL','FOLLOWUP_MARKER_WITHOUT_INPUT_PERMISSION')
    p=copy.deepcopy(profile);p['checks'][0]['actionId']=2147000000;run('missing-action',p,a.candidate,'FAIL','TAE action')
    p=copy.deepcopy(profile);p['checks'][0]['binder']='../outside.anibnd.dcx';run('path-escape',p,a.candidate,'FAIL','Unsafe relative')
    p=copy.deepcopy(profile);p['checks'][0]['permissionCodes']=[103,103];run('duplicate-permission',p,a.candidate,'FAIL','unique')
    p=copy.deepcopy(profile);p['checks']=[];run('empty-profile',p,a.candidate,'FAIL','1..64')
    (a.out/'tests.json').write_text(json.dumps({'status':'PASS','tests':results,'gameplayVerified':False},indent=2),'utf-8')
    print('TAE_FOLLOWUP_ACTUAL_INPUT_TESTS_PASS',len(results),flush=True)
if __name__=='__main__':main()

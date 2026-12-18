"""Real-input route/window gate regression; no game execution or data edits."""
import argparse,json,subprocess
from pathlib import Path

def main():
 p=argparse.ArgumentParser();p.add_argument('--project',type=Path,required=True)
 p.add_argument('--old-candidate',type=Path,required=True);p.add_argument('--candidate',type=Path,required=True)
 p.add_argument('--profile',type=Path,required=True);p.add_argument('--wrong-profile',type=Path,required=True)
 p.add_argument('--out',type=Path,required=True);a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
 cases=[('old',a.old_candidate,a.profile,'FOLLOWUP_MARKER_WITHOUT_INPUT_PERMISSION'),
        ('fixed',a.candidate,a.profile,None),
        ('wrong-logical-action',a.candidate,a.wrong_profile,'BEHAVIOR_TAE_ACTION_MISMATCH')]
 results=[]
 for name,root,profile,error in cases:
  report=a.out/(name+'.json');assert not report.exists(),'Refuse stale report'
  proc=subprocess.run(['pwsh','-NoProfile','-File',str(a.project/'tools/EldenNR-PortKit/tae_followup_windows.ps1'),
   '-CandidateRoot',str(root),'-ProfilePath',str(profile),'-ReportPath',str(report)],capture_output=True,text=True)
  data=json.loads(report.read_text('utf-8-sig'))
  ok=(proc.returncode==0 and data['status']=='PASS' and len(data['checks'])>0) if error is None else (proc.returncode==1 and data['status']=='FAIL' and any(error in e for e in data['errors']))
  results.append({'case':name,'passed':ok,'report':str(report)})
 (a.out/'results.json').write_text(json.dumps(results,indent=2),'utf-8')
 assert all(x['passed'] for x in results),results
 print('PASS: 3 actual route/window cases')
if __name__=='__main__':main()

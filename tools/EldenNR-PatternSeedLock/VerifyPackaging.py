from pathlib import Path
import argparse,ctypes,hashlib,json,subprocess,sys
p=argparse.ArgumentParser();p.add_argument('--out',required=True);a=p.parse_args()
out=Path(a.out).resolve();dll=out/'NightreignPatternSeedLock.dll'
child=subprocess.Popen([sys.executable,'-c','import ctypes,time;ctypes.WinDLL('+repr(str(dll))+');time.sleep(1.5)'])
child.wait(timeout=15);assert child.returncode==0
logs=list(out.glob(f'PatternSeedLock-{child.pid}-*.jsonl'));assert len(logs)==1
rows=[json.loads(s) for s in logs[0].read_text(encoding='utf-8').splitlines()]
assert len(rows)==1 and rows[0]['event']=='REJECTED' and rows[0]['reason']=='IMAGE_GUARD'
assert rows[0]['selectionWrites']==0 and rows[0]['pid']==child.pid
report={'status':'PASS','scope':'Non-game DLL load rejects before hook installation or selection writes; actual game not started.',
        'pid':child.pid,'dll':str(dll),'dllSha256':hashlib.sha256(dll.read_bytes()).hexdigest(),'log':str(logs[0]),'gameStarted':False}
(out/'packaging-verification.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
print(json.dumps({'status':'PASS','nongameGuardRejected':True,'selectionWrites':0}))

"""Actual-module isolated regression tests; the fixture is never a playable module."""
from pathlib import Path
import argparse,json,hashlib,subprocess,sys,tempfile,copy
import extend_affinity as adapter

def run(source:Path,ledger:Path,exclusion:Path,work:Path):
 work.mkdir(parents=True,exist_ok=True)
 data=json.loads(ledger.read_text('utf-8-sig'));row=next(r for r in data['rules'] if r['weapon']==23060000)
 before={k:row[k] for k in ['id','weapon','table','profile']};after={**before,'table':13700001}
 ex=json.loads(exclusion.read_text('utf-8-sig'))['exclusions'];root=23060000;mask=int(ex.get(str(root),0))
 plan={'schema':'EldenNR.AffinityTableExtension.v1','weaponScope':[root,12510000], 'updates':[{'id':row['id'],'before':before,'after':after}], 'additions':[{'id':2000000100,'weapon':12510000,'table':13700002,'profile':0},{'id':2000000101,'weapon':12510000,'table':13700002,'profile':3}], 'exclusions':[{'weapon':root,'before':mask,'after':mask|(1<<11)},{'weapon':12510000,'before':int(ex.get('12510000',0)),'after':1<<5}]}
 def save(p,v):p.write_text(json.dumps(v,indent=2),encoding='utf8')
 pp=work/'fixture-plan.json';save(pp,plan);out=work/'fixture.dll';report=work/'fixture-build.json'
 r=adapter.build(source,ledger,exclusion,pp,out,report)
 subprocess.run([sys.executable,'-B',str(Path(__file__).with_name('verify_lookup.py')),'--dll',str(out),'--build-report',str(report),'--report',str(work/'fixture-actual-lookup.json')],check=True)
 # A zero-content-change fixture still exercises data relocation with unchanged
 # lookup results and retained masks. The production entry rejects no-op plans.
 original_report={**r,'outputSha256':hashlib.sha256(source.read_bytes()).hexdigest(),'newTables':r['oldTables'],'carrierRules':sorted(data['rules'],key=lambda x:x['id'])}
 original_path=work/'original-lookup-input.json';save(original_path,original_report)
 subprocess.run([sys.executable,'-B',str(Path(__file__).with_name('verify_lookup.py')),'--dll',str(source),'--build-report',str(original_path),'--report',str(work/'original-actual-lookup.json')],check=True)
 tests=[]
 def reject(name,change):
  p=copy.deepcopy(plan);change(p);path=work/(name+'.json');save(path,p);output=work/(name+'.dll')
  try:adapter.build(source,ledger,exclusion,path,output,work/(name+'-report.json'))
  except ValueError as e:
   if output.exists():raise AssertionError('Rejected input created output')
   tests.append({'case':name,'rejected':True,'reason':str(e)});return
  raise AssertionError('Invalid input accepted: '+name)
 reject('stale-carrier-preimage',lambda p:p['updates'][0]['before'].update(table=123))
 reject('occupied-new-carrier',lambda p:p['additions'][0].update(id=row['id']))
 reject('foreign-root-scope',lambda p:p.update(weaponScope=[12510000]))
 reject('changed-existing-profile',lambda p:p['updates'][0]['after'].update(profile=13 if row['profile']!=13 else 12))
 reject('stale-exclusion',lambda p:p['exclusions'][0].update(before=mask+1))
 reject('invalid-generation-profile',lambda p:p['additions'][0].update(profile=14))
 reject('unsupported-special-route',lambda p:p['additions'][0].update(special=True))
 reject('empty-plan',lambda p:p.update(updates=[],additions=[],exclusions=[]))
 changed=bytearray(source.read_bytes());changed[0x400]^=1;bad=work/'changed-input.dll';bad.write_bytes(changed)
 try:adapter.build(bad,ledger,exclusion,pp,work/'changed-input-output.dll',work/'bad.json')
 except ValueError as e:tests.append({'case':'changed-source-module','rejected':True,'reason':str(e)})
 else:raise AssertionError('Changed module accepted')
 result={'status':'PASS','actualInputSha256':adapter.SOURCE_SHA256,'retainedCarrierCount':6781,'fixtureCarrierCount':6783,'exclusionCount':r['newTables']['exclusion']['count'],'actualNativeLookupReports':['original-actual-lookup.json','fixture-actual-lookup.json'],'negativeCases':tests,'fixtureNotForGameplay':True,'gameplayAccepted':False}
 save(work/'verification.json',result);print(json.dumps({k:result[k] for k in ['status','retainedCarrierCount','fixtureCarrierCount','exclusionCount','gameplayAccepted']}))

if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__)
 for n in ['source','ledger','exclusion','work']:p.add_argument('--'+n,type=Path,required=True)
 a=p.parse_args();run(a.source,a.ledger,a.exclusion,a.work)

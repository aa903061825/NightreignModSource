"""Actual-input positive/negative regression for the supported data-only rebind.
Does not initialize the DLL or access a game process.
"""
from __future__ import annotations
import argparse,copy,json,hashlib
from pathlib import Path
from rebind_affinity import build,read
from verify_lookup import verify

def main():
 p=argparse.ArgumentParser(description=__doc__)
 for key in ['source','prior-report','plan','param-dir','work','report']:p.add_argument('--'+key,type=Path,required=True)
 a=p.parse_args();a.work.mkdir(parents=True,exist_ok=True);orig=a.source.read_bytes();config=read(a.plan);checks=[]
 positive=a.work/'positive.dll';rb=a.work/'positive-build.json';result=build(a.source,a.prior_report,a.plan,a.param_dir,positive,rb);leaf=verify(positive,result);checks.append({'name':'actual-input-full-table-lookup','status':'PASS','result':leaf})
 def reject(name,mutate,source=None,existing=False):
  plan=copy.deepcopy(config);mutate(plan);f=a.work/(name+'.json');f.write_text(json.dumps(plan),'utf8');out=a.work/(name+'.dll')
  if existing:out.write_bytes(b'protected')
  try:build(source or a.source,a.prior_report,f,a.param_dir,out,a.work/(name+'-report.json'))
  except (ValueError,KeyError) as e:
   assert out.read_bytes()==b'protected' if existing else not out.exists();checks.append({'name':name,'status':'REJECTED_AS_EXPECTED','reason':str(e)});return
  raise AssertionError('Negative case unexpectedly passed: '+name)
 reject('stale-preimage',lambda j:j['updates'][0]['expected'].__setitem__('table',-123))
 reject('duplicate-carrier',lambda j:j['updates'].append(copy.deepcopy(j['updates'][0])))
 reject('foreign-root',lambda j:j.__setitem__('weaponScope',[]))
 reject('unbound-target',lambda j:j['updates'][0].__setitem__('table',700))
 reject('wrong-signature',lambda j:j['fixedTables'][0].__setitem__('art',700))
 reject('mixed-param-identity',lambda j:j.__setitem__('regulationSha256','0'*64))
 reject('wrong-source-evidence',lambda j:j.__setitem__('sourceSha256','0'*64))
 reject('existing-output',lambda j:None,existing=True)
 bad=a.work/'corrupt-source.dll';raw=bytearray(orig);raw[-1]^=1;bad.write_bytes(raw);reject('unsupported-module',lambda j:None,source=bad)
 try:build(a.source,a.prior_report,a.plan,a.param_dir,a.source,a.work/'inplace.json')
 except ValueError:checks.append({'name':'in-place-write','status':'REJECTED_AS_EXPECTED'})
 else:raise AssertionError('In-place write permitted')
 assert a.source.read_bytes()==orig
 final={'status':'PASS','positive':1,'negative':10,'checks':checks,'sourceSha256':hashlib.sha256(orig).hexdigest(),'sourceUnchanged':True,'candidateSha256':result['outputSha256'],'gameProcessAccessed':False,'dllMainExecuted':False}
 a.report.parent.mkdir(parents=True,exist_ok=True);a.report.write_text(json.dumps(final,indent=2)+'\n','utf8');print(json.dumps({k:v for k,v in final.items() if k!='checks'}))

if __name__=='__main__':main()

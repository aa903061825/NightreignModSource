"""Real-image source-admission and plan rejection checks; never run DllMain."""
from pathlib import Path
import argparse,json,copy
import extend_affinity as e

def run(source,parent,plan,work,report):
 raw=source.read_bytes();pr=parent.read_bytes();work.mkdir(parents=True,exist_ok=True)
 rows,exclusions,tables,_,_=e.union_6923_profile(raw,parent)
 cases=[{'case':'exact shipped union / accepted parent byte inversion','status':'PASS','carrierRows':len(rows),'exclusionRows':len(exclusions)}]
 def reject(name,callback,expected):
  try:callback()
  except ValueError as error:
   if expected not in str(error):raise AssertionError((name,str(error),expected))
   cases.append({'case':name,'status':'PASS','rejection':str(error)})
  else:raise AssertionError('Invalid input accepted: '+name)
 reject('missing accepted parent',lambda:e.union_6923_profile(raw,None),'requires its exact accepted parent')
 reject('wrong accepted parent',lambda:e.union_6923_profile(raw,source),'identity differs')
 # Deliberately remove only the test fixture's outer hash protection in memory.
 # The structural inverse must still reject unknown executable behavior.
 bad=bytearray(raw);pe=e.pefile.PE(data=raw);bad[pe.get_offset_from_rva(0x1300)]^=1
 old=e.UNION_6923_SHA256
 try:
  e.UNION_6923_SHA256=e.sha(bad)
  reject('unaccounted code change independently rejected',lambda:e.union_6923_profile(bytes(bad),parent),'outside typed table operands')
 finally:e.UNION_6923_SHA256=old
 original=e.read(plan)
 for label,edit,expected in [
  ('foreign root',lambda p:p['additions'][0].update(weapon=1),'outside scope'),
  ('profile ABI 14',lambda p:p['additions'][0].update(profile=14),'outside retained ABI'),
  ('occupied carrier',lambda p:p['additions'][0].update(id=rows[0]['id']),'occupied'),
  ('stale source plan',lambda p:p.update(sourceSha256='0'*64),'actual source identity')]:
  p=copy.deepcopy(original);edit(p);path=work/(label.replace(' ','-')+'.json');path.write_text(json.dumps(p))
  reject(label,lambda:e.build(source,None,None,path,work/(label+'.dll'),work/(label+'-report.json'),parent_module=parent),expected)
 if source.read_bytes()!=raw or parent.read_bytes()!=pr:raise AssertionError('Protected source changed')
 result={'status':'PASS','cases':cases,'sourceSha256':e.sha(raw),'parentSha256':e.sha(pr),'originalInputsUnchanged':True,'gameProcessAccessed':False}
 report.write_text(json.dumps(result,ensure_ascii=False,indent=1));return result

if __name__=='__main__':
 a=argparse.ArgumentParser()
 for k in ['source','parent','plan','work','report']:a.add_argument('--'+k,type=Path,required=True)
 x=a.parse_args();r=run(x.source,x.parent,x.plan,x.work,x.report);print('PASS|Union6923|Cases='+str(len(r['cases'])))

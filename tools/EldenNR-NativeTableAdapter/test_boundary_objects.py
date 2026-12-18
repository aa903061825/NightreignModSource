"""Read-only regression for adjacent NA15 startup-guard and log-format objects."""
from pathlib import Path
import argparse,json
import pefile
import extend_affinity as adapter

def verify(source:Path,candidate:Path,report:Path,rejected_module:Path|None=None)->None:
 source_bytes=source.read_bytes(); candidate_bytes=candidate.read_bytes()
 if adapter.sha(source_bytes)!=adapter.SOURCE_SHA256:raise ValueError('Unsupported retained source')
 original=pefile.PE(data=source_bytes); fixed=pefile.PE(data=candidate_bytes)
 expected=adapter.verify_boundary_objects(original,source_bytes)
 actual=adapter.verify_boundary_objects(fixed,candidate_bytes)
 if expected!=actual:raise AssertionError('Startup/logging object identity changed')
 tests=[]
 def rejects(name,raw):
  try:adapter.verify_boundary_objects(pefile.PE(data=bytes(raw)),bytes(raw))
  except ValueError as error:tests.append({'name':name,'rejected':True,'error':str(error)});return
  raise AssertionError('Invalid boundary object accepted: '+name)
 for name,rva,preimage,payload in adapter.BOUNDARY_OBJECTS:
  ins,offset=adapter.instruction(fixed,candidate_bytes,rva,preimage)
  mutated=bytearray(candidate_bytes);mutated[offset+ins.disp_offset]^=1;rejects(name+'-wrong-reference',mutated)
  target=rva+ins.size+ins.disp;mutated=bytearray(candidate_bytes);mutated[fixed.get_offset_from_rva(target)]^=1;rejects(name+'-changed-payload',mutated)
 if rejected_module is not None:rejects('previous-failing-module',rejected_module.read_bytes())
 result={'status':'PASS','sourceSha256':adapter.sha(source_bytes),'candidateSha256':adapter.sha(candidate_bytes),'objects':actual,'negativeCases':tests,'gameplayValidated':False,'gameProcessAccessed':False}
 report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps(result,indent=2)+'\n','utf-8')
 print(json.dumps({'status':'PASS','negativeCases':len(tests),'originalStartupChecksPreserved':True,'gameplayValidated':False}))
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__)
 for n in ['source','candidate','report']:p.add_argument('--'+n,type=Path,required=True)
 p.add_argument('--rejected-module',type=Path)
 a=p.parse_args();verify(a.source,a.candidate,a.report,a.rejected_module)

"""Apply only the wall flight's three HKS owners through the semantic adapter."""
import argparse,hashlib,json,sys
from pathlib import Path
HERE=Path(__file__).resolve().parent
import importlib.util


def load_parser(path):
 spec=importlib.util.spec_from_file_location('grapple_hks_parser', path)
 parser=importlib.util.module_from_spec(spec)
 sys.modules[spec.name]=parser
 spec.loader.exec_module(parser)
 return parser


def write_functions(parser, rows, source, output, normalize=False):
 raw=source.read_bytes()
 text=raw.decode('utf-8-sig')
 edits=[]
 for row in rows:
  owner=row['name']
  old=only(parser,text,owner)
  assert old.replace('\r\n','\n')==row['before'].replace('\r\n','\n'),owner
  replacement=row['after']
  if normalize and '\r\n' in text and '\r\n' not in replacement:
   replacement=replacement.replace('\n','\r\n')
  decl=next(d for d in declarations(parser,text) if d['name']==owner)
  edits.append((decl['start'],decl['end'],replacement))
 for start,end,value in sorted(edits,reverse=True):
  text=text[:start]+value+text[end:]
 declarations(parser,text)
 output.write_bytes(text.encode('utf-8-sig' if raw.startswith(b'\xef\xbb\xbf') else 'utf-8'))
 return {'status':'APPLIED','functions':[row['name'] for row in rows]}


from lupa.lua51 import LuaRuntime

SOURCE_SHA='6df08fe33bf38ceea1a82f8de1a82c9f96934b3e1a7d96564d06b25e93abf0c5'
OWNERS=('ExecFallStart','FookShotMove_onUpdate','AirFookShotMove_onUpdate')
def sha(data):return hashlib.sha256(data).hexdigest()
def declarations(parser,text):
 t=parser.lex_hks(text);ds,_=parser.parse_function_declarations(t,parser.validate_source_blocks(t))
 return [d for d in ds if d['parentFunctionId'] is None]
def only(parser,text,name):
 rows=[d for d in declarations(parser,text) if d['name']==name]
 assert len(rows)==1,(name,len(rows))
 d=rows[0];return text[d['start']:d['end']]
def replace_once(text,before,after):
 assert text.count(before)==1,before
 return text.replace(before,after,1)
def fixtures(before,after):
 checks=[]
 def check(ok,label):
  assert ok,label
  checks.append(label)
 lua=LuaRuntime(unpack_returned_tuples=True)
 lua.execute('''
 TRUE=1 FALSE=0; wall=0; cancels=0; event=""; falling=1; passive=0; breakFlag=0; animEnd=0
 IsFalling=11; IsAnimEnd=12; GetSpEffectID=13; IsFookshotBreak=14; GetHeroID=15; HERO_BALANCE=0
 function env(q,a)
   if q==9904 or q==9906 then return wall end
   if q==9905 then cancels=cancels+1;wall=0;return 0 end
   if q==IsFalling then return falling end
   if q==IsAnimEnd then return animEnd end
   if q==IsFookshotBreak then return breakFlag end
   if q==GetSpEffectID then if a==700530 then return breakFlag else return 0 end end
   return 0
 end
 function IsNodeActive(name) if name=="FookShotMove_CMSG" then return 1 else return 0 end end
 function ExecEventAllBody(name) event=name end
 function ExecEventNoReset(name) event=name end
 function FiaV1NodeActive(name) return 0 end
 function GetVariable(name) return 0 end
 function SetVariable(name,value) end
 function GetEquipType(...) return 0 end
 function WylderFiaCanFollowup(...) return 0 end
 function SetSkillGeneratorTransitionIndex(...) end
 function AttackCommonFunction(...)
   if passive==1 then event="DAMAGE_OR_CANCEL";return 1 end
   return ExecFallStart(0)
 end
 FookShotCommonFunction=AttackCommonFunction
 ''')
 lua.execute(before['ExecFallStart'])
 lua.execute('wall=1; event=""; ExecFallStart(0)')
 check(lua.globals().event=='W_Jump_FookShot','real source reproduces airborne transition that ended v4')
 lua.execute(after['ExecFallStart'])
 lua.execute('wall=1; event=""; result=ExecFallStart(0)')
 check(lua.globals().result==0 and lua.globals().event=='','active wall suppresses only natural falling transition')
 lua.execute('wall=0; event=""; result=ExecFallStart(0)')
 check(lua.globals().result==1 and lua.globals().event=='W_Jump_FookShot','non-wall falling keeps exact original event')
 for name in OWNERS[1:]:
  lua.execute(after[name])
  lua.execute(f'wall=1; passive=0; breakFlag=0; animEnd=1; event=""; cancels=0; {name}()')
  check(lua.globals().event=='' and lua.globals().wall==1,name+': active wall survives airborne/animation-end exit')
  lua.execute(f'wall=1; passive=1; event=""; cancels=0; {name}()')
  check(lua.globals().event=='DAMAGE_OR_CANCEL' and lua.globals().cancels==1 and lua.globals().wall==0,name+': passive damage and manual transition cancel native flight')
  lua.execute(f'wall=1; passive=0; breakFlag=1; event=""; cancels=0; {name}()')
  check(lua.globals().event=='W_FookShotMoveBreak' and lua.globals().cancels==1,name+': native break retained and cancels flight')
  lua.execute(f'wall=0; passive=0; breakFlag=0; falling=0; animEnd=1; event=""; cancels=0; {name}()')
  check(lua.globals().event=='W_Idle' and lua.globals().cancels==0,name+': native non-wall animation completion unchanged')
  lua.execute('falling=1')
 return checks
def main():
 ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--source',type=Path,required=True);ap.add_argument('--output-directory',type=Path,required=True)
 ap.add_argument('--parser',type=Path,required=True)
 a=ap.parse_args();raw=a.source.read_bytes();assert sha(raw)==SOURCE_SHA,'Unsupported HKS source identity'
 assert not a.output_directory.exists(),'Use fresh isolated output directory'
 a.output_directory.mkdir(parents=True)
 parser=load_parser(a.parser)
 text=raw.decode('utf-8-sig');before={name:only(parser,text,name).replace('\r\n','\n') for name in OWNERS};after={}
 anchor='    JUMPS = 0\n'
 after['ExecFallStart']=replace_once(before['ExecFallStart'],anchor,
  '    if (IsNodeActive("FookShotMove_CMSG") == TRUE or IsNodeActive("AirFookShotMove_CMSG") == TRUE) and env(9906) == 1 then\n        return FALSE\n    end\n'+anchor)
 for name in OWNERS[1:]:
  code=before[name];opening=code.index('\n')+1
  code=code[:opening]+'    local nr_wall_pull = env(9904) == 1\n'+code[opening:]
  code=replace_once(code,'        ExecEventAllBody("W_FookShotMoveBreak")\n',
   '        if nr_wall_pull then env(9905) end\n        ExecEventAllBody("W_FookShotMoveBreak")\n')
  common='AttackCommonFunction' if name=='FookShotMove_onUpdate' else 'FookShotCommonFunction'
  fragment='    if '+common+'(r1, r2, l1, l2, b1, b2, FALSE, TRUE, 1, SET_SKILL_HAND_LEFT) == TRUE then\n        return\n    end\n'
  code=replace_once(code,fragment,fragment.replace('        return\n','        if nr_wall_pull then env(9905) end\n        return\n'))
  code=replace_once(code,'    if env(IsAnimEnd, 0) == TRUE then\n','    if nr_wall_pull then return end\n    if env(IsAnimEnd, 0) == TRUE then\n')
  after[name]=code
 rows=[{'name':name,'before':before[name],'after':after[name]} for name in OWNERS]
 output=a.output_directory/'c0000.hks';result=write_functions(parser,rows,a.source,output,normalize=True)
 assert result['status']=='APPLIED',result
 reopened=output.read_bytes().decode('utf-8-sig')
 for name in OWNERS:assert [(t.kind,t.value) for t in parser.lex_hks(only(parser,reopened,name))]==[(t.kind,t.value) for t in parser.lex_hks(after[name])]
 def masked(value):
  for d in sorted((d for d in declarations(parser,value) if d['name'] in OWNERS),key=lambda d:d['start'],reverse=True):
   value=value[:d['start']]+f'-- OWNED {d["name"]} --'+value[d['end']:]
  return value
 assert masked(text)==masked(reopened),'Unowned HKS bytes changed'
 checks=fixtures(before,after)
 report={'status':'PASS','source':str(a.source.resolve()),'sourceSha256':SOURCE_SHA,'outputSha256':sha(output.read_bytes()),
  'owners':list(OWNERS),'unownedBytesPreserved':True,'semanticAdapter':result,'lua51Checks':checks,'gameplayAccepted':False}
 (a.output_directory/'hks-build.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
 print('WALL_FLIGHT_HKS_PASS',report['outputSha256'],len(checks),'executed Lua 5.1 checks; unowned bytes preserved')
if __name__=='__main__':main()

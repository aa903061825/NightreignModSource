import json,struct,xml.etree.ElementTree as ET
from pathlib import Path
D=json.load(open(Path(__file__).resolve().parents[1]/'tae/donors.json'))
X=ET.parse(Path(__file__).resolve().parents[5]/'tools/deps/TAE.Template.ERNR.xml')
names={int(e.attrib['id']):e.attrib['name'] for e in X.findall('./action')}
def ints(e):
 h=bytes.fromhex(e['h']);return struct.unpack('<'+'i'*(len(h)//4),h)
def show(k,types=None,inds=None):
 print(k)
 for e in D[k]:
  t=e['t'];i=e['i']
  if (types!=None and t not in types) or (inds!=None and i not in inds):continue
  print('%3s %5.3g-%5.3g %d %s'%(i,e['s'],e['e'],t,names.get(t,'')),str(ints(e)).replace(', 0','') if t!=224 else struct.unpack('<f',bytes.fromhex(e['h'][:8]))[0],e['h'][:32] if t not in (0,129,96) else '')
if __name__=='__main__':
 show('a318:500020',set(range(0,1100))-{2,129,300,96,66,67,712})
 show('a900:950022',inds=[0,11,14,23,24,25,41,46,47,69,78,81,84,89,91,92,93,94,95,96,97,98,99,100,101,102,103,108])
 show('a825:40000',inds=[70,75]);show('a900:600000',inds=[1,10,42,48,50,81,82,87,88])
 show('a318:500040',[0,224,300,225]);print([x for x in D if x.startswith(('a25:5','a900'))])

from pathlib import Path
import subprocess,sys,json
T=Path(__file__).resolve().parents[3]/'tools'
C=Path(__file__).resolve().parent/'graph'
C.mkdir(exist_ok=True)
def run(*args): subprocess.run(args,check=True)
BMT=T/'BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe'
HK=r'W:\CL\data\Target\INTERROOT_win64\action\c0000\Export\Behaviors\c0000.hkx'
def extract(base,tag='beh'):
 i=C/(tag+'-extract.json')
 run(BMT,'extractmembersbyname',base/'chr/c0000.behbnd.dcx',C/tag,i,'fullpath',HK)
 return Path(json.loads(i.read_bytes())['Extracted'][0]['Path'])
def graph(path=None):
 sys.path.insert(0,str(T/'EldenNR-PortKit'))
 from havok_tagfile import Tagfile
 return Tagfile((path or extract()).read_bytes())

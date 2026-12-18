from inputs import *
import hashlib
def sha(f):return hashlib.sha256(Path(f).read_bytes()).hexdigest()
def write(name,data): (W/name).write_text(json.dumps(data,ensure_ascii=False,indent=1),'utf-8')
AE=89743100;HP=89743100;AT=89743100;BU=89743100;FX=89743100;SLOT=96100
fxmap={i:FX+j for j,i in enumerate([450340,450342,450343,524494,524490,524491,524492])}
MSG='msg/zhocn/item_dlc01.msgbnd.dcx'; SFX='sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx'; CHR='chr/c0000.anibnd.dcx'
AS=W/'assets';AS.mkdir(exist_ok=True)
def retired(table,i):
 return (table=='Bullet' and BU+14<=i<=BU+37) or (table=='BehaviorParam_PC' and i in (900314708,900314709))
DRAIN=89743095

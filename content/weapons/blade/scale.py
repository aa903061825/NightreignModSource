from ids import *
import shutil
tool=P/'tools/EldenNR-FxrAdapter/Clone-ScaledFXR.mjs'
src=D/'sfxbnd_commoneffects'
for i,n in fxmap.items():
 f=src/f'f{i:09}.fxr'
 out=AS/f'f{n:09}.fxr'
 rep=D/f'{n}.json'
 cfg=D/f'scale-{n}.json'
 if not rep.exists():
  write(cfg,dict(source=str(f),output=str(out),expectedSourceSha256=sha(f),sourceId=i,targetId=n,scale=1.25 if i<500000 else .6,quantizeScaledFloat32=True))
  subprocess.run(['node',str(tool),str(cfg),str(rep)],check=True)
 assert read(str(n))['outputSha256']==sha(out)
 shutil.copyfile(f.with_suffix('.ffxreslist'),out.with_suffix('.ffxreslist'))
write(D/'fxmap.json',fxmap)
subprocess.run(['node',str(W/'nested.mjs')],check=True,cwd=W)

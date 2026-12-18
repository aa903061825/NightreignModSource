"""Run only the actual affected HKS function with local/remote, animation and HP inputs."""
from red_inputs import P,W,base,read,put
import math,sys
from lupa.lua51 import LuaRuntime
cfg=read(W/'effects.json')
delay=58/30
tick=cfg['changes'][1]['batch']['spec']['functions'][0]['after']
pts={i['sp']:(i['x'],i['z']) for i in read(W/'trajectories.json')}
hks=base/'action/script/c0000.hks'
src=hks.read_text('utf-8-sig')
start=src.index('local CHDFCragbladeState = ')
before=cfg['changes'][1]['batch']['spec']['functions'][0]['before']
sub=src[start:src.index(before,start)] + tick
assert src.count(before)==1 and tick.startswith(before[:-3])
lua=LuaRuntime()
lua.execute("""
TRUE=1; FALSE=0; NRFC_ROLE=1; NRFC_COM=0; IsCOMPlayer=111
GetHP=1; GetSpEffectID=2; ActionDuration=3; GetSwordArtID=4; AddSpEffect=5
ClearSpEffect=6; DebugLogOutput=7; ACTION_ARM_L1=8
SwordArtPutOppositeWeapon={}; c_SwordArtsID=271; c_SwordArtsHand=1
CHDF_MUSIC={}
function CHDFCragbladeOriginalMusicStop()
 CHDF_MUSIC.active=0; CHDF_MUSIC.kind=0; CHDF_MUSIC.pending=-1
end
function env(k,id)
 if k==GetHP then return hp end
 if k==GetSwordArtID then return 271 end
 if k==GetSpEffectID and id==42652216 then return marker end
 return 0
end
function GetDeltaTime() return dt end
function IsNodeActive(name)
 if name=="CHDFCragblade_Music_DirectCMSG" then return active end
 return 0
end
function act(kind,id)
 if kind==AddSpEffect then
   assert(NRFC_ROLE==1 and hp>0 and NRFC_COM==0)
   shots[#shots+1]={t,id}
 end
end
"""+sub+"""
function run(fps,seed,mode)
 math.randomseed(seed)
 dt=1/fps; shots={}; CHDFCragbladeOriginalMusicStop()
 CHDFCragbladeState={FALSE,FALSE,-1,FALSE,0,FALSE,0}
 local cleared=-1
 for f=0, (mode=='refresh' and 21 or 14)*fps do
   t=f/fps
   NRFC_ROLE=mode=='peer' and 0 or 1
   NRFC_COM=mode=='com' and 1 or 0
   hp=((mode=='death' and t>=3 and t<4) or (mode=='earlyDeath' and t>=0.5 and t<1)) and 0 or 100
   active=(mode~='other' and (t<8 or (mode=='refresh' and t>=8.25 and t<16))) and 1 or 0
   if mode=='earlyExit' and t>=0.5 then active=0 end
   if mode=='earlyRefresh' then active=(t<0.5 or (t>=1.5 and t<9.5)) and 1 or 0 end
   marker=(active==1 and (f==2 or (mode=='refresh' and f==math.ceil(8.25*fps)+2))) and 1 or 0
   if mode=='earlyRefresh' and f==1.5*fps+2 then marker=1 end
   local previous=CHDFCragbladeState[9]
   CHDFCragbladeTick()
   if previous and not CHDFCragbladeState[9] then cleared=t end
   if mode=='normal' or mode=='refresh' then
     NRFC_ROLE=0; hp=0; active=1-active; CHDFCragbladeTick()
   end
 end
 return shots,CHDF_MUSIC.kind,not CHDFCragbladeState[9],cleared
end
""")
def run(mode,fps=60,seed=271):
    result,music,ended,cleared=lua.globals().run(fps,seed,mode)
    shots=[(e[1],e[2]) for e in result.values()]
    assert ended
    if mode in ('other','peer','com'):
        assert not shots and music==0
    if mode=='death':assert shots and all(t<3 for t,i in shots)
    if mode=='earlyDeath':assert not shots and cleared==0.5
    if mode=='earlyRefresh':assert music==0
    if mode=='normal':assert music==5
    if mode=='refresh':
        assert music==0
        head=[(t,i) for t,i in shots if t<8.25]
        assert 0<len(head)<16
        shots=shots[len(head):]
    if mode in ('normal','refresh','earlyRefresh','earlyExit'):
        edge={'refresh':math.ceil(8.25*fps)/fps,'earlyRefresh':1.5}.get(mode,0)
        assert abs(shots[0][0]-edge-delay)<1e-5,(mode,fps,shots[0])
        assert 9-1e-5<=cleared-shots[0][0]<=9+1.01/fps
        assert len(shots)==16 and 8.45-1e-5<=shots[-1][0]-shots[0][0]<=8.60+1.01/fps
        for j,(t,i) in enumerate(shots):
            if j: assert 0.45-1.01/fps<t-shots[j-1][0]<0.7+1.01/fps
            assert all(math.dist(pts[i],pts[k])>=2.6 for _,k in shots[max(0,j-3):j])
    return shots
runs=[run('normal',f,s) for f in (30,60) for s in range(1,13)]
allids=set(i for r in runs for _,i in r)
print('PASS Lua 5.1 | 24 storms (30/60 Hz), 16 pulses each | positions',len(allids),'| last pulse',min(r[-1][0] for r in runs),max(r[-1][0] for r in runs))
print('PASS |', {k:len(run(k)) for k in ['peer','com','other','death','refresh']},'| refresh count after second start, BGM toggle 5 -> 0')
if __name__ == '__main__':
    for hz in (30,60):
        print(hz,{k:(len(s),s[0][0] if s else None) for k in ['normal','earlyRefresh','earlyDeath','earlyExit','refresh','death'] for s in [run(k,hz)]})

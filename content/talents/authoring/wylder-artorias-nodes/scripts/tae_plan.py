"""tae_plan.py: events of the private group a318 -> tae/plan.json. Every event starts as a game one (tae/donors.json) with a new time; where noted its numbers are changed too.
500020-22 连翻重斩 1-3, 500023 its first slash out of 狼之猛袭 (no claw), 500024 火焰追斩 out of it (purple), 500030/31 the first slash in the air / landing, 500040 狼之猛袭, 500041/42 it in the air / landing."""
import json, numpy as np; from pathlib import Path
W=Path(__file__).resolve().parents[1]; T=W/'tae'
D={'a900:'+k:v for k,v in json.loads((T/'a900.json').read_text('utf-8')).items()}; D['a900:500000']=json.loads((T/'a900b.json').read_text('utf-8'))['500000']; D['a825:40000']=json.loads((T/'a825.json').read_text('utf-8'))['40000']; D['a879:40070']=json.loads((T/'a879.json').read_text('utf-8'))['40070']
D['a25:30500']=json.loads((T/'a25.json').read_text('utf-8'))['30500']
(T/'donors.json').write_text(json.dumps(D),'utf-8'); OUT={}
i32=lambda x:int(x&0xffffffff).to_bytes(4,'little').hex(); r30=lambda x:100. if x>99 else round(round(x*30)/30,6); r60=lambda x:100. if x>99 else round(round(x*60)/60,6)
SK,HO,CL,WO='a900:950022','a900:600000','a900:500000','a825:40000'; E=lambda d,i:next(e for e in D[d] if e['i']==i)
def ev(d,i,s=None,t=None,h=None,r=r30): e=E(d,i); return dict(d=d,i=i,s=r(e['s'] if s is None else s),e=r(e['e'] if t is None else t),h=h)
def put(i,hkx,L):
    L=[x for x in L if x]; bad=[x for x in L if x['e']<=x['s'] or x['s']<0]; assert not bad,(i,bad); OUT[i]=dict(id=i,hkx=hkx,events=L)
flag=lambda f,s,e=100.:ev(HO,10,s,e,i32(f)+E(HO,10)['h'][8:])
early=lambda f,s,e:ev(SK,46,s,e,i32(f|0x20000)[:8]+E(SK,46)['h'][8:]) if f!=107 else ev(SK,65,s,e)      # 300: the window opens for a queued press two frames early
def window(f,s): return [flag(f,s),early(f,s-.067,s)]
fx=lambda f,dmy,s,e,mode='00000100',slot=-1:ev(HO,42,s,e,i32(f)+i32(dmy)+i32(slot)+mode+'00'*16,r60)      # mode = ignore the point's angle, follow it, only if it exists: 00010100 follows, 01000100 stands upright where the point is (how Artorias's slams are attached)
snd=lambda i,s,dmy=-1,kind=1:ev(HO,50,s,s+.1,i32(kind)+i32(i)+i32(dmy)+E(HO,50)['h'][24:],r60); foley=lambda i,s:snd(i,s,-1,0xf)
spe=lambda i,s,e:ev(HO,43,s,e,i32(i)+'00'*12); hold=lambda i,s,e=100.:ev(HO,19,s,e,i32(i)+'00'*12)      # 67 once, 66 as long as the event runs
leg=lambda k,a,b:[ev(HO,81,a,b,'0000000000000000'+'0000803f'+f'00{k:02x}0000'),ev(HO,82,b,100.,'00000000'+'0000803f'*2+f'00{k:02x}0000')] if k!=1 else [ev(HO,87,a,b),ev(HO,88,b,100.)]
def shot(judge,dmy,s,src): h=src['h']; return i32(dmy)+h[8:16]+i32(judge)+h[24:]
hands=lambda s=0.:[ev(SK,i,s,100.) for i in(78,81,84)]      # 712: only the left weapon goes to its sheath
B=1267000; FX=1267070; JUDGE_WAVE=6602
# v11  the slash has its own rows (judge 6019 = 6016's with the tags 102 jump and 100 charged, params.py), and what weapons let go
# "when charging" (冰风暴、黑焰、幻影、雷电、催眠烟雾、圣冲击波、拉近、熔岩: bullets that ask for the affix's state) comes with it as in the greatsword's charged heavy, whose blow is at 1.6
JUDGE_HIT=6019; assert E(SK,5)['h'][16:24]==i32(6016); HIT=lambda s,t:ev(SK,5,s,t,E(SK,5)['h'][:16]+i32(JUDGE_HIT)+E(SK,5)['h'][24:])
CH='a25:30500'; AFFIX=[e for e in D[CH] if e['t']==2 and e['s']>1.3 and int.from_bytes(bytes.fromhex(e['h'][16:24]),'little') in(9000,9010,9020,9030,9050,9060,9070,9071,9072,9080)]; assert len(AFFIX)==12,len(AFFIX)
def flip(n,num,h,up,claw=True):
    """连翻重斩 n: vanilla's 狮子斩 after the claw (950022), its times moved around our hit at h; up = lift-off"""
    f=lambda t:t/.933*h if t<=.933 else t-.933+h; L=[]; d=SK; g=lambda i,s=None,t=None,hx=None:L.append(ev(d,i,f(E(d,i)['s']) if s is None else s,(100. if E(d,i)['e']>99 else f(E(d,i)['e'])) if t is None else t,hx))
    g(0,0,.167 if n==1 else .133)
    if n==1 and claw: g(1,0,.467); g(7,0,.333); g(69,.1,.167)      # the claw is still pulling: vanilla's own flag, contact and hook sound
    L.append(HIT(h-.067,h+.067)); L+=[ev(CH,e['i'],h+e['s']-1.6,h+e['e']-1.6) for e in AFFIX]; g(11,h-.067,h-.033); g(14,h-.067,h+.1); g(23,h,h+.167)
    if n<3: L.append(spe(B+4,h-.1,h+.067))
    L.append(ev(d,109,h+.133,h+.167,shot(JUDGE_WAVE+n-1,100,0,E(d,109))))
    for i in(16,18): g(i,0,h-.433)
    for i in(17,22): g(i,h,h+.5)
    for i in(8,13,4,10): g(i,up,up+.1)
    for i in(9,15,6,12): g(i,h,h+.1)
    g(24,h+.067,h+.167); g(25,h+.067,h+.167); L.append(foley(100065000,h+.067))
    L+=[foley(100002000,up),foley(100001000,h+1.15),foley(100001000,h+1.317),foley(100001000,h+1.6)]; g(2,h+1.15,h+1.25,E(d,106)['h']); g(3,h+1.317,h+1.417); g(107,h+1.6,h+1.7)      # stand-up steps: right, left, right
    for i,s in((30,0),(31,up+.033),(34,h+.7),(35,h+1.167),(36,h+1.6)): g(i,s,s+.1)
    for i in(29,37,91,92,93,94,96,97,108): g(i)
    g(95,h-.1,h+.067); g(98,0,h+.133); g(99,0,h+.633); g(100,0,h+.233); g(101,0,h+.233); g(102,0,h+.2); g(103,0,h+.067); g(89,0,h+1.133)
    for i in(32,38): g(i,h-.167,100.)
    for i in(78,81,84): g(i)
    g(90,h+.067,h+2.1); g(49,h+1.75,100.)
    L+=[flag(4,h+.2),hold(B+6,h+.2,h+.9)]; L+=window(26,h+.9)      # attacks: only the next flip until h+.9, then anything (the script reads the marker)
    for k in(103,104,107): L+=window(k,h+1.1)
    for k in(16,22,31,29,32): L+=window(k,h+1.133)
    L+=window(11,h+1.75)
    L+=leg(3,h+1.5,h+1.6)+leg(2,h+1.217,h+1.317)+leg(1,h+1.15,h+1.7)
    # looks and sounds
    k=FX+2*(n-1); hf=[.017,.014,.019][n-1]
    L+=[fx(FX+7,900,0 if n==1 else .033,1.),fx(k,900,h+hf,h+hf+1.5),fx(k+1,900,h+hf,h+hf+2.)]+([fx(FX+6,900,h+hf,h+hf+1.5)] if n==3 else [])
    g(41,h-.2,h+.1); L.append(ev(d,47,h-.149,h+.048,i32(FX+(8,23,24)[n-1])+E(d,47)['h'][8:],r60))      # a heavier arc each time. 41 = 790 (the weapon's own trail off) has to be on before 118 starts, else that one trail is the weapon's own and then hidden (v3: 1st and 3rd slash)
    L+=[snd(102560000,h-.067,100),snd(102560400,h-.033,100),snd(102565000,h+.1,100),snd(102560900,h+1.15,100),snd(999997400,.1),snd(440634,h+.017,100,5)]+([snd(440070,h+.017,100,5)] if n==3 else [])
    put(num,318500020 if n==1 else 318000000+num,L); return L
flip(1,500020,.8,.1); flip(2,500021,.883,.133); flip(3,500022,.967,.133); flip(1,500023,.8,.1,False)

# ---- a move cut in two: until the blow and falling with the last pose (from the ground or the air), then from touching the ground
STATE={0,16,66,133,150,152,224,225,226,238,605,700,712,784,790,795,907,10150}      # events that say how things are while they run; the rest happen once
NOFALL=lambda:[flag(51,0),flag(134,0),flag(87,.4),flag(106,.4)]      # no fall animation of its own; presses are kept for the landing
def tail(L,c,scale=lambda t:t,drop=()):
    out=[]
    for x in L:
        e=E(x['d'],x['i']); s,t=scale(x['s'])-c,(100. if x['e']>99 else scale(x['e'])-c)
        if e['t'] in drop or t<=.02: continue
        if s<0:
            if e['t'] in STATE: s=0.
            elif s>=-.09: t-=s; s=0.
            else: continue
        out.append(dict(x,s=r60(s),e=max(r60(t),r60(s+.0334))))
    return out
F1=flip(1,500020,.8,.1); h=.8; C=50/60      # clip airflip = flip 1 up to frame 50, then held
air=[x for x in F1 if x['s']<h-.02 and not (E(x['d'],x['i'])['t'],(x['h'] or E(x['d'],x['i'])['h'])[:8]) in {(0,i32(k)) for k in(51,134,87,106)}]      # up to the blow
air=[dict(x,e=100. if x['e']>=h+.03 and E(x['d'],x['i'])['t'] in STATE-{16,224,784} else x['e']) for x in air if x['i']!=7 or x['d']!=SK]
air=[x for x in air if not(x['d']==SK and x['i']==5) and not(x['d']==HO and x['i']==43) and x['d']!=CH]
put(500030,318500030,air+NOFALL()+[HIT(h-.067,100.),hold(B+4,h-.1),hold(B+6,h+.033)])      # the blade stays live on the way down; 1267006 = he may land
put(500031,318500031,[ev(SK,0,0,.133)]+[ev(CH,e['i'],max(0,e['s']-1.6),max(0,e['s']-1.6)+e['e']-e['s']) for e in AFFIX]+[x for x in tail(F1,C,drop=(16,67,118)) if not(x['d']==SK and x['i'] in(5,11)) and x['d']!=CH])

# ---- 狼之猛袭 (a825 40000). Times are the clip's own: 608 plays .333-2.0 at 1.25 x, the blow is at 1.8
h=1.8; w=lambda i,s=None,t=None,hx=None:ev(WO,i,s,t,hx)
FROST={3,4,6,8,10,32,55,58,59,62,65,71,72,91,96,98,115,116,119,136}; HITS={19,20,26,27}      # its frost (looks, sounds, build-up), its own two blows, its bullet and FP
CANCEL={43,49,50,51,52,53,56,57,60,61,63,64,66,67,77,80,81,83,84,86,87,89,90,92,93}
# v5: beside an enemy its body stopped the leap (.3 m instead of 4.5), and he spun on the spot. So he goes through it (39 = no collision with characters) and comes round to the target while he spins:
# v8: 760 = the skills' own reach. Where it begins the game takes the distance to the target (locked on or the one it aims at), less `arrive`, kept between near and far, over `ref` = the clip's own way,
# and all of the way after that is multiplied by it (exe 0x6C7710, 0x26E550; no target = the clip's own). So he comes down 1.2 m in front of anything within 13 m instead of flying past it or falling short:
# he turns to it in the wind-up at 720 deg/s, follows it at 300 in the air, and turning is locked from 1.75. 907 = the speed limit once he has been in the air for a second: the claw follow-ups' 600, not the skill's 2 m/s
SPEED=lambda s,e:ev(SK,102,s,e); f32h=lambda v:np.float32(v).tobytes().hex(); TURN=lambda v:f32h(v)+E(WO,75)['h'][8:]
REACH=lambda s,e,ref,near,far,arrive:ev('a879:40070',50,s,e,'01000000'+''.join(map(f32h,(ref,near,far,0,arrive)))+'00'*8)
WOLF=[w(i) for i in range(140) if i not in FROST|HITS|CANCEL|{2,95,97,70,74,75,103}]+hands(.1)+[w(95,0,2.9),w(97,1.733,2.6),w(75,0,.533,TURN(720)),w(75,.533,1.75,TURN(300)),w(70,1.75),flag(39,.5,1.4),SPEED(0,1.833)]
WOLF+=[flag(24,0,2.1)]      # 24 = super armor, as the ultimate has, until his follow-ups open
WOLF+=[ev(CL,26),ev(CL,74)]      # 1001 = the skill's charge goes, 302 = the relic that asks for a skill used: both as the claw's
WOLF+=[ev(HO,1,h,h+.1,shot(7770,900,0,E(HO,1))),ev(HO,1,h+.033,h+.133,shot(7773,220,0,E(HO,1))),ev(HO,1,h+.067,h+.167,shot(7774,220,0,E(HO,1)))]      # the burst, then his two volleys of seven from the chest
WOLF+=[flag(87,1.9),flag(106,1.9),flag(4,2.1),early(4,2.033,2.1),flag(25,2.1),hold(700510,2.1,3.9)]+window(26,2.5)      # 700510: light = 火焰追斩, heavy = 连翻重斩, as after the claw
for k in(103,104,107,16,22,31,29,32): WOLF+=window(k,2.9)
WOLF+=window(11,3.3)
arc=lambda s,e,f=FX+24:[ev(SK,41,max(0,s-.05),e+.05,None,r60),ev(SK,47,s,e,i32(f)+E(SK,47)['h'][8:],r60)]
BOOM=[fx(FX+10,220,h-.5,h-.083,'00010100'),fx(FX+11,220,h,h+1.04,'00010100'),fx(FX+12,900,h,h+.1,'01000100'),fx(FX+13,10110,h+.017,h+.117,'01000100'),snd(440634,h,900,5),snd(440070,h,900,5),foley(100065000,h+.017)]
real=lambda x:x if x<.333 else .333+(x-.333)/1.25 if x<2. else .333+1.667/1.25+x-2.; CUT=1.66      # clip airwolf = the clip from .80 to 1.66 at its speed in the game, then held; wolfland = from 1.66
# v7: the ground version is built as the mid-air one, which goes exactly as far as its clip: the clip runs at the game's own speed (no 608), no "jump frames" (132), no idle pose mixed in before the blow (10150),
# and no fall of its own from start to end
way=lambda n,a,b:(lambda m:round(m[min(len(m)-1,round(a*60))][2]-m[min(len(m)-1,round(b*60))][2],2))(json.loads((W/f'anim/clip/{n}/retarget.json').read_text('utf-8'))['motion']); GROUND=way('wolfground',real(.533),real(h)); print('own way: ground',GROUND,'m')
idle=lambda x:E(x['d'],x['i'])['t']==10150 and x['s']<1.7
jump=lambda x:E(x['d'],x['i'])['t']==0 and (x['h'] or E(x['d'],x['i'])['h'])[:8] in {i32(k) for k in(132,51,134)}
put(500040,318500040,tail([x for x in WOLF if not idle(x) and not jump(x)]+[REACH(.533,1.833,GROUND,1,12,1.2),hold(B+5,3.3),flag(51,0,2.167),flag(134,0,2.167),fx(FX+9,900,.55,.65,'01000100'),foley(100002000,.55)]+arc(.66,1.26)+arc(1.47,1.81)+BOOM,0.,real,drop=(608,)))
AH=real(CUT)-real(.8); AIR=way('airwolf',0,AH)
put(500041,318500041,[w(120,0,.167),flag(24,0)]+hands()+[ev(CL,26,.033,.133),ev(CL,74,.067,.167),w(82),w(94,0,AH),SPEED(0,100.),flag(39,0,.4),flag(27,0,.25),w(28,0,100.),w(29,0,100.),w(95,0,100.),w(97,AH,100.),w(75,0,.2,TURN(900)),w(75,.2,.8,TURN(300)),REACH(0,AH,AIR,1,10,1.7),w(68,.1,100.),
  snd(102563100,0,-1),snd(102563000,.467,100),foley(100002000,0),w(107,.1,.2)]+arc(.05,.42)+[fx(FX+10,220,AH-.3,AH,'00010100'),hold(B+6,AH)]+NOFALL())
put(500042,318500042,[ev(SK,0,0,.133)]+tail([x for x in WOLF if x['d']!=CL]+[hold(B+5,3.3)]+BOOM+arc(1.66,1.81),real(CUT),real,drop=(16,608)))
# ---- 火焰追斩 out of 狼袭: the relic's own (950022, clip 900500020) with the purple blade fire, eruption and enchantment; the enchantment's trigger stays 7020001 / 7020003
FLAME={51:lambda h:i32(FX+15)+h[8:],109:lambda h:h[:16]+i32(7775)+h[24:]}; assert E(SK,51)['h'].startswith(i32(440673)) and E(SK,109)['h'][16:24]==i32(3999)
put(500024,900500020,[ev(SK,x['i'],.8 if x['i']==41 else x['s'],x['e'],FLAME[x['i']](x['h']) if x['i'] in FLAME else None,lambda v:v) for x in D[SK]])
for k in OUT:
    off=[(x['s'],x['e']) for x in OUT[k]['events'] if E(x['d'],x['i'])['t']==790]
    for x in OUT[k]['events']:
        if E(x['d'],x['i'])['t']==118: assert any(a<=x['s']-1/60-1e-6 or a==x['s']==0 for a,b in off if b>=x['e']-1e-6),(k,x['s'],x['e'],off)
(T/'plan.json').write_text(json.dumps([OUT[k] for k in sorted(OUT)]),'utf-8')
for k in sorted(OUT):
    L=OUT[k]['events']; V=lambda t:[(round(x['s'],3),round(x['e'],3)) for x in L if E(x['d'],x['i'])['t']==t]; print(k,OUT[k]['hkx'],len(L),'events | attack',V(1),'bullets',V(2),'fx',len(V(96)),'arcs',V(118),'camera',V(151),'sounds',len(V(129)),'66',V(66))

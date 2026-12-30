"""WylderToss. One TAE animation, from the effective head. Time arguments are integer clip frames at 60 Hz."""
from events import D,ints,names
from pathlib import Path
import json,sys,struct
W=Path(__file__).resolve().parents[1];T=W/'tae'
from ids import JUDGE,CLIP,FX,TRAILS
SK,HO,CR,FL,WO,LI,GS='a900:950022','a900:600000','a25:31700','a318:500020','a318:500040','a600:40000','a25:30500'
events=[]
def ev(d,i,s,t,use,over=None):
 e=D[d][i];assert e['i']==i and 0<=s<t
 b=bytearray.fromhex(e['h'])
 for off,(fmt,val) in (over or {}).items():struct.pack_into('<'+fmt,b,off,val)
 h=b.hex()
 x=dict(d=d,i=i,s=s/60,e=t/60,h=h,t=e['t'],u=e['u'],use=use)
 events.append(x)
 return x
def flag(f,s,t,i,d=SK,use=''):
 assert D[d][i]['t']==0 and ints(D[d][i])[0]==f
 ev(d,i,s,t,use or '动作标志 '+str(f))
# window(): 2 design ticks = 4 samples at 60 Hz. Early marker is type 300, not another ordinary type 0.
def window(f,s,i,j,use):
 flag(f,s,6000,i,use=use)
 assert ints(D[SK][j])[0]==f|0x20000 and D[SK][j]['t']==300
 ev(SK,j,s-4,s,'预输入 '+use)
def leg(k,a,b,i,j):
 l=['','上身','左腿','右腿'][k]
 assert bytes.fromhex(D[FL][i]['h'])[13]==k and bytes.fromhex(D[FL][j]['h'])[13]==k
 ev(FL,i,a,b,l+'回到站姿');ev(FL,j,b,6000,l+'保持')
def snd(d,i,s,use,over=None,duration=6):
 assert D[d][i]['t']==129
 ev(d,i,s,s+duration,use,over)
# Entry, invulnerability, turn and cost. 530015 is the game's instantaneous 15 stamina debit.
ev(SK,0,0,10,'起手混合')
flag(94,0,240,49,CR,'处决无敌')
flag(7,0,9,90,use='起手禁转')
ev(SK,92,72,171,'锁定追转 240°/秒')
flag(7,171,240,90,use='定向甩出')
ev(FL,19,0,6,'扣精力 15',{0:('i',530015)})
for i in (78,81,84):ev(SK,i,0,6000,'收左手 '+str(i))
ev(SK,41,0,282,'关闭武器刀光')
for ix,s,t in [(0,9,16),(0,65,71),(1,99,119),(2,174,197)]:
 ev(SK,47,s,t,'右手剑轨',{0:('i',TRAILS[ix])})
for f in (15,135):
 ev(HO,42,f,f+6,'左脚尘土，原地向上',{0:('i',FX+10),4:('i',6),12:('I',0x10001)})
# No shot here: Core fires the blow where the ally lands.
assert ints(D[WO][109])[0]==1267005 and D[WO][109]['t']==66
ev(WO,109,216,6000,'可以接别的动作（队友机器上的脚本看这个）')
# Queue input during recovery. Full permissions follow later.
flag(87,216,6000,32,use='收普通输入')
flag(106,216,6000,38,use='收技艺和绝招输入')
flag(25,216,6000,86,WO,'收闪避输入')
for f,i,j,label in [(4,44,46,'右手轻重击'),(16,72,70,'左手攻击'),(103,57,56,'快速技艺'),(104,62,61,'技艺和绝招'),(22,75,74,'防御')]:window(f,234,i,j,label)
for f,i,j,label in [(26,53,52,'闪避'),(32,86,85,'跳跃'),(11,88,87,'移动')]:window(f,240,i,j,label)
# AK: exclusive of planted samples 203/218 (R) and 212/230 (L).
leg(3,204,217,94,95);leg(2,213,229,96,97);leg(1,204,240,98,99)
for f in [15,70]:
 snd(CR,4,f,'处决刺入')
 snd(SK,42,f,'剑击地面')
snd(HO,48,25,'聚力低鸣',{0:('i',5),4:('i',440630)},45)
snd(LI,16,101,'挑起重挥')
snd(LI,14,172,'抡转风声')
snd(SK,39,186,'甩出剑风')
snd(SK,40,186,'甩出重挥')
snd(LI,59,0,'起手发力')
snd(LI,60,186,'甩出发力')
# Merge 14/15, 125/135, 165/166. The slight left pivot at 86–91 stays under r4's 7.5 mm contact limit.
for s,foot in [(14,'双脚'),(114,'左脚'),(135,'伏身'),(165,'双脚'),(192,'右脚'),(218,'右脚'),(230,'左脚')]:
 snd(SK,19 if s in (14,135,192) else 26,s,foot+('重落步' if s in (14,135,192) else '落步'))
for s,i in [(15,34),(70,34),(191,36)]:
 assert ints(D[CR][i])[0]==83
 ev(CR,i,s,s+10,'刺入震动' if s!=191 else '甩出震动')
plan=[dict(id=CLIP,hkx=318000000+CLIP,events=events)]
(T/'plan.json').write_text(json.dumps(plan,indent=1,ensure_ascii=False),'utf8')
print(len(events),'events',sum(e['t']==129 for e in events),'sounds')

"""Final cut list for the LiftGale 3 tower: DELETE = part + collision, NOCOL = collision only. Writes <lev>-cuts.tsv, removed.tsv,
geom/e_tower.bin (cropped h collision after the cuts) and lists any non-architecture faces left inside the removed bodies' boxes."""
import csv, sys
from collections import Counter
import numpy as np
sys.stdout.reconfigure(encoding='utf-8')
DT=np.dtype([('v','<f4',9),('row','<i4')]); TILE='m60_42_36_60'
DELETE=['m752044_0011','m752027_0009','m752028_0011','m752044_0010','m752045_0017','m754027_0000','m754007_0038']  
NOCOL=['m755004_0068','m752022_0054','m752025_0023']
tab=lambda p:list(csv.DictReader(open(p,encoding='utf-8-sig'),delimiter='\t'))
f=lambda s:np.array([float(x) for x in s.split(',')])
def write(p,a):
    with open(p,'w',encoding='utf-8',newline='') as h:
        w=csv.DictWriter(h,fieldnames=list(a[0]),delimiter='\t',lineterminator='\n'); w.writeheader(); w.writerows(a)
allp=tab('all.tsv'); parts={p['name']:p for p in allp if p['tile']==TILE}
for n in DELETE+NOCOL: assert sum(p['name']==n for p in allp)==1 and parts[n]['kind']=='MapPiece',n
for lev in 'hl':
    rows=tab(f'pre{lev}.tsv'); C=np.memmap(f'pre{lev}.bin',DT,'r'); M=np.stack([f(r['matrix']) for r in rows]); here=np.array([r['tile']==TILE for r in rows])
    cuts=[]; ids=[]
    for n in DELETE+NOCOL:
        m=np.flatnonzero((np.abs(M-f(parts[n]['matrix'])).max(1)<2e-4)&here); assert len(m)==1,(lev,n,len(m)); r=rows[m[0]]; ids.append(int(m[0]))
        cuts.append(dict(tile=TILE,member=r['model'],body=r['body'],label=r['name'],face=-1,count=r['n'],piece=n,kind='body'))
    write(f'{lev}-cuts.tsv',cuts); print(lev,len(cuts),'bodies',sum(int(c['count']) for c in cuts),'faces', Counter(c['member'] for c in cuts))
    if lev=='h':
        T=np.asarray(C['v']).reshape(-1,3,3); lo,hi=T.min(1),T.max(1); keep=~np.isin(C['row'],ids)
        k=((lo<=[10812,240,9313])&(hi>=[10783,198,9279])).all(1)&keep
        np.asarray(C[k]).tofile('geom/e_tower.bin'); open('geom/e_tower.tsv','wb').write(open('preh.tsv','rb').read())
        for n,i in zip(DELETE+NOCOL,ids):
            r=rows[i]; q=np.asarray(C['v'][int(r['start']):int(r['start'])+int(r['n'])]).reshape(-1,3); a,b=q.min(0)+.12,q.max(0)-.12; a[1]+=.05
            left=((lo<=b)&(hi>=a)).all(1)&keep; print('  left in',n,{(rows[x]['part'][:22],rows[x]['name']):c for x,c in Counter(C['row'][left].tolist()).items()})
write('removed.tsv',[dict(tile=TILE,name=n,model=parts[n]['model'],xyz=parts[n]['xyz'],entity=parts[n]['entity'],groups=parts[n]['groups']) for n in DELETE])

from pathlib import Path
import json, subprocess
W=Path(__file__).resolve().parent
P=W.parents[2]
D=W/'data'
V=W/'out'
V.mkdir(exist_ok=True)
reg=W/'base/regulation.bin'
def read(name):return json.loads((D/(name+'.json')).read_text('utf-8-sig'))
def vread(name):return json.loads((V/(name+'.json')).read_text('utf-8-sig'))
def vsave(name,value):(V/(name+'.json')).write_text(json.dumps(value,ensure_ascii=False,indent=2),'utf-8')

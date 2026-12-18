import sys,json,pathlib,os
from pathlib import Path
P=Path(__file__).resolve().parents[3]
W=Path(__file__).resolve().parent
base=W/'base'
def read(f):return json.loads(Path(f).read_text('utf-8-sig'))
def put(f,d):Path(f).write_text(json.dumps(d,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')

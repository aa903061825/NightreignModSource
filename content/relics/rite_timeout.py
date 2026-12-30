"""Add timeout exits to the rite and training dialogs in a local talk binder."""
from pathlib import Path
import argparse
import json
import subprocess
import tempfile


def run(*args):
    return subprocess.check_output([cli, *map(str, args)])


def inspect(n,file):
    return json.loads(run('inspect',file,n,'-'))
def rows(d):
    for g in d['groups']:
        for s in g['states']:
            yield g['id'],s['id'],s
def mini(s):
    entry=' '.join(f"{c['bank']}:{c['id']}({','.join(c['args'])})" for c in s['entry'])
    return entry+' | '+', '.join(str(c['target'])+' if '+c['eval'] for c in s['conditions'])

G=2147483644
anchors={70:('t604001000.esd',11,'1:11(7434,1) | 2 if f15(7434) == 0',3,[7434]),
         73:('t607001000.esd',10,' | 11 if f15(7439) == 1, 2 if f15(7438) == 1',1800,[7438,7439,7440])}
def get(d,sid):
    return next(s for g,i,s in rows(d) if g==G and i==sid)
def require(ok,msg):
    if not ok: raise ValueError(msg)
def patch(file,n,out,work):
    d=inspect(n,file)
    name,sid,text,seconds,clear=anchors[n]
    s=get(d,sid)
    require(Path(d['memberName']).name==name and mini(s)==text and not (s['exit'] or s['ongoing'])
        and not any(c['pass'] or c['sub'] for c in s['conditions']),f'{name} state {sid}: anchor mismatch: {mini(s)}')
    require(mini(get(d,2))==' | 3 if 1' and mini(get(d,3))==' | None if 1','unexpected exit chain')
    if n==70:
        require(mini(get(d,21))==' | 2 if f15(7448) == 0, 22 if f103() > 3','tree timeout changed')
    else:
        require('14 if f15(7440) == 1' in mini(get(d,1)) and '10 if ' in mini(get(d,14)), 'training transition changed')
    cmd=lambda f,v:dict(Bank=1,Id=11,Args=[str(f),str(v)])
    state=dict(Id=sid,ExpectedSha256=s['sha256'],Entry=[cmd(7434,1)] if n==70 else [],
        Conditions=[dict(Target=c['target'],Eval=c['eval']) for c in s['conditions']]+[
            dict(Target=2,Eval=f'f103() > {seconds}',Pass=[cmd(f,0) for f in clear])])
    req=work/f'{n}.json'
    req.write_text(json.dumps(dict(Input=str(file),ExpectedInputSha256=d['inputSha256'],MemberId=n,MemberName=d['memberName'],GroupId=G,States=[state])))
    run('patch',req,out,work/f'{n}-out.json')
    d2=inspect(n,out)
    q=get(d2,sid)
    require(q['entry']==s['entry'] and q['conditions'][:-1]==s['conditions'],'changed normal flow')
    require(q['conditions'][-1]['eval']==f'f103() > {seconds}' and q['conditions'][-1]['target']==2 and
            [(c['bank'],c['id'],c['args']) for c in q['conditions'][-1]['pass']]==[(1,11,[str(f),'0']) for f in clear],'bad timeout')
    print(n,sid,mini(q),'clear',clear)

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("cli", type=Path)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    cli = args.cli.resolve(strict=True)
    source = args.input.resolve(strict=True)
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        for member in (70, 73):
            result = work / f"{member}.talkesdbnd.dcx"
            patch(source, member, result, work)
            source = result
        with args.output.open("xb") as target:
            target.write(source.read_bytes())

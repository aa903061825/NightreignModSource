
import fs from 'node:fs'; import path from 'node:path'; import crypto from 'node:crypto'; import assert from 'node:assert/strict';
import { FXR, Game } from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js';
const W='.', S1=W+'/vfx-crit/out', S2=W+'/vfx-crit3/out', O=W+'/crit/out', name=i=>'f'+String(i).padStart(9,'0')+'.fxr', clone=x=>JSON.parse(JSON.stringify(x));
fs.mkdirSync(O,{recursive:true}); for(const f of fs.readdirSync(O))fs.unlinkSync(path.join(O,f));
const ab=b=>b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength), rd=f=>FXR.read(ab(fs.readFileSync(f)),Game.Nightreign), MAN=Object.fromEntries([S1,S2].map(d=>[d,JSON.parse(fs.readFileSync(d+'/manifest.json','utf8'))])), out=[];
const T=(offset,rotation)=>({type:35,offset,rotation});
// distance along the weapon from the hand to the wound; roll puts the burst's +Y up (crit/pose.py)
const PLACE={human:{enter:[.87,-129],withdraw:[.855,-114]},large:{enter:[.1,-153],withdraw:[.12,-129]},boss:{enter:[.45,-148],withdraw:[.45,-22]}};
const JOBS=[[1263880,1263880,'body',[0,0,.043]],[1263887,1263887,'fade',[0,0,.043]],[1263881,1263881,'enter','human'],[1263882,1263882,'withdraw','human'],[1263881,1263883,'enter','large'],[1263882,1263884,'withdraw','large'],[1263881,1263885,'enter','boss'],[1263882,1263886,'withdraw','boss'],
 [1263892,1263892,'body',[0,0,0]],[1263899,1263899,'fade',[0,0,0]],[1263893,1263893,'enter','human'],[1263894,1263894,'withdraw','human'],[1263893,1263895,'enter','large'],[1263894,1263896,'withdraw','large'],[1263893,1263897,'enter','boss'],[1263894,1263898,'withdraw','boss']];
for(const [from,to,phase,at] of JOBS){
 const blade=phase==='body'||phase==='fade', S=blade?S2:S1, m=MAN[S].fxrs.find(x=>x.id===from); if(!blade)assert.equal(m.phase,phase); const file=path.join(S,name(from)); assert.equal(crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex'),m.sha256);
 const j=rd(file).toJSON(), was=clone(j), root=j.root.nodes; assert.equal(root.length,1); const r=root[0];
 if(blade){ for(const c of r.configs){assert.deepEqual(c.nodeTransform.rotation,[90,0,0]); assert((c.nodeTransform.offset??[0,0,0]).every(v=>v===0)); c.nodeTransform=T(at,[0,0,0]);} assert.equal(JSON.stringify(j).includes('External'),phase==='body'); }
 else { const [d,roll]=PLACE[at][phase]; assert(r.configs.length===1&&!r.configs[0].nodeTransform); r.configs[0].nodeTransform=T([0,0,0],[0,0,roll]); const outer=clone(r); outer.configs[0].nodeTransform=T([0,-d,0],[90,0,0]); outer.nodes=[r]; j.root.nodes=[outer]; }
 j.id=to; const b=Buffer.from(FXR.fromJSON(j).toArrayBuffer(Game.Nightreign)), f=path.join(O,name(to)); fs.writeFileSync(f,b); const back=rd(f); assert.equal(back.id,to); assert(b.equals(Buffer.from(back.toArrayBuffer(Game.Nightreign)))); assert.equal(b[4],1);
 const q=back.toJSON(); assert.deepEqual(q.states,was.states); const inner=blade?q.root.nodes[0]:q.root.nodes[0].nodes[0]; assert.equal(JSON.stringify(inner.nodes),JSON.stringify(was.root.nodes[0].nodes)); // every layer untouched
 out.push({id:to,from,phase,place:at,file:name(to),from_dir:path.basename(path.dirname(S)),sha256:crypto.createHash('sha256').update(b).digest('hex'),textures:m.textures,models:m.models,directTextures:m.directTextures});
}
// an asset both folders have must be the same file wherever a burst uses it
const old=new Set(out.filter(x=>x.from_dir==='vfx-crit').flatMap(x=>[...x.textures,...x.models])); for(const i of old){const a=MAN[S2].assets[i]; if(a)assert.equal(a.sha256,MAN[S1].assets[i].sha256,'shared asset '+i);}
fs.writeFileSync(W+'/crit/fx.json',JSON.stringify(out,null,1)); console.log('CRIT_FX_PASS',out.length,'textures',[...new Set(out.flatMap(x=>x.textures))].sort().join(' '),'models',[...new Set(out.flatMap(x=>x.models))].sort().join(' '));

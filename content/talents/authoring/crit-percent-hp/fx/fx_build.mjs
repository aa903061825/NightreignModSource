// 输出 out/f0410033NN.fxr + .ffxreslist
import fs from 'node:fs';
import { FXR, Game } from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js';
const SRC='inputs/',OUT='out/',ID=41003321;
const read=b=>FXR.read(b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength),Game.Nightreign);
const val=x=>typeof x==='number'?x:x?.value;
fs.mkdirSync(OUT,{recursive:true});
for(let i=0;i<3;i++){
  const j=read(fs.readFileSync(`${SRC}f0${91010000+i}.fxr`)).toJSON();j.id=ID+i;
  const tex=new Set(),mod=new Set(),types=[];
  (function w(n){for(const c of n.configs||[]){const a=c.appearance;if(a){types.push(a.type);for(const [k,v0] of Object.entries(a)){const v=val(v0);if(!Number.isInteger(v)||v<=1)continue;if(/^model$/i.test(k))mod.add(v);else if(v>=1000)tex.add(v+':'+k)}}}(n.nodes||[]).forEach(w)})(j.root);
  if(mod.size||types.includes(607))throw new Error('unexpected model / distortion');
  const buf=Buffer.from(FXR.fromJSON(j).toArrayBuffer(Game.Nightreign)),back=read(buf);
  if(!buf.equals(Buffer.from(FXR.fromJSON(back.toJSON()).toArrayBuffer(Game.Nightreign)))||back.id!==ID+i)throw new Error('roundtrip');
  const lines=[...new Set([...tex].map(t=>`s${t.split(':')[0].padStart(5,'0')}_a.tif`))].sort(),fn=`${OUT}f0${ID+i}`;
  fs.writeFileSync(fn+'.fxr',buf);fs.writeFileSync(fn+'.ffxreslist',lines.join('\r\n')+'\r\n');
  console.log(ID+i,buf.length,'types',types.join(','),'tex',[...tex].join(' '),back.states.map(s=>JSON.stringify(s)).join(' '));
}
